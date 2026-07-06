#include "D3D12Texture.h"

#include "D3D12CommandQueue.h"
#include "D3D12Device.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        bool IsColorFormat(Ant::RHI::Format format) noexcept
        {
            const Ant::RHI::FormatInfo info = Ant::RHI::GetFormatInfo(format);
            return info.m_BytesPerPixel > 0 && !info.m_bIsDepthStencil;
        }
    }

    D3D12Texture::D3D12Texture(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> ownerQueue,
        D3D12Device& descriptorOwner,
        const Ant::RHI::TextureDesc& desc)
        : m_Device(device)
        , m_OwnerQueue(std::move(ownerQueue))
        , m_DescriptorOwner(&descriptorOwner)
        , m_Desc(desc)
        , m_Format(ToDxgiFormat(desc.m_Format))
    {
        if (m_Device == nullptr)
        {
            throw std::runtime_error("D3D12 texture requires a valid device");
        }

        m_Desc.m_Width = std::max(m_Desc.m_Width, 1u);
        m_Desc.m_Height = std::max(m_Desc.m_Height, 1u);
        ValidateDesc();
        CreateResource();

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget))
        {
            CreateRenderTargetView();
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
        {
            CreateShaderResourceView();
        }
    }

    D3D12Texture::~D3D12Texture()
    {
        FreeShaderResourceView();
        m_DepthBuffer.Reset();
        if (m_RtvHeap != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_RtvHeap.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
        if (m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_Resource.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
    }

    const Ant::RHI::TextureDesc& D3D12Texture::GetDesc() const noexcept
    {
        return m_Desc;
    }

    Ant::RHI::ShaderResourceViewHandle D3D12Texture::GetShaderResourceView() const noexcept
    {
        return Ant::RHI::ShaderResourceViewHandle{.m_Value = m_SrvGpuDescriptor.ptr};
    }

    Ant::RHI::ResourceAccess D3D12Texture::GetCurrentAccess() const noexcept
    {
        return m_CurrentAccess;
    }

    void D3D12Texture::SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept
    {
        m_CurrentAccess = access;
    }

    ID3D12Resource* D3D12Texture::GetResource() const noexcept
    {
        return m_Resource.Get();
    }

    ComPtr<ID3D12Resource> D3D12Texture::GetResourceRef() const
    {
        return m_Resource;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Texture::GetRenderTargetView() const
    {
        if (!m_bHasRenderTargetView || m_RtvHeap == nullptr)
        {
            throw std::runtime_error("D3D12 texture does not have a render target view");
        }

        return m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
    }

    D3D12DepthBuffer& D3D12Texture::GetOrCreateDepthBuffer(
        const Ant::RHI::DepthAttachmentDesc& desc)
    {
        const DXGI_FORMAT depthFormat = ToDxgiFormat(desc.m_Format);
        if (!m_DepthBuffer.IsValid() || m_DepthBuffer.GetFormat() != depthFormat)
        {
            m_DepthBuffer.Init(
                m_Device.Get(),
                m_Desc.m_Width,
                m_Desc.m_Height,
                desc.m_Format,
                m_Desc.m_DebugName.empty() ? "TextureDepth" : m_Desc.m_DebugName + "Depth",
                m_OwnerQueue);
        }
        else
        {
            m_DepthBuffer.Resize(m_Desc.m_Width, m_Desc.m_Height);
        }

        return m_DepthBuffer;
    }

    DXGI_FORMAT D3D12Texture::GetFormat() const noexcept
    {
        return m_Format;
    }

    std::uint32_t D3D12Texture::GetWidth() const noexcept
    {
        return m_Desc.m_Width;
    }

    std::uint32_t D3D12Texture::GetHeight() const noexcept
    {
        return m_Desc.m_Height;
    }

    bool D3D12Texture::HasShaderResourceView() const noexcept
    {
        return m_bHasShaderResourceView;
    }

    D3D12_RESOURCE_STATES D3D12Texture::GetCurrentState() const noexcept
    {
        return m_CurrentState;
    }

    void D3D12Texture::SetCurrentState(D3D12_RESOURCE_STATES state) noexcept
    {
        m_CurrentState = state;
    }

    void D3D12Texture::ValidateDesc() const
    {
        if (m_Format == DXGI_FORMAT_UNKNOWN)
        {
            throw std::runtime_error("D3D12 texture requires a supported format");
        }

        if (m_Desc.m_Usage == Ant::RHI::TextureUsage::None)
        {
            throw std::runtime_error("D3D12 texture requires at least one usage flag");
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::DepthStencil))
        {
            throw std::runtime_error("D3D12 texture depth-stencil resources are not exposed yet");
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget) &&
            !IsColorFormat(m_Desc.m_Format))
        {
            throw std::runtime_error("D3D12 render target texture requires a color format");
        }
    }

    void D3D12Texture::CreateResource()
    {
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resourceDesc.Alignment = 0;
        resourceDesc.Width = m_Desc.m_Width;
        resourceDesc.Height = m_Desc.m_Height;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = m_Format;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.SampleDesc.Quality = 0;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        resourceDesc.Flags = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::RenderTarget)
            ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
            : D3D12_RESOURCE_FLAG_NONE;

        D3D12_CLEAR_VALUE clearValue{};
        D3D12_CLEAR_VALUE* clearValuePtr = nullptr;
        if ((resourceDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) != 0)
        {
            clearValue.Format = m_Format;
            const std::array<float, 4> color = {
                m_Desc.m_ClearColor.m_R,
                m_Desc.m_ClearColor.m_G,
                m_Desc.m_ClearColor.m_B,
                m_Desc.m_ClearColor.m_A,
            };
            std::copy(color.begin(), color.end(), clearValue.Color);
            clearValuePtr = &clearValue;
        }

        m_CurrentState = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::ShaderResource)
            ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
            : D3D12_RESOURCE_STATE_COMMON;
        m_CurrentAccess = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::ShaderResource)
            ? Ant::RHI::ResourceAccess::ShaderResource
            : Ant::RHI::ResourceAccess::Unknown;

        ThrowIfFailed(
            m_Device->CreateCommittedResource(
                &heapProperties,
                D3D12_HEAP_FLAG_NONE,
                &resourceDesc,
                m_CurrentState,
                clearValuePtr,
                IID_PPV_ARGS(&m_Resource)),
            "Create D3D12 texture resource");
    }

    void D3D12Texture::CreateRenderTargetView()
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_RtvHeap)),
            "Create D3D12 texture RTV descriptor heap");

        m_RtvDescriptorSize =
            m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = m_Format;
        rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;
        rtvDesc.Texture2D.PlaneSlice = 0;
        m_Device->CreateRenderTargetView(
            m_Resource.Get(),
            &rtvDesc,
            m_RtvHeap->GetCPUDescriptorHandleForHeapStart());
        m_bHasRenderTargetView = true;
    }

    void D3D12Texture::CreateShaderResourceView()
    {
        if (m_DescriptorOwner == nullptr)
        {
            throw std::runtime_error("D3D12 texture requires a descriptor owner for SRV creation");
        }

        m_DescriptorOwner->AllocateShaderResourceDescriptor(
            &m_SrvCpuDescriptor,
            &m_SrvGpuDescriptor);

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = m_Format;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.PlaneSlice = 0;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
        m_Device->CreateShaderResourceView(m_Resource.Get(), &srvDesc, m_SrvCpuDescriptor);
        m_bHasShaderResourceView = true;
    }

    void D3D12Texture::FreeShaderResourceView() noexcept
    {
        if (!m_bHasShaderResourceView || m_DescriptorOwner == nullptr)
        {
            return;
        }

        try
        {
            if (m_OwnerQueue != nullptr)
            {
                m_DescriptorOwner->DeferredFreeShaderResourceDescriptor(
                    m_SrvCpuDescriptor,
                    m_SrvGpuDescriptor,
                    m_OwnerQueue->GetLastSubmittedFenceValue());
            }
            else
            {
                m_DescriptorOwner->FreeShaderResourceDescriptor(
                    m_SrvCpuDescriptor,
                    m_SrvGpuDescriptor);
            }
        }
        catch (...)
        {
        }

        m_bHasShaderResourceView = false;
        m_SrvCpuDescriptor = {};
        m_SrvGpuDescriptor = {};
    }
}
