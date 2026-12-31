#include "EditorProjectImage.h"
#include <cstdio>

#include "IO/AtomicFileWriter.h"
#include "Misc/Guid.h"

#include <algorithm>
#include <fstream>
#include <limits>
#include <stdexcept>

#if defined(_WIN32)
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace Ant::Editor
{
    namespace fs=std::filesystem;
#if defined(_WIN32)
    namespace
    {
        using Microsoft::WRL::ComPtr;
        fs::path CoverPath(const fs::path& root) {return root/"Saved/Editor/ProjectCover.png";}
        constexpr unsigned MaxEdge=1280;
        void Require(HRESULT result)
        {
            if(FAILED(result)) throw std::runtime_error("Windows could not process this PNG");
        }
        struct Apartment
        {
            HRESULT result=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            Apartment() {if(result!=RPC_E_CHANGED_MODE) Require(result);}
            ~Apartment(){ if(SUCCEEDED(result)) CoUninitialize(); }
        };
        ComPtr<IWICImagingFactory> Factory()
        {
            ComPtr<IWICImagingFactory> factory;
            Require(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)));
            return factory;
        }
    }
#endif
    static Ant::Result<fs::path,std::string> WriteEditorPng(const fs::path& path,bool cover,
        std::uint32_t width,std::uint32_t height,std::uint32_t rowPitch,std::span<const std::byte> pixels)
    {
        using Result=Ant::Result<fs::path,std::string>;
#if defined(_WIN32)
        if(path.empty() || !width || !height ||
           width>rowPitch/4 || rowPitch>pixels.size()/height || pixels.size()>std::numeric_limits<UINT>::max())
            return Result::Failure("Invalid viewport capture");
        try
        {
            Apartment app;
            auto factory=Factory();
            ComPtr<IWICBitmap> bitmap;
            Require(factory->CreateBitmapFromMemory(width,height,GUID_WICPixelFormat32bppBGRA,rowPitch,
                static_cast<UINT>(pixels.size()),reinterpret_cast<BYTE*>(const_cast<std::byte*>(pixels.data())),&bitmap));
            ComPtr<IWICFormatConverter> converted;
            Require(factory->CreateFormatConverter(&converted));
            // Scene targets may use alpha as scratch data. Camera captures are opaque.
            Require(converted->Initialize(bitmap.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,
                nullptr,0,WICBitmapPaletteTypeCustom));
            ComPtr<IWICBitmapScaler> scaled;
            IWICBitmapSource* source=converted.Get();
            if(cover && std::max(width,height)>MaxEdge)
            {
                const auto edge=std::max(width,height);
                width=std::max(1u,static_cast<unsigned>(std::uint64_t(width)*MaxEdge/edge));
                height=std::max(1u,static_cast<unsigned>(std::uint64_t(height)*MaxEdge/edge));
                Require(factory->CreateBitmapScaler(&scaled));
                Require(scaled->Initialize(source,width,height,WICBitmapInterpolationModeFant));
                source=scaled.Get();
            }
            ComPtr<IStream> output;
            Require(CreateStreamOnHGlobal(nullptr,TRUE,&output));
            ComPtr<IWICBitmapEncoder> encoder;
            Require(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder));
            Require(encoder->Initialize(output.Get(),WICBitmapEncoderNoCache));
            ComPtr<IWICBitmapFrameEncode> frame;
            Require(encoder->CreateNewFrame(&frame,nullptr));
            Require(frame->Initialize(nullptr));
            Require(frame->SetSize(width,height));
            WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
            Require(frame->SetPixelFormat(&format));
            Require(frame->WriteSource(source,nullptr));
            Require(frame->Commit());
            Require(encoder->Commit());
            STATSTG stat{};
            Require(output->Stat(&stat,STATFLAG_NONAME));
            if(!stat.cbSize.QuadPart || stat.cbSize.HighPart) return Result::Failure("Invalid PNG size");
            Require(output->Seek({},STREAM_SEEK_SET,nullptr));
            std::string data(stat.cbSize.LowPart,'\0');
            ULONG bytes=0;
            Require(output->Read(data.data(),stat.cbSize.LowPart,&bytes));
            if(bytes!=data.size()) return Result::Failure("Incomplete PNG capture");
            fs::create_directories(path.parent_path());
            using namespace Ant::IO;
            const auto result=AtomicFileWriter::Write({.m_TargetPath=path,.m_Content=data,
                .m_Operation=cover && fs::exists(path) ? AtomicFileOperation::ReplaceExisting :
                    AtomicFileOperation::InstallIfAbsent});
            if(!result.m_Result.IsCommitted()) return Result::Failure(result.m_Result.m_Reason);
            return Result::Success(path);
        }
        catch(const std::exception& error){return Result::Failure(error.what());}
