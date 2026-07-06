#include "D3D12DepthBuffer.h"

#include "D3D12CommandQueue.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    D3D12DepthBuffer::~D3D12DepthBuffer()
    {
        Reset();
    }

    void D3D12DepthBuffer::Init(
        ID3D12Device* device,
        std::uint32_t width,
        std::uint32_t height,
        Ant::RHI::Format format,
        std::string debugName,
        std::shared_ptr<D3D12CommandQueue> ownerQueue)
    {
        if (device == nullptr)
        {
            throw std::runtime_error("D3D12 depth buffer requires a valid device");
        }

        const DXGI_FORMAT dxgiFormat = ToDxgiFormat(format);
        if (dxgiFormat == DXGI_FORMAT_UNKNOWN || !Ant::RHI::GetFormatInfo(format).m_bIsDepthStencil)
        {
            throw std::runtime_error("D3D12 depth buffer requires a supported depth-stencil format");
        }

        m_Device = device;
        m_OwnerQueue = std::move(ownerQueue);
        m_Width = std::max(width, 1u);
        m_Height = std::max(height, 1u);
        m_Format = dxgiFormat;
        m_DebugName = std::move(debugName);
        CreateResources();
    }

    void D3D12DepthBuffer::Resize(std::uint32_t width, std::uint32_t height)
    {
        if (m_Device == nullptr)
        {
            throw std::runtime_error("D3D12 depth buffer Resize called before Init");
        }

        const std::uint32_t clampedWidth = std::max(width, 1u);
        const std::uint32_t clampedHeight = std::max(height, 1u);
        if (m_Resource != nullptr && clampedWidth == m_Width && clampedHeight == m_Height)
        {
            return;
        }

        m_Width = clampedWidth;
        m_Height = clampedHeight;
        CreateResources();
    }

    void D3D12DepthBuffer::Reset() noexcept
    {
        ReleaseResources();
        m_Device.Reset();
        m_OwnerQueue.reset();
        m_Width = 0;
        m_Height = 0;
        m_Format = DXGI_FORMAT_UNKNOWN;
        m_DebugName.clear();
    }

    bool D3D12DepthBuffer::IsValid() const noexcept
    {
        return m_Device != nullptr && m_Resource != nullptr && m_DsvHeap != nullptr;
    }

    std::uint32_t D3D12DepthBuffer::GetWidth() const noexcept
    {
        return m_Width;
    }

    std::uint32_t D3D12DepthBuffer::GetHeight() const noexcept
    {
        return m_Height;
    }

    DXGI_FORMAT D3D12DepthBuffer::GetFormat() const noexcept
    {
        return m_Format;
    }

    ID3D12Resource* D3D12DepthBuffer::GetResource() const noexcept
    {
        return m_Resource.Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12DepthBuffer::GetDepthStencilView() const noexcept
    {
        return m_DsvHeap != nullptr
            ? m_DsvHeap->GetCPUDescriptorHandleForHeapStart()
            : D3D12_CPU_DESCRIPTOR_HANDLE{};
    }

    void D3D12DepthBuffer::CreateResources()
    {
        ReleaseResources();

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_DsvHeap)),
            "Create D3D12 depth-stencil descriptor heap");

        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resourceDesc.Alignment = 0;
        resourceDesc.Width = m_Width;
        resourceDesc.Height = m_Height;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = m_Format;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.SampleDesc.Quality = 0;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        resourceDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

        D3D12_CLEAR_VALUE clearValue{};
        clearValue.Format = m_Format;
        clearValue.DepthStencil.Depth = 1.0f;
        clearValue.DepthStencil.Stencil = 0;

        ThrowIfFailed(
            m_Device->CreateCommittedResource(
                &heapProperties,
                D3D12_HEAP_FLAG_NONE,
                &resourceDesc,
                D3D12_RESOURCE_STATE_DEPTH_WRITE,
                &clearValue,
                IID_PPV_ARGS(&m_Resource)),
            "Create D3D12 depth-stencil resource");

        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = m_Format;
        dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        dsvDesc.Flags = D3D12_DSV_FLAG_NONE;
        dsvDesc.Texture2D.MipSlice = 0;
        m_Device->CreateDepthStencilView(
            m_Resource.Get(),
            &dsvDesc,
            m_DsvHeap->GetCPUDescriptorHandleForHeapStart());
    }

    void D3D12DepthBuffer::ReleaseResources() noexcept
    {
        if (m_DsvHeap != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_DsvHeap.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
        else
        {
            m_DsvHeap.Reset();
        }

        if (m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_Resource.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
        else
        {
            m_Resource.Reset();
        }
    }
}
