#include "D3D12SwapChain.h"

#include "D3D12CommandQueue.h"
#include "D3D12Texture.h"

#include <Windows.h>
#include <dxgi1_5.h>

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
        , m_Window(static_cast<HWND>(desc.m_NativeWindowHandle))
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

        const auto createSwapChain = [&](UINT flags)
        {
            swapChainDesc.Flags = flags;
            ComPtr<IDXGISwapChain1> candidate;
            const auto created = factory->CreateSwapChainForHwnd(
                m_CommandQueue->GetNativeQueue(), m_Window, &swapChainDesc, nullptr, nullptr, &candidate);
            return FAILED(created) ? created : candidate.As(&m_SwapChain);
        };
        if (desc.m_bEnableVSync && desc.m_MaxWindowFrameLatency != 0 &&
            desc.m_MaxWindowFrameLatency <= m_BackBufferCount &&
            SUCCEEDED(createSwapChain(DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)))
        {
            if (SUCCEEDED(m_SwapChain->SetMaximumFrameLatency(desc.m_MaxWindowFrameLatency)))
                m_FrameLatencyHandle.reset(m_SwapChain->GetFrameLatencyWaitableObject());
            if (m_FrameLatencyHandle)
            {
                m_SwapChainFlags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
                m_WindowFrameLatency = desc.m_MaxWindowFrameLatency;
            }
            else
                m_SwapChain.Reset();
        }
        ComPtr<IDXGIFactory5> features;
        BOOL supported = FALSE;
        m_bTearingSupported = SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&features))) &&
            SUCCEEDED(features->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &supported,
                static_cast<UINT>(sizeof(supported)))) && supported == TRUE;
        if (!desc.m_bEnableVSync && desc.m_bAllowWindowedTearing && m_bTearingSupported &&
            SUCCEEDED(createSwapChain(DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)))
            m_SwapChainFlags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
        if (!m_SwapChain)
            ThrowIfFailed(createSwapChain(0), "CreateSwapChainForHwnd and query IDXGISwapChain3");

        ThrowIfFailed(factory->MakeWindowAssociation(m_Window, DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation");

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
            m_SwapChain->ResizeBuffers(m_BackBufferCount, width, height, m_Format, m_SwapChainFlags),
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
        const UINT flags = !bEnableVSync && (m_SwapChainFlags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0 ?
            DXGI_PRESENT_ALLOW_TEARING : 0u;
        const HRESULT result = m_SwapChain->Present(bEnableVSync ? 1u : 0u, flags);
        m_bLastPresentAccepted = result == S_OK;
        ThrowIfFailed(result, "Present swap chain");
    }

    bool D3D12SwapChain::WasLastPresentAccepted() const noexcept
    {
        return m_bLastPresentAccepted;
    }

    RHI::PresentTearingStatus D3D12SwapChain::GetPresentTearingStatus() const noexcept
    {
        return {m_bTearingSupported, (m_SwapChainFlags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) != 0};
    }

    void D3D12SwapChain::CloseFrameLatencyHandle::operator()(void* handle) const noexcept
    {
        CloseHandle(handle);
    }

    std::uint32_t D3D12SwapChain::GetActiveWindowFrameLatency() const noexcept
    {
        return m_FrameLatencyHandle ? m_WindowFrameLatency : 0;
    }

    RHI::FrameOpportunity D3D12SwapChain::WaitForFrameOpportunity(std::uint32_t timeoutMilliseconds) noexcept
    {
        using RHI::FrameOpportunity;
        if (!m_FrameLatencyHandle)
            return FrameOpportunity::Unavailable;
        if (!IsWindow(m_Window) || !IsWindowVisible(m_Window) || IsIconic(m_Window))
            return FrameOpportunity::SurfaceUnavailable;

        const HANDLE handle = m_FrameLatencyHandle.get();
        switch (MsgWaitForMultipleObjectsEx(1, &handle, timeoutMilliseconds, QS_ALLINPUT, MWMO_INPUTAVAILABLE))
        {
        case WAIT_OBJECT_0: return FrameOpportunity::Ready;
        case WAIT_OBJECT_0 + 1: return FrameOpportunity::WindowMessages;
        case WAIT_TIMEOUT: return FrameOpportunity::TimedOut;
        default:
            m_FrameLatencyHandle.reset();
            return FrameOpportunity::Failed;
        }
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
