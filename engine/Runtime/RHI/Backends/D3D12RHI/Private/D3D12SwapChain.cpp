#include "D3D12SwapChain.h"

#include "D3D12CommandQueue.h"
#include "D3D12Texture.h"

#include <Windows.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        constexpr std::uint32_t MinBackBufferCount = 2;
    }

    D3D12TextureReadback D3D12SwapChain::ReadbackBackBuffer() const
    {
        if (m_Format != DXGI_FORMAT_B8G8R8A8_UNORM)
            throw std::runtime_error("capture requires a BGRA8 swap chain");
        return ReadbackColorResource(m_Device.Get(), m_CommandQueue->GetNativeQueue(),
            GetCurrentBackBuffer(), D3D12_RESOURCE_STATE_PRESENT);
    }

    D3D12TextureReadback ReadbackBackBufferPixels(Ant::RHI::IRHISwapChain& swapChain)
    {
        auto* native = dynamic_cast<D3D12SwapChain*>(&swapChain);
        if (!native) throw std::runtime_error("capture requested for a non-D3D12 swap chain");
        return native->ReadbackBackBuffer();
    }

    D3D12SwapChain::D3D12SwapChain(
        IDXGIFactory4* factory,
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> commandQueue,
        const Ant::RHI::SwapChainDesc& desc)
        : m_Device(device)
        , m_CommandQueue(std::move(commandQueue))
        , m_BackBufferCount(std::max(desc.m_BackBufferCount, MinBackBufferCount))
        , m_Width(std::max(desc.m_Width, 1u))
        , m_Height(std::max(desc.m_Height, 1u))
        , m_Format(ToDxgiFormat(desc.m_Format))
    {
        if (desc.m_NativeWindowHandle == nullptr)
        {
            throw std::runtime_error("D3D12 swap chain requires a native window handle");
        }

        if (m_CommandQueue == nullptr)
        {
            throw std::runtime_error("D3D12 swap chain requires a command queue owner");
        }

        if (m_Format == DXGI_FORMAT_UNKNOWN)
        {
            throw std::runtime_error("D3D12 swap chain requires a supported back-buffer format");
        }

        DXGI_SWAP_CHAIN_DESC1 swapChainDesc{};
        swapChainDesc.Width = m_Width;
        swapChainDesc.Height = m_Height;
        swapChainDesc.Format = m_Format;
        swapChainDesc.SampleDesc.Count = 1;
        swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDesc.BufferCount = m_BackBufferCount;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swapChainDesc.Scaling = DXGI_SCALING_NONE;
        swapChainDesc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;

        ComPtr<IDXGISwapChain1> swapChain;
        ThrowIfFailed(
            factory->CreateSwapChainForHwnd(
                m_CommandQueue->GetNativeQueue(),
                static_cast<HWND>(desc.m_NativeWindowHandle),
                &swapChainDesc,
                nullptr,
                nullptr,
                &swapChain),
            "CreateSwapChainForHwnd");

        ThrowIfFailed(factory->MakeWindowAssociation(static_cast<HWND>(desc.m_NativeWindowHandle), DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation");
        ThrowIfFailed(swapChain.As(&m_SwapChain), "Query IDXGISwapChain3");

        D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
        rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvHeapDesc.NumDescriptors = m_BackBufferCount;
        rtvHeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&m_RtvHeap)),
            "Create RTV descriptor heap");

        m_RtvDescriptorSize = m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        CreateRenderTargetViews();
        SyncDimensionsFromBackBuffer();
    }

    std::uint32_t D3D12SwapChain::GetCurrentBackBufferIndex() const
    {
        return m_SwapChain->GetCurrentBackBufferIndex();
    }

    void D3D12SwapChain::Resize(std::uint32_t width, std::uint32_t height)
    {
        if (width == 0 || height == 0)
        {
            throw std::invalid_argument("D3D12 swap chain resize dimensions must be non-zero");
        }

        if (m_Width == width && m_Height == height)
        {
            return;
        }

        m_CommandQueue->WaitForIdle();
        ReleaseBackBuffers();
        ThrowIfFailed(
            m_SwapChain->ResizeBuffers(m_BackBufferCount, width, height, m_Format, 0),
            "Resize swap-chain buffers");
        CreateRenderTargetViews();
        if (m_DepthBuffer.IsValid())
        {
            m_DepthBuffer.Resize(width, height);
        }
        SyncDimensionsFromBackBuffer();
    }

    void D3D12SwapChain::Present(bool bEnableVSync)
    {
        ThrowIfFailed(m_SwapChain->Present(bEnableVSync ? 1u : 0u, 0), "Present swap chain");
    }

    ID3D12Resource* D3D12SwapChain::GetCurrentBackBuffer() const
    {
        return m_BackBuffers[GetCurrentBackBufferIndex()].Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12SwapChain::GetCurrentRenderTargetView() const
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(GetCurrentBackBufferIndex()) * m_RtvDescriptorSize;
        return handle;
    }

    D3D12DepthBuffer& D3D12SwapChain::GetOrCreateDepthBuffer(
        const Ant::RHI::DepthAttachmentDesc& desc)
    {
        const DXGI_FORMAT depthFormat = ToDxgiFormat(desc.m_Format);
        if (!m_DepthBuffer.IsValid() || m_DepthBuffer.GetFormat() != depthFormat)
        {
            m_DepthBuffer.Init(
                m_Device.Get(),
                m_Width,
                m_Height,
                desc.m_Format,
                "SwapChainDepth",
                m_CommandQueue);
        }
        else
        {
            m_DepthBuffer.Resize(m_Width, m_Height);
        }

        return m_DepthBuffer;
    }

    DXGI_FORMAT D3D12SwapChain::GetFormat() const noexcept
    {
        return m_Format;
    }

    std::uint32_t D3D12SwapChain::GetBackBufferCount() const noexcept
    {
        return m_BackBufferCount;
    }

    std::uint32_t D3D12SwapChain::GetWidth() const noexcept
    {
        return m_Width;
    }

    std::uint32_t D3D12SwapChain::GetHeight() const noexcept
    {
        return m_Height;
    }

    void D3D12SwapChain::CreateRenderTargetViews()
    {
        m_BackBuffers.resize(m_BackBufferCount);

        D3D12_CPU_DESCRIPTOR_HANDLE handle = m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (std::uint32_t index = 0; index < m_BackBufferCount; ++index)
        {
            ThrowIfFailed(
                m_SwapChain->GetBuffer(index, IID_PPV_ARGS(&m_BackBuffers[index])),
                "Get swap-chain back buffer");
            m_Device->CreateRenderTargetView(m_BackBuffers[index].Get(), nullptr, handle);
            handle.ptr += m_RtvDescriptorSize;
        }
    }

    void D3D12SwapChain::ReleaseBackBuffers()
    {
        for (ComPtr<ID3D12Resource>& backBuffer : m_BackBuffers)
        {
            backBuffer.Reset();
        }
        m_BackBuffers.clear();
    }

    void D3D12SwapChain::SyncDimensionsFromBackBuffer()
    {
        if (m_BackBuffers.empty() || m_BackBuffers[0] == nullptr)
        {
            return;
        }

        const D3D12_RESOURCE_DESC backBufferDesc = m_BackBuffers[0]->GetDesc();
        m_Width = std::max<std::uint32_t>(
            static_cast<std::uint32_t>(backBufferDesc.Width),
            1u);
        m_Height = std::max<std::uint32_t>(
            static_cast<std::uint32_t>(backBufferDesc.Height),
            1u);
    }
}
