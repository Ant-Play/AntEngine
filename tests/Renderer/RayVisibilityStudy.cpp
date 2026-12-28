// An opt-in study, independent of the game device. See VisibilityStudy.py
// for the exact mesh set and the two Redbird lighting views.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    using Resource = ComPtr<ID3D12Resource>;
    using U64 = std::uint64_t;
    constexpr UINT Width = 640, Height = 360, Tile = 260;
    constexpr UINT Pixels = Width * Height, Repeats = 6, TimestampCount = 256;
    void Require(HRESULT result, const char* operation)
    {
        if (FAILED(result))
            throw std::runtime_error(std::string(operation) + " HRESULT " + std::to_string(result));
    }

    std::vector<std::byte> Read(const std::filesystem::path& p, std::size_t stride)
    {
        const auto bytes = std::filesystem::file_size(p);
        if (!bytes || bytes > 512ull*1024*1024 || bytes % stride)
            throw std::runtime_error("invalid visibility input size");
        std::vector<std::byte> data(bytes);
        std::ifstream stream(p, std::ios::binary);
        if (!stream.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(bytes)))
            throw std::runtime_error("cannot read visibility input");
        return data;
    }

    struct Lab
    {
        ComPtr<ID3D12Device5> device;
        ComPtr<ID3D12CommandQueue> queue;
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList4> list;
        ComPtr<ID3D12Fence> fence;
        ComPtr<ID3D12RootSignature> root;
        ComPtr<ID3D12PipelineState> pso;
        ComPtr<ID3D12QueryHeap> clock;
        U64 frequency = 0, serial = 0;
        UINT stamp = 0;
        bool Init()
        {
            ComPtr<IDXGIFactory6> factory;
            Require(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory)), "DXGI");
            for (UINT i=0; ; ++i)
            {
                ComPtr<IDXGIAdapter1> adapter;
                const auto result = factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                    IID_PPV_ARGS(&adapter));
                if (result == DXGI_ERROR_NOT_FOUND) return false;
                Require(result, "enumerate");
                DXGI_ADAPTER_DESC1 desc{};
                Require(adapter->GetDesc1(&desc),"adapter");
                if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ||
                    FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))) continue;
                D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps{};
                if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof(caps))) &&
                    caps.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1)
                {
                    std::wcout << L"Adapter " << desc.Description << L" DXR tier " << caps.RaytracingTier << L'\n';
                    break;
                }
                device.Reset();
            }
            D3D12_COMMAND_QUEUE_DESC q{};
            q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            Require(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)),"queue");
            Require(queue->GetTimestampFrequency(&frequency),"timestamps");
            Require(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)),"allocator");
            Require(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)),"list");
            Require(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)),"fence");
            const D3D12_QUERY_HEAP_DESC queries{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,TimestampCount,0};
            Require(device->CreateQueryHeap(&queries,IID_PPV_ARGS(&clock)),"timestamp heap");
            return true;
        }
        void Pipeline(std::span<const std::byte> code)
        {
            std::array<D3D12_ROOT_PARAMETER,7> params{};
            for (UINT i=0;i<6;++i)
            {
                params[i].ParameterType=i<3 ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
                params[i].Descriptor.ShaderRegister=i%3;
            }
            params[6].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            params[6].Constants={0,0,4};
            D3D12_ROOT_SIGNATURE_DESC desc{};
            desc.NumParameters=static_cast<UINT>(params.size());
            desc.pParameters=params.data();
            ComPtr<ID3DBlob> blob, diagnostic;
            Require(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&diagnostic),"layout");
            Require(device->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)),"root");
            D3D12_COMPUTE_PIPELINE_STATE_DESC shader{};
            shader.pRootSignature=root.Get();
            shader.CS={code.data(),code.size()};
            Require(device->CreateComputePipelineState(&shader,IID_PPV_ARGS(&pso)),"inline query pipeline");
        }
        Resource Buffer(U64 bytes,D3D12_RESOURCE_STATES state,D3D12_HEAP_TYPE heap=D3D12_HEAP_TYPE_DEFAULT)
        {
            D3D12_HEAP_PROPERTIES props{};
            props.Type=heap;
            props.CreationNodeMask=props.VisibleNodeMask=1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width=bytes;
            desc.Height=desc.MipLevels=desc.DepthOrArraySize=1;
            desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.SampleDesc.Count=1;
            if (state==D3D12_RESOURCE_STATE_UNORDERED_ACCESS || state==D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE)
                desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            Resource resource;
            Require(device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,
                IID_PPV_ARGS(&resource)),"buffer");
            return resource;
        }
        void Transition(ID3D12Resource* resource,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after)
        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition={resource,0,before,after};
            list->ResourceBarrier(1,&b);
        }
        void Barrier()
        {
            D3D12_RESOURCE_BARRIER b{};
            b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;
            list->ResourceBarrier(1,&b);
        }
        Resource Upload(std::span<const std::byte> bytes)
        {
            auto result=Buffer(bytes.size(),D3D12_RESOURCE_STATE_GENERIC_READ,D3D12_HEAP_TYPE_UPLOAD);
            D3D12_RANGE none{};
            void* mapped=nullptr;
            Require(result->Map(0,&none,&mapped),"map");
            std::memcpy(mapped,bytes.data(),bytes.size());
            result->Unmap(0,nullptr);
            return result;
        }
        Resource Stage(Resource& upload)
        {
            auto gpu=Buffer(upload->GetDesc().Width,D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(gpu.Get(),upload.Get());
            Transition(gpu.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            return gpu;
        }
        void Finish()
        {
            Require(list->Close(),"close");
            ID3D12CommandList* commands[]{list.Get()};
            queue->ExecuteCommandLists(1,commands);
            Require(queue->Signal(fence.Get(),++serial),"signal");
            Require(fence->SetEventOnCompletion(serial,nullptr),"wait");
            Require(device->GetDeviceRemovedReason(),"device lost");
            Require(allocator->Reset(),"reset allocator");
            Require(list->Reset(allocator.Get(),nullptr),"reset list");
        }
        UINT Time()
        {
            if (stamp>=TimestampCount) throw std::logic_error("query budget");
            list->EndQuery(clock.Get(),D3D12_QUERY_TYPE_TIMESTAMP,stamp);
            return stamp++;
        }
    };
}

