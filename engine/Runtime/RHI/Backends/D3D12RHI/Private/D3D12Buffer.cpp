#include "D3D12Buffer.h"

#include "D3D12CommandQueue.h"

#include <Windows.h>

#include <cstring>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        D3D12_RESOURCE_DESC MakeBufferResourceDesc(std::uint64_t sizeInBytes)
        {
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Alignment = 0;
            desc.Width = sizeInBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.Flags = D3D12_RESOURCE_FLAG_NONE;
            return desc;
        }

        D3D12_HEAP_PROPERTIES MakeHeapProperties(D3D12_HEAP_TYPE type) noexcept
        {
            D3D12_HEAP_PROPERTIES heapProperties{};
            heapProperties.Type = type;
            heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
            heapProperties.CreationNodeMask = 1;
            heapProperties.VisibleNodeMask = 1;
            return heapProperties;
        }

        bool UsesDefaultHeap(Ant::RHI::BufferUsage usage) noexcept
        {
            switch (usage)
            {
            case Ant::RHI::BufferUsage::Vertex:
            case Ant::RHI::BufferUsage::Index:
                return true;
            case Ant::RHI::BufferUsage::Uniform:
            default:
                return false;
            }
        }

        D3D12_RESOURCE_STATES GetStaticDrawBufferState() noexcept
        {
            return D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                D3D12_RESOURCE_STATE_INDEX_BUFFER;
        }

        void CopyInitialDataToUploadBuffer(
            ID3D12Resource* uploadResource,
            const Ant::RHI::BufferInitialData& initialData)
        {
            void* mappedData = nullptr;
            D3D12_RANGE readRange{0, 0};
            ThrowIfFailed(uploadResource->Map(0, &readRange, &mappedData), "Map D3D12 upload buffer");
            std::memcpy(mappedData, initialData.m_Data, static_cast<std::size_t>(initialData.m_SizeInBytes));
            uploadResource->Unmap(0, nullptr);
        }

        void WaitForBufferUpload(
            ID3D12Device* device,
            ID3D12CommandQueue* nativeQueue)
        {
            ComPtr<ID3D12Fence> fence;
            ThrowIfFailed(
                device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)),
                "Create D3D12 buffer upload fence");
            ThrowIfFailed(nativeQueue->Signal(fence.Get(), 1), "Signal D3D12 buffer upload fence");
            if (fence->GetCompletedValue() >= 1)
            {
                return;
            }

            HANDLE eventHandle = CreateEvent(nullptr, FALSE, FALSE, nullptr);
            if (eventHandle == nullptr)
            {
                throw std::runtime_error("Create D3D12 buffer upload fence event failed");
            }
            ThrowIfFailed(
                fence->SetEventOnCompletion(1, eventHandle),
                "Set D3D12 buffer upload fence completion event");
            WaitForSingleObject(eventHandle, INFINITE);
            CloseHandle(eventHandle);
        }

        void UploadInitialDataToDefaultBuffer(
            ID3D12Device* device,
            D3D12CommandQueue& ownerQueue,
            ID3D12Resource* destinationResource,
            const Ant::RHI::BufferInitialData& initialData)
        {
            const D3D12_HEAP_PROPERTIES uploadHeapProperties =
                MakeHeapProperties(D3D12_HEAP_TYPE_UPLOAD);
            const D3D12_RESOURCE_DESC uploadDesc =
                MakeBufferResourceDesc(initialData.m_SizeInBytes);

            ComPtr<ID3D12Resource> uploadResource;
            ThrowIfFailed(
                device->CreateCommittedResource(
                    &uploadHeapProperties,
                    D3D12_HEAP_FLAG_NONE,
                    &uploadDesc,
                    D3D12_RESOURCE_STATE_GENERIC_READ,
                    nullptr,
                    IID_PPV_ARGS(&uploadResource)),
                "Create D3D12 buffer upload resource");

            CopyInitialDataToUploadBuffer(uploadResource.Get(), initialData);

            ComPtr<ID3D12CommandAllocator> commandAllocator;
            ThrowIfFailed(
                device->CreateCommandAllocator(
                    D3D12_COMMAND_LIST_TYPE_DIRECT,
                    IID_PPV_ARGS(&commandAllocator)),
                "Create D3D12 buffer upload command allocator");

            ComPtr<ID3D12GraphicsCommandList> commandList;
            ThrowIfFailed(
                device->CreateCommandList(
                    0,
                    D3D12_COMMAND_LIST_TYPE_DIRECT,
                    commandAllocator.Get(),
                    nullptr,
                    IID_PPV_ARGS(&commandList)),
                "Create D3D12 buffer upload command list");

            commandList->CopyBufferRegion(
                destinationResource,
                0,
                uploadResource.Get(),
                0,
                initialData.m_SizeInBytes);

            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = destinationResource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter = GetStaticDrawBufferState();
            commandList->ResourceBarrier(1, &barrier);

            ThrowIfFailed(commandList->Close(), "Close D3D12 buffer upload command list");

            ID3D12CommandList* commandLists[] = {commandList.Get()};
            ID3D12CommandQueue* nativeQueue = ownerQueue.GetNativeQueue();
            nativeQueue->ExecuteCommandLists(1, commandLists);
            WaitForBufferUpload(device, nativeQueue);
        }
    }

    D3D12Buffer::D3D12Buffer(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> ownerQueue,
        const Ant::RHI::BufferDesc& desc,
        const Ant::RHI::BufferInitialData* initialData)
        : m_Desc(desc)
        , m_OwnerQueue(std::move(ownerQueue))
    {
        if (device == nullptr)
        {
            throw std::runtime_error("D3D12Buffer requires a valid D3D12 device");
        }

        if (m_Desc.m_SizeInBytes == 0)
        {
            throw std::runtime_error("D3D12Buffer requires a non-zero size");
        }

        if (initialData != nullptr && initialData->m_SizeInBytes > 0)
        {
            if (initialData->m_Data == nullptr)
            {
                throw std::runtime_error("D3D12Buffer initial data has a size but no data pointer");
            }

            if (initialData->m_SizeInBytes != m_Desc.m_SizeInBytes)
            {
                throw std::runtime_error("D3D12Buffer initial data size must match the buffer size");
            }
        }

        const D3D12_RESOURCE_DESC resourceDesc = MakeBufferResourceDesc(m_Desc.m_SizeInBytes);
        if (UsesDefaultHeap(m_Desc.m_Usage))
        {
            if (initialData != nullptr && initialData->m_SizeInBytes > 0 && m_OwnerQueue == nullptr)
            {
                throw std::runtime_error("D3D12Buffer initial upload requires an owner queue");
            }

            const D3D12_HEAP_PROPERTIES heapProperties =
                MakeHeapProperties(D3D12_HEAP_TYPE_DEFAULT);
            const D3D12_RESOURCE_STATES initialState =
                initialData != nullptr && initialData->m_SizeInBytes > 0
                    ? D3D12_RESOURCE_STATE_COPY_DEST
                    : GetStaticDrawBufferState();

            ThrowIfFailed(
                device->CreateCommittedResource(
                    &heapProperties,
                    D3D12_HEAP_FLAG_NONE,
                    &resourceDesc,
                    initialState,
                    nullptr,
                    IID_PPV_ARGS(&m_Resource)),
                "Create D3D12 default buffer");

            if (initialData != nullptr && initialData->m_SizeInBytes > 0)
            {
                UploadInitialDataToDefaultBuffer(
                    device,
                    *m_OwnerQueue,
                    m_Resource.Get(),
                    *initialData);
            }
            return;
        }

        const D3D12_HEAP_PROPERTIES heapProperties =
            MakeHeapProperties(D3D12_HEAP_TYPE_UPLOAD);
        ThrowIfFailed(
            device->CreateCommittedResource(
                &heapProperties,
                D3D12_HEAP_FLAG_NONE,
                &resourceDesc,
                D3D12_RESOURCE_STATE_GENERIC_READ,
                nullptr,
                IID_PPV_ARGS(&m_Resource)),
            "Create D3D12 buffer");

        if (initialData != nullptr && initialData->m_SizeInBytes > 0)
        {
            CopyInitialDataToUploadBuffer(m_Resource.Get(), *initialData);
        }
    }

    D3D12Buffer::~D3D12Buffer()
    {
        if (m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_Resource.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
    }

    const Ant::RHI::BufferDesc& D3D12Buffer::GetDesc() const noexcept
    {
        return m_Desc;
    }

    ID3D12Resource* D3D12Buffer::GetNativeResource() const noexcept
    {
        return m_Resource.Get();
    }

    ComPtr<ID3D12Resource> D3D12Buffer::GetNativeResourceRef() const noexcept
    {
        return m_Resource;
    }
}
