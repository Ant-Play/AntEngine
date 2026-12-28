#include "D3D12Buffer.h"

#include "D3D12CommandQueue.h"

#include <Windows.h>

#include <algorithm>
#include <array>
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
            initialData.CopyTo(mappedData);
            uploadResource->Unmap(0, nullptr);
        }

    }

    D3D12_RESOURCE_DESC DescribeBuffer(const RHI::BufferDesc& desc) noexcept
    {
        auto native = MakeBufferResourceDesc(desc.m_SizeInBytes);
        if (desc.m_Usage == RHI::BufferUsage::Storage)
            native.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return native;
    }

    D3D12Buffer::D3D12Buffer(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> ownerQueue,
        const Ant::RHI::BufferDesc& desc,
        const Ant::RHI::BufferInitialData* initialData,
        D3D12TransientPlacement placement)
        : m_Desc(desc)
        , m_OwnerQueue(std::move(ownerQueue))
        , m_Placement(std::move(placement))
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

        if (initialData != nullptr && (initialData->m_SizeInBytes > 0 || initialData->m_bStoragePrefix))
        {
            if (!initialData->HasValidSource())
            {
                throw std::runtime_error("D3D12Buffer initial data must provide a contiguous source or complete parts");
            }

            if (!initialData->Fits(m_Desc))
            {
                throw std::runtime_error("D3D12Buffer initial data size must match the buffer size");
            }
        }

        const auto resourceDesc = DescribeBuffer(m_Desc);
        if (m_Placement.m_Heap)
        {
            if (initialData || !UsesDefaultHeap(m_Desc.m_Usage))
                throw std::invalid_argument("Placed D3D12 buffers require default heap usage and no initial upload");
            ThrowIfFailed(device->CreatePlacedResource(m_Placement.m_Heap.Get(), m_Placement.m_Offset,
                &resourceDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&m_Resource)),
                "Create placed D3D12 buffer");
            SetD3D12DebugName(*m_Resource.Get(), m_Desc.m_DebugName);
            return;
        }
        if (m_Desc.m_Usage == Ant::RHI::BufferUsage::HostRead)
        {
            if (initialData != nullptr || !m_OwnerQueue)
                throw std::invalid_argument("D3D12 host read buffer requires an owner queue without initial data");
            const auto properties = MakeHeapProperties(D3D12_HEAP_TYPE_READBACK);
            ThrowIfFailed(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE,
                &resourceDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_Resource)),
                "Create D3D12 host read buffer");
            SetD3D12DebugName(*m_Resource.Get(), m_Desc.m_DebugName);
            return;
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
                const auto total = initialData->m_SizeInBytes;
                const std::array contiguous{std::span(static_cast<const std::byte*>(initialData->m_Data),
                    initialData->m_Data ? static_cast<std::size_t>(total) : 0u)};
                std::span<const std::span<const std::byte>> parts = initialData->m_Parts.empty() ?
                    std::span<const std::span<const std::byte>>(contiguous) : initialData->m_Parts;
                std::size_t positionInPart = 0;
                // A buffer can exceed the staging pool's largest page. Each submission owns
                // the destination through its fence, including if a later submission fails.
                const auto limit = total > D3D12UploadPages::MaxPageBytes ? D3D12UploadPages::DefaultPageBytes : total;
                for (std::uint64_t start = 0; start < total;)
                {
                    const auto count = std::min(limit, total - start);
                    m_UploadFence = m_OwnerQueue->SubmitUpload(*m_Resource.Get(), count, 16,
                        [&](ID3D12GraphicsCommandList& commands, ID3D12Resource& page,
                            std::uint64_t pageOffset, std::uint8_t* mapped) {
                            for (std::size_t copied = 0; copied < count;)
                            {
                                const auto tail = parts.front().subspan(positionInPart);
                                const auto bytes = std::min(tail.size(), static_cast<std::size_t>(count) - copied);
                                if (bytes)
                                    std::memcpy(mapped + copied, tail.data(), bytes);
                                copied += bytes;
                                positionInPart += bytes;
                                if (positionInPart == parts.front().size())
                                {
                                    parts = parts.subspan(1);
                                    positionInPart = 0;
                                }
                            }
                            commands.CopyBufferRegion(m_Resource.Get(), start, &page, pageOffset, count);
                            // Subsequent copies promote this COMMON buffer back to COPY_DEST.
                            D3D12_RESOURCE_BARRIER barrier{};
                            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                            barrier.Transition.pResource = m_Resource.Get();
                            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
                            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COMMON;
                            commands.ResourceBarrier(1, &barrier);
                        });
                    start += count;
                }
                m_StreamedBytes = m_Desc.m_SizeInBytes;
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
        if (!m_Placement.m_Heap && m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            m_OwnerQueue->DeferredDeleteResource(std::move(m_Resource));
        }
    }

    bool D3D12Buffer::UploadStreamedRange(std::uint64_t offset, std::span<const std::byte> bytes, bool wait)
    {
        using namespace Ant::RHI;
        if (!m_OwnerQueue || m_Placement.m_Heap ||
            (m_Desc.m_Usage != BufferUsage::Vertex && m_Desc.m_Usage != BufferUsage::Index) ||
            GetCurrentAccess() != ResourceAccess::VertexOrIndexBuffer || offset != m_StreamedBytes ||
            bytes.empty() || bytes.size() > m_Desc.m_SizeInBytes - offset)
            throw std::invalid_argument("D3D12 streamed buffers require contiguous vertex or index upload ranges");

        // The default buffer starts in COMMON and is used exclusively on this queue.
        // The copy promotes it to COPY_DEST and it decays at the end of the upload submission.
        const auto record = [&](ID3D12GraphicsCommandList& commands, ID3D12Resource& page,
                                std::uint64_t pageOffset, std::uint8_t* mapped) {
            std::memcpy(mapped, bytes.data(), bytes.size());
            commands.CopyBufferRegion(m_Resource.Get(), offset, &page, pageOffset, bytes.size());
        };
        const auto fence = wait ? m_OwnerQueue->SubmitUpload(*m_Resource.Get(), bytes.size(), 16, record)
                                : m_OwnerQueue->TrySubmitUpload(*m_Resource.Get(), bytes.size(), 16, record);
        if (!fence)
            return false;
        m_UploadFence = fence;
        m_StreamedBytes += bytes.size();
        return true;
    }

    const Ant::RHI::BufferDesc& D3D12Buffer::GetDesc() const noexcept
    {
        return m_Desc;
    }

    bool D3D12Buffer::ReadBytes(
        std::uint64_t fence, std::uint64_t offset, std::span<std::byte> destination) const
    {
        if (m_Desc.m_Usage != Ant::RHI::BufferUsage::HostRead || fence == 0 ||
            fence > m_OwnerQueue->GetCompletedFenceValue() || offset > m_Desc.m_SizeInBytes ||
            destination.size() > m_Desc.m_SizeInBytes - offset)
            return false;
        const D3D12_RANGE readRange{static_cast<SIZE_T>(offset), static_cast<SIZE_T>(offset + destination.size())};
        void* mapped = nullptr;
        ThrowIfFailed(m_Resource->Map(0, &readRange, &mapped), "Map D3D12 host read buffer");
        std::memcpy(destination.data(), static_cast<const std::byte*>(mapped) + offset, destination.size());
        const D3D12_RANGE written{0, 0};
        m_Resource->Unmap(0, &written);
        return true;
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