int main(int argc,char** argv) try
{
    if (argc!=2) throw std::invalid_argument("expected a study directory");
    const std::filesystem::path dir = argv[1];
    Lab gpu;
    if (!gpu.Init())
    {
        std::cerr << "No hardware DXR 1.1 adapter available\n";
        return 77;
    }
    const auto code=Read(dir/"visibility.dxil",1);
    gpu.Pipeline(code);
    const auto v=Read(dir/"vertices.bin",12), i=Read(dir/"indices.bin",12);
    for (std::size_t n=0; n<i.size(); n+=4)
    {
        UINT index{};
        std::memcpy(&index,i.data()+n,4);
        if (index>=v.size()/12) throw std::runtime_error("invalid study vertex index");
    }
    auto vertexHost=gpu.Upload(v), indexHost=gpu.Upload(i);
    auto vertices=gpu.Stage(vertexHost), indices=gpu.Stage(indexHost);
    D3D12_RAYTRACING_GEOMETRY_DESC mesh{};
    mesh.Type=D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    mesh.Flags=D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    mesh.Triangles.VertexFormat=DXGI_FORMAT_R32G32B32_FLOAT;
    mesh.Triangles.IndexFormat=DXGI_FORMAT_R32_UINT;
    mesh.Triangles.VertexCount=static_cast<UINT>(v.size()/12);
    mesh.Triangles.IndexCount=static_cast<UINT>(i.size()/4);
    mesh.Triangles.VertexBuffer={vertices->GetGPUVirtualAddress(),12};
    mesh.Triangles.IndexBuffer=indices->GetGPUVirtualAddress();

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom{}, top{};
    auto& input=bottom.Inputs;
    input.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    input.Flags=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
    input.NumDescs=1;
    input.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;
    input.pGeometryDescs=&mesh;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO low{}, high{};
    gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&input,&low);
    auto blas=gpu.Buffer(low.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    bottom.DestAccelerationStructureData=blas->GetGPUVirtualAddress();
    D3D12_RAYTRACING_INSTANCE_DESC instance{};
    instance.Transform[0][0]=instance.Transform[1][1]=instance.Transform[2][2]=1;
    instance.InstanceMask=255;
    instance.AccelerationStructure=bottom.DestAccelerationStructureData;
    auto instanceHost=gpu.Upload(std::as_bytes(std::span(&instance,1)));
    top.Inputs.Type=D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    top.Inputs.NumDescs=1;
    top.Inputs.Flags=input.Flags;
    top.Inputs.DescsLayout=D3D12_ELEMENTS_LAYOUT_ARRAY;
    top.Inputs.InstanceDescs=instanceHost->GetGPUVirtualAddress();
    gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&top.Inputs,&high);
    auto tlas=gpu.Buffer(high.ResultDataMaxSizeInBytes,D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    top.DestAccelerationStructureData=tlas->GetGPUVirtualAddress();
    const auto workSize=std::max(low.ScratchDataSizeInBytes,high.ScratchDataSizeInBytes);
    auto scratch=gpu.Buffer(workSize,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    bottom.ScratchAccelerationStructureData=top.ScratchAccelerationStructureData=scratch->GetGPUVirtualAddress();
    gpu.Finish();
    const auto begin=gpu.Time();
    gpu.list->BuildRaytracingAccelerationStructure(&bottom,0,nullptr);
    gpu.Barrier();
    gpu.list->BuildRaytracingAccelerationStructure(&top,0,nullptr);
    gpu.Barrier();
    const auto built=gpu.Time();
    gpu.Finish();
    scratch.Reset();
    indexHost.Reset();
    vertexHost.Reset();
    constexpr U64 imageBytes=10ull*Pixels*sizeof(float);
    auto surface=gpu.Buffer(Pixels*32ull,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto cube=gpu.Buffer(Tile*Tile*6ull*4,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto images=gpu.Buffer(imageBytes,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto readback=gpu.Buffer(imageBytes,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_HEAP_TYPE_READBACK);
    auto times=gpu.Buffer(TimestampCount*8,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_HEAP_TYPE_READBACK);
    constexpr std::array<UINT,5> rays{0,1,4,16,128};
    struct Sample { UINT view, count, slice, start, end; };
    std::vector<Sample> logs;
    const auto bind=[&] {
        gpu.list->SetPipelineState(gpu.pso.Get());
        gpu.list->SetComputeRootSignature(gpu.root.Get());
        gpu.list->SetComputeRootShaderResourceView(0,tlas->GetGPUVirtualAddress());
        gpu.list->SetComputeRootShaderResourceView(1,vertices->GetGPUVirtualAddress());
        gpu.list->SetComputeRootShaderResourceView(2,indices->GetGPUVirtualAddress());
        gpu.list->SetComputeRootUnorderedAccessView(3,surface->GetGPUVirtualAddress());
        gpu.list->SetComputeRootUnorderedAccessView(4,cube->GetGPUVirtualAddress());
        gpu.list->SetComputeRootUnorderedAccessView(5,images->GetGPUVirtualAddress());
    };
    for (UINT view=0;view<2;++view)
    {
        const auto run=[&](UINT mode,UINT count,UINT slice) {
            const std::array constants{mode,count,slice,view};
            gpu.list->SetComputeRoot32BitConstants(6,4,constants.data(),0);
            gpu.list->Dispatch(((mode==0?Tile*6:Width)+7)/8,((mode==0?Tile:Height)+7)/8,1);
            gpu.Barrier();
        };
        bind();
        run(0,0,0);
        run(1,0,0);
        for (UINT slice=0;slice<rays.size();++slice) run(slice?3u:2u,rays[slice],slice);
        gpu.Finish();
        for (UINT turn=0;turn<Repeats;++turn)
        {
            bind();
            for (UINT slot=0;slot<rays.size();++slot)
            {
                const auto slice=(slot+turn)%static_cast<UINT>(rays.size());
                const auto start=gpu.Time();
                run(slice?3u:2u,rays[slice],slice);
                const auto end=gpu.Time();
                logs.push_back({view,rays[slice],slice,start,end});
            }
            gpu.Finish();
        }
    }
    gpu.Transition(images.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    const auto copyBegin=gpu.Time();
    gpu.list->CopyResource(readback.Get(),images.Get());
    const auto copyEnd=gpu.Time();
    gpu.list->ResolveQueryData(gpu.clock.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,gpu.stamp,times.Get(),0);
    gpu.Finish();
    void* mapped=nullptr;
    const D3D12_RANGE none{};
    Require(readback->Map(0,nullptr,&mapped),"map visibility");
    std::ofstream pixels(dir/"images.bin",std::ios::binary);
    pixels.write(static_cast<const char*>(mapped),imageBytes);
    pixels.close();
    readback->Unmap(0,&none);
    Require(times->Map(0,nullptr,&mapped),"map time");
    const auto* t=static_cast<const U64*>(mapped);
    const auto ms=[&](UINT a,UINT b) {return static_cast<double>(t[b]-t[a])*1000./static_cast<double>(gpu.frequency);};
    const auto heap=[&](const Resource& buffer) {
        const auto desc=buffer->GetDesc();
        return gpu.device->GetResourceAllocationInfo(0,1,&desc).SizeInBytes;
    };
    std::ofstream json(dir/"gpu.json");
    json << "{\"buildMs\":" << ms(begin,built) << ",\"resultBytes\":" << low.ResultDataMaxSizeInBytes+high.ResultDataMaxSizeInBytes
         << ",\"asAllocationBytes\":" << heap(blas)+heap(tlas) << ",\"scratchBytes\":" << workSize
         << ",\"inputBytes\":" << heap(vertices)+heap(indices) << ",\"surfaceBytes\":" << heap(surface)
         << ",\"cubeBytes\":" << heap(cube) << ",\"copyMs\":" << ms(copyBegin,copyEnd)
         << ",\"width\":" << Width << ",\"height\":" << Height << ",\"timings\":[";
    bool comma=false;
    for (const auto& s:logs)
    {
        if (comma) json << ',';
        comma=true;
        json << "[" << s.view << ',' << s.slice << ',' << s.count << ',' << ms(s.start,s.end) << "]";
    }
    json << "]}\n";
    json.close();
    times->Unmap(0,&none);
    if (!json || !pixels) throw std::runtime_error("study readback could not be written");
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}

