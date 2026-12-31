#include "EditorMovieWriter.h"

#include <algorithm>
#include <bit>
#include <cstdio>
#include <stdexcept>
#include <string>
#if defined(_WIN32)
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#endif

namespace Ant::Editor
{
#if defined(_WIN32)
    namespace
    {
        using Microsoft::WRL::ComPtr;

        // Media Foundation is optional. A machine without the Media Feature Pack can
        // still open the editor and export the same sequence to lossless PNG frames.
        struct Library
        {
            HMODULE module=nullptr;
            explicit Library(const wchar_t* name)
                : module(LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32))
            {
                if(!module) throw std::runtime_error("Windows Media Foundation is unavailable. Select PNG frames.");
            }
            ~Library() {FreeLibrary(module);}
            Library(const Library&)=delete;
            Library& operator=(const Library&)=delete;
            template<class T> T Function(const char* name)
            {
                const auto address=GetProcAddress(module,name);
                if(!address) throw std::runtime_error(std::string("Media Foundation could not resolve ")+name);
                return std::bit_cast<T>(address);
            }
        };

        void Require(HRESULT result,const char* operation)
        {
            if(SUCCEEDED(result)) return;
            char message[160];
            std::snprintf(message,sizeof(message),"MP4 %s failed (0x%08X). Try a smaller viewport or PNG frames.",
                operation,unsigned(result));
            throw std::runtime_error(message);
        }

        // The viewport is already display-referred BGRA8. NV12 uses limited-range Rec.709.
        // Average each 2x2 block for chroma. Rows keep the same top-to-bottom order.
        void Convert(const BYTE* input,unsigned pitch,BYTE* output,unsigned w,unsigned h)
        {
            auto* uv=output+w*h;
            for(unsigned y=0;y<h;y+=2)
            {
                auto* luma=output+y*w;
                const auto* source=input+std::size_t(y)*pitch;
                for(unsigned x=0;x<w;x+=2)
                {
                    int r=0,g=0,b=0;
                    for(unsigned j=0;j<2;++j)
                    {
                        for(unsigned i=0;i<2;++i)
                        {
                            const auto* pixel=source+j*pitch+4*(x+i);
                            luma[j*w+x+i]=BYTE(16+((47*pixel[2]+157*pixel[1]+16*pixel[0]+128)>>8));
                            r+=pixel[2];g+=pixel[1];b+=pixel[0];
                        }
                    }
                    uv[x]=BYTE(128+((-26*r-87*g+113*b+512)>>10));
                    uv[x+1]=BYTE(128+((112*r-102*g-10*b+512)>>10));
                }
                uv+=w;
            }
        }
    }

    struct EditorMovieWriter::State
    {
        Library platform{L"mfplat.dll"},readwrite{L"mfreadwrite.dll"};
        decltype(&MFShutdown) shutdown=platform.Function<decltype(&MFShutdown)>("MFShutdown");
        decltype(&MFCreateMemoryBuffer) buffer=platform.Function<decltype(&MFCreateMemoryBuffer)>("MFCreateMemoryBuffer");
        decltype(&MFCreateSample) sample=platform.Function<decltype(&MFCreateSample)>("MFCreateSample");
        ComPtr<IMFSinkWriter> writer;
        std::filesystem::path temporary,final;
        unsigned w=0,h=0;
        DWORD stream=0;
        LONGLONG count=0;
        int rate=0;
        bool apartment=false,started=false,owns=false;
        ~State()
        {
            writer.Reset();
            if(started) (void)shutdown();
            if(apartment) CoUninitialize();
            if(owns) DeleteFileW(temporary.c_str());
        }

        void Begin(const std::filesystem::path& directory,int fps,unsigned width,unsigned height)
        {
            rate=fps;
            w=width&~1u;
            h=height&~1u;
            temporary=directory/"Sequence.partial.mp4";
            final=directory/"Sequence.mp4";
            if(std::filesystem::exists(temporary) || std::filesystem::exists(final))
                throw std::runtime_error("An MP4 already exists in this take");
            const auto init=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            apartment=SUCCEEDED(init);
            if(init!=RPC_E_CHANGED_MODE) Require(init,"COM initialization");
            const auto startup=platform.Function<decltype(&MFStartup)>("MFStartup");
            Require(startup(MF_VERSION,MFSTARTUP_FULL),"media initialization");
            started=true;
            auto create=readwrite.Function<decltype(&MFCreateSinkWriterFromURL)>("MFCreateSinkWriterFromURL");
            auto mediaType=platform.Function<decltype(&MFCreateMediaType)>("MFCreateMediaType");
            Require(create(temporary.c_str(),nullptr,nullptr,&writer),"file creation");
            owns=true;
            auto type=[&](const GUID& format){
                ComPtr<IMFMediaType> result;
                Require(mediaType(&result),"media type");
                Require(result->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video),"video");
                Require(result->SetGUID(MF_MT_SUBTYPE,format),"codec");
                Require(result->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive),"progressive frames");
                Require(MFSetAttributeSize(result.Get(),MF_MT_FRAME_SIZE,w,h),"image size");
                Require(MFSetAttributeRatio(result.Get(),MF_MT_FRAME_RATE,fps,1),"frame rate");
                Require(MFSetAttributeRatio(result.Get(),MF_MT_PIXEL_ASPECT_RATIO,1,1),"pixel aspect");
                Require(result->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709),"color matrix");
                Require(result->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235),"video range");
                return result;
            };
            const auto output=type(MFVideoFormat_H264);
            const auto target=std::clamp<std::uint64_t>(std::uint64_t(w)*h*fps/4,4000000,60000000);
            Require(output->SetUINT32(MF_MT_AVG_BITRATE,UINT32(target)),"bit rate");
            Require(writer->AddStream(output.Get(),&stream),"video stream");
            const auto input=type(MFVideoFormat_NV12);
            Require(writer->SetInputMediaType(stream,input.Get(),nullptr),"H.264 encoder");
            Require(writer->BeginWriting(),"start");
        }

        void Push(unsigned pitch,std::span<const std::byte> bgra)
        {
            const DWORD bytes=w*h*3u/2;
            ComPtr<IMFMediaBuffer> frame;
            Require(buffer(bytes,&frame),"frame allocation");
            BYTE* dst=nullptr;
            Require(frame->Lock(&dst,nullptr,nullptr),"frame lock");
            Convert(reinterpret_cast<const BYTE*>(bgra.data()),pitch,dst,w,h);
            Require(frame->Unlock(),"frame unlock");
            Require(frame->SetCurrentLength(bytes),"frame size");
            ComPtr<IMFSample> value;
            Require(sample(&value),"sample");
            Require(value->AddBuffer(frame.Get()),"sample data");
            const LONGLONG t=count*10000000LL/rate;
            Require(value->SetSampleTime(t),"time stamp");
            Require(value->SetSampleDuration((count+1)*10000000LL/rate-t),"frame duration");
            Require(writer->WriteSample(stream,value.Get()),"write frame");
            ++count;
        }
    };