#else
        (void)path;(void)cover;(void)width;(void)height;(void)rowPitch;(void)pixels;
        return Result::Failure("PNG capture requires Windows");
#endif
    }

    Ant::Result<fs::path,std::string> SaveEditorCapture(const fs::path& root,ViewportCapture purpose,
        std::uint32_t width,std::uint32_t height,std::uint32_t rowPitch,std::span<const std::byte> pixels)
    {
        if(root.empty() || purpose==ViewportCapture::None)
            return Ant::Result<fs::path,std::string>::Failure("Invalid viewport capture");
        const bool cover=purpose==ViewportCapture::ProjectCover || purpose==ViewportCapture::ProjectPreview;
        const auto path=purpose==ViewportCapture::ProjectPreview?root/"Saved/Editor/LastSavedView.png":
            cover?root/"Saved/Editor/ProjectCover.png":
            root/"Saved/Screenshots"/("Viewport-"+Ant::Guid::NewGuid().ToString()+".png");
        return WriteEditorPng(path,cover,width,height,rowPitch,pixels);
    }

    Ant::Status SaveSequenceImage(const fs::path& directory,int frame,
        std::uint32_t width,std::uint32_t height,std::uint32_t rowPitch,std::span<const std::byte> pixels)
    {
        if(directory.empty() || frame<0 || frame>216000) return Status::Failure("Invalid sequence capture");
        char filename[48];
        std::snprintf(filename,sizeof(filename),"frame-%06d.png",frame);
        auto result=WriteEditorPng(directory/filename,false,width,height,rowPitch,pixels);
        return result?Status::Success():Status::Failure(result.GetError());
    }

    ProjectImage LoadEditorCover(const fs::path& root)
    {
#if defined(_WIN32)
        try
        {
            if(root.empty()) return {};
            auto path=CoverPath(root);
            std::error_code ec;
            if(!fs::exists(path,ec) && !ec) path=root/"Saved/Editor/LastSavedView.png";
            const auto length=fs::file_size(path,ec);
            if(ec || length<24 || length>12*1024*1024) return {};
            std::ifstream input(path,std::ios::binary);
            std::vector<BYTE> bytes(length);
            if(!input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(length))) return {};
            Apartment app;
            auto factory=Factory();
            ComPtr<IWICStream> stream;
            Require(factory->CreateStream(&stream));
            Require(stream->InitializeFromMemory(bytes.data(),static_cast<DWORD>(length)));
            ComPtr<IWICBitmapDecoder> decoder;
            Require(factory->CreateDecoder(GUID_ContainerFormatPng,nullptr,&decoder));
            Require(decoder->Initialize(stream.Get(),WICDecodeMetadataCacheOnDemand));
            ComPtr<IWICBitmapFrameDecode> frame;
            Require(decoder->GetFrame(0,&frame));
            ProjectImage result;
            Require(frame->GetSize(&result.m_Width,&result.m_Height));
            if(!result.m_Width || !result.m_Height || result.m_Width>MaxEdge || result.m_Height>MaxEdge) return {};
            ComPtr<IWICFormatConverter> converted;
            Require(factory->CreateFormatConverter(&converted));
            Require(converted->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,
                nullptr,0,WICBitmapPaletteTypeCustom));
            result.m_Pixels.resize(std::size_t(result.m_Width)*result.m_Height*4);
            Require(converted->CopyPixels(nullptr,result.m_Width*4,static_cast<UINT>(result.m_Pixels.size()),result.m_Pixels.data()));
            return result;
        }
        catch(const std::exception&){return {};}
#else
        (void)root;
        return {};
#endif
    }
}
