// Independent decoder for the editor's optional silent H.264 export.
// Print dimensions, count and the range of decoded luma. No window or playback device.
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    void Require(HRESULT value)
    {
        if(FAILED(value)) throw std::runtime_error("Media Foundation decode failed: "+std::to_string(value));
    }

    int Verify(const wchar_t* movie)
    {
        ComPtr<IMFSourceReader> reader;
        Require(MFCreateSourceReaderFromURL(movie,nullptr,&reader));
        constexpr DWORD stream=static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
        ComPtr<IMFMediaType> request;
        Require(MFCreateMediaType(&request));
        Require(request->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
        Require(request->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
        Require(reader->SetCurrentMediaType(stream,nullptr,request.Get()));
        ComPtr<IMFMediaType> effective;
        Require(reader->GetCurrentMediaType(stream,&effective));
        UINT32 width=0,height=0,fps=0,denom=0;
        Require(MFGetAttributeSize(effective.Get(),MF_MT_FRAME_SIZE,&width,&height));
        Require(MFGetAttributeRatio(effective.Get(),MF_MT_FRAME_RATE,&fps,&denom));
        if(!width || !height || !denom || width>16384 || height>16384) return 2;
        DWORD stride=MFGetAttributeUINT32(effective.Get(),MF_MT_DEFAULT_STRIDE,width);
        if(stride<width) throw std::runtime_error("Invalid movie stride");
        std::uint64_t count=0;
        int low=255,high=0;
        LONGLONG first=0,prior=-1;
        double delta=0;
        std::vector<unsigned char> initial;
        for(;;)
        {
            DWORD flags=0;
            LONGLONG pts=0;
            ComPtr<IMFSample> sample;
            Require(reader->ReadSample(stream,0,nullptr,&flags,&pts,&sample));
            if(flags&MF_SOURCE_READERF_ERROR) throw std::runtime_error("Decoder signaled an error");
            if(sample)
            {
                if(count==0) first=pts;
                if(pts<=prior) throw std::runtime_error("Non-increasing sample timestamps");
                prior=pts;
                ComPtr<IMFMediaBuffer> memory;
                Require(sample->ConvertToContiguousBuffer(&memory));
                BYTE* bytes=nullptr;
                DWORD size=0;
                Require(memory->Lock(&bytes,nullptr,&size));
                if(std::uint64_t(height)*stride>size)
                {
                    memory->Unlock();
                    throw std::runtime_error("Truncated video sample");
                }
                std::size_t index=0;
                double diff=0;
                for(unsigned y=0;y<height;y+=8)
                    for(unsigned x=0;x<width;x+=8)
                    {
                        int luma=bytes[std::size_t(y)*stride+x];
                        low=std::min(low,luma);high=std::max(high,luma);
                        if(!count) initial.push_back(static_cast<unsigned char>(luma));
                        else diff+=std::abs(luma-int(initial[index]));
                        ++index;
                    }
                Require(memory->Unlock());
                delta=std::max(delta,diff/index);
                ++count;
            }
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM) break;
        }
        std::cout<<"{\"frames\":"<<count<<",\"width\":"<<width<<",\"height\":"<<height
                 <<",\"fps\":"<<double(fps)/denom<<",\"minimumY\":"<<low<<",\"maximumY\":"<<high
                 <<",\"motion\":"<<delta<<",\"first100ns\":"<<first<<",\"last100ns\":"<<prior<<"}\n";
        return count?0:3;
    }
}

int wmain(int count,wchar_t** paths)
{
    if(count!=2) return 2;
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(apartment)) return 3;
    HRESULT result=MFStartup(MF_VERSION);
    int status=1;
    if(SUCCEEDED(result))
    {
        try {status=Verify(paths[1]);}
        catch(const std::exception& error){std::cerr<<error.what()<<'\n';}
        MFShutdown();
    }
    CoUninitialize();
    return status;
}