#else
    struct EditorMovieWriter::State {};
#endif

    EditorMovieWriter::EditorMovieWriter()=default;
    EditorMovieWriter::~EditorMovieWriter()=default;

    Status EditorMovieWriter::Append(const std::filesystem::path& directory,int rate,std::uint32_t width,
                                     std::uint32_t height,std::uint32_t pitch,std::span<const std::byte> bgra)
    {
#if defined(_WIN32)
        if(directory.empty() || width<2 || height<2 || width>16384 || height>16384 || pitch/4<width ||
           pitch>bgra.size()/height || rate<1 || rate>120)
            return Status::Failure("Invalid MP4 capture size or frame rate");
        try
        {
            if(!m_State)
            {
                auto candidate=MakeUnique<State>();
                candidate->Begin(directory,rate,width,height);
                m_State=std::move(candidate);
            }
            if(m_State->w!=(width&~1u) || m_State->h!=(height&~1u) || rate!=m_State->rate ||
               m_State->temporary.parent_path()!=directory)
                return Status::Failure("The MP4 frame format changed");
            m_State->Push(pitch,bgra);
            return Status::Success();
        }
        catch(const std::exception& error){return Status::Failure(error.what());}
#else
        (void)directory;(void)rate;(void)width;(void)height;(void)pitch;(void)bgra;
        return Status::Failure("MP4 capture requires Windows Media Foundation");
#endif
    }

    Status EditorMovieWriter::Finish()
    {
#if defined(_WIN32)
        if(!m_State || !m_State->writer || !m_State->count) return Status::Failure("No frames to encode");
        const HRESULT finished=m_State->writer->Finalize();
        m_State->writer.Reset();
        if(FAILED(finished)) return Status::Failure("Cannot finalize MP4 stream");
        if(!MoveFileW(m_State->temporary.c_str(),m_State->final.c_str()))
            return Status::Failure("Could not publish MP4 in the take directory");
        m_State->owns=false;
        m_State.Reset();
        return Status::Success();
#else
        return Status::Failure("MP4 capture requires Windows Media Foundation");
#endif
    }
}
