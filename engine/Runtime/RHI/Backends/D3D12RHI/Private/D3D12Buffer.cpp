#include "D3D12Buffer.h"

#include "D3D12CommandQueue.h"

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

        // Task 4 uses upload heap buffers as temporary first-mesh plumbing; Task 5 will promote static
        // vertex/index data into GPU-local resources when the real mesh pipeline lands.
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        const D3D12_RESOURCE_DESC resourceDesc = MakeBufferResourceDesc(m_Desc.m_SizeInBytes);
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
            void* mappedData = nullptr;
            D3D12_RANGE readRange{0, 0};
            ThrowIfFailed(m_Resource->Map(0, &readRange, &mappedData), "Map D3D12 upload buffer");
            std::memcpy(mappedData, initialData->m_Data, static_cast<std::size_t>(initialData->m_SizeInBytes));
            m_Resource->Unmap(0, nullptr);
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
