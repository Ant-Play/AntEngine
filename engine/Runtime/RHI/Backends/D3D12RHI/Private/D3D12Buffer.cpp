#include "D3D12Buffer.h"

#include "D3D12CommandQueue.h"

#include <Windows.h>

#include <cstring>
#include <limits>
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
            case Ant::RHI::BufferUsage::Copy:
            case Ant::RHI::BufferUsage::Storage:
                return true;
            case Ant::RHI::BufferUsage::Uniform:
            default:
                return false;
            }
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

        if (m_Desc.m_SizeInBytes == 0 || m_Desc.m_SizeInBytes > std::numeric_limits<std::size_t>::max() ||
            m_Desc.m_Usage == Ant::RHI::BufferUsage::Unknown)
        {
            throw std::runtime_error("D3D12Buffer requires a valid size and usage");
        }
        m_State->m_Access = Ant::RHI::GetDefaultBufferAccess(m_Desc.m_Usage);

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

        D3D12_RESOURCE_DESC resourceDesc = MakeBufferResourceDesc(m_Desc.m_SizeInBytes);
        if (m_Desc.m_Usage == Ant::RHI::BufferUsage::Storage)
        {
            resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        }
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
                    : D3D12_RESOURCE_STATE_COMMON;

            ThrowIfFailed(
                device->CreateCommittedResource(
                    &heapProperties,
                    D3D12_HEAP_FLAG_NONE,
                    &resourceDesc,
                    initialState,
                    nullptr,
                    IID_PPV_ARGS(&m_Resource)),
                "Create D3D12 default buffer");
            SetD3D12DebugName(*m_Resource.Get(), m_Desc.m_DebugName);

            if (initialData != nullptr && initialData->m_SizeInBytes > 0)
            {
                m_UploadFence = m_OwnerQueue->SubmitUpload(
                    *m_Resource.Get(), initialData->m_SizeInBytes, 16,
                    [this, initialData](ID3D12GraphicsCommandList& commands, ID3D12Resource& page,
                                        std::uint64_t offset, std::uint8_t* mapped)
                    {
                        std::memcpy(mapped, initialData->m_Data, static_cast<std::size_t>(initialData->m_SizeInBytes));
                        commands.CopyBufferRegion(m_Resource.Get(), 0, &page, offset, initialData->m_SizeInBytes);
                        D3D12_RESOURCE_BARRIER barrier{};
                        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                        barrier.Transition.pResource = m_Resource.Get();
                        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
                        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
                        commands.ResourceBarrier(1, &barrier);
                    });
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
        SetD3D12DebugName(*m_Resource.Get(), m_Desc.m_DebugName);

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

    Ant::RHI::ResourceAccess D3D12Buffer::GetCurrentAccess() const noexcept
    {
        return m_State->m_Access;
    }

    void D3D12Buffer::SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept
    {
        m_State->m_Access = access;
    }

    Ant::RHI::UploadDependency D3D12Buffer::GetUploadDependency() const noexcept
    {
        return {m_OwnerQueue.get(), m_UploadFence};
    }

    std::shared_ptr<D3D12ResourceAccessState> D3D12Buffer::GetAccessState() const noexcept
    {
        return m_State;
    }

    const D3D12CommandQueue* D3D12Buffer::GetOwnerQueue() const noexcept
    {
        return m_OwnerQueue.get();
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
