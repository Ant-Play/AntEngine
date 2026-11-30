#include "D3D12CommandQueue.h"

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"
#include "D3D12Texture.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        constexpr std::uint32_t Position3fStrideInBytes = sizeof(float) * 3u;
        constexpr const char* DebugUITraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
        constexpr const char* DebugUITraceFileName = "AntEditorDebugUITrace.log";

        bool IsDebugUITraceEnabled()
        {
            static const bool bEnabled = []
            {
                char value[32] = {};
                const DWORD length = GetEnvironmentVariableA(
                    DebugUITraceEnvironmentVariable,
                    value,
                    static_cast<DWORD>(sizeof(value)));
                return length > 0 && !(value[0] == '0' && value[1] == '\0');
            }();
            return bEnabled;
        }

        void AppendDebugUITraceLine(const std::string& line)
        {
            if (!IsDebugUITraceEnabled())
            {
                return;
            }

            static bool bWroteHeader = false;
            std::ofstream trace(DebugUITraceFileName, std::ios::app);
            if (trace && !bWroteHeader)
            {
                trace << "=== AntEditor DebugUI trace enabled by "
                      << DebugUITraceEnvironmentVariable << " ===\n";
                bWroteHeader = true;
            }
            if (trace)
            {
                trace << line << '\n';
            }

            std::string debugLine = line;
            debugLine.push_back('\n');
            OutputDebugStringA(debugLine.c_str());
        }

        D3D12_RESOURCE_BARRIER MakeTransitionBarrier(
            ID3D12Resource* resource,
            D3D12_RESOURCE_STATES before,
            D3D12_RESOURCE_STATES after)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = resource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = after;
            return barrier;
        }

        D3D12_RESOURCE_STATES ToD3D12ResourceState(Ant::RHI::ResourceAccess access)
        {
            switch (access)
            {
            case Ant::RHI::ResourceAccess::Present:
                return D3D12_RESOURCE_STATE_PRESENT;
            case Ant::RHI::ResourceAccess::RenderTarget:
                return D3D12_RESOURCE_STATE_RENDER_TARGET;
            case Ant::RHI::ResourceAccess::DepthWrite:
                return D3D12_RESOURCE_STATE_DEPTH_WRITE;
            case Ant::RHI::ResourceAccess::ShaderResource:
                return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            case Ant::RHI::ResourceAccess::VertexOrIndexBuffer:
                return D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                    D3D12_RESOURCE_STATE_INDEX_BUFFER;
            case Ant::RHI::ResourceAccess::CopySource:
                return D3D12_RESOURCE_STATE_COPY_SOURCE;
            case Ant::RHI::ResourceAccess::CopyDest:
                return D3D12_RESOURCE_STATE_COPY_DEST;
            default:
                return D3D12_RESOURCE_STATE_COMMON;
            }
        }

        D3D12SwapChain& CastSwapChain(Ant::RHI::IRHISwapChain& swapChain)
        {
            D3D12SwapChain* d3d12SwapChain = dynamic_cast<D3D12SwapChain*>(&swapChain);
            if (d3d12SwapChain == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 swap chain");
            }
            return *d3d12SwapChain;
        }

        D3D12Texture& CastTexture(Ant::RHI::IRHITexture& texture)
        {
            D3D12Texture* d3d12Texture = dynamic_cast<D3D12Texture*>(&texture);
            if (d3d12Texture == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture");
            }
            return *d3d12Texture;
        }

        const D3D12Texture& CastTexture(const Ant::RHI::IRHITexture& texture)
        {
            const D3D12Texture* d3d12Texture = dynamic_cast<const D3D12Texture*>(&texture);
            if (d3d12Texture == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture");
            }
            return *d3d12Texture;
        }

        const D3D12ShaderResourceView& CastShaderResourceView(
            const Ant::RHI::IRHIShaderResourceView& view)
        {
            const D3D12ShaderResourceView* d3d12View = dynamic_cast<const D3D12ShaderResourceView*>(&view);
            if (d3d12View == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture view");
            }
            return *d3d12View;
        }

        D3D12Sampler& CastSampler(Ant::RHI::IRHISampler& sampler)
        {
            D3D12Sampler* d3d12Sampler = dynamic_cast<D3D12Sampler*>(&sampler);
            if (d3d12Sampler == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 sampler");
            }
            return *d3d12Sampler;
        }

        bool IsSupportedBasePassStaticSampler(const Ant::RHI::SamplerDesc& desc) noexcept
        {
            return desc.m_Filter == Ant::RHI::SamplerFilter::Linear &&
                desc.m_AddressU == Ant::RHI::SamplerAddressMode::Wrap &&
                desc.m_AddressV == Ant::RHI::SamplerAddressMode::Wrap;
        }

        Ant::RHI::ViewportDesc ResolveSwapChainRenderViewport(
            const D3D12SwapChain& swapChain,
            const Ant::RHI::ViewportDesc& requestedViewport)
        {
            const float targetWidth = static_cast<float>(swapChain.GetWidth());
            const float targetHeight = static_cast<float>(swapChain.GetHeight());
            if (requestedViewport.m_Width <= 0.0f || requestedViewport.m_Height <= 0.0f)
            {
                return Ant::RHI::ViewportDesc(targetWidth, targetHeight);
            }

            Ant::RHI::ViewportDesc viewport = requestedViewport;
            viewport.m_X = std::clamp(viewport.m_X, 0.0f, std::max(0.0f, targetWidth - 1.0f));
            viewport.m_Y = std::clamp(viewport.m_Y, 0.0f, std::max(0.0f, targetHeight - 1.0f));
            viewport.m_Width = std::clamp(viewport.m_Width, 1.0f, targetWidth - viewport.m_X);
            viewport.m_Height = std::clamp(viewport.m_Height, 1.0f, targetHeight - viewport.m_Y);
            viewport.m_MinDepth = std::clamp(viewport.m_MinDepth, 0.0f, 1.0f);
            viewport.m_MaxDepth = std::clamp(viewport.m_MaxDepth, viewport.m_MinDepth, 1.0f);
            return viewport;
        }

        Ant::RHI::ViewportDesc ResolveTextureRenderViewport(
            const D3D12Texture& texture,
            const Ant::RHI::ViewportDesc& requestedViewport)
        {
            const float targetWidth = static_cast<float>(texture.GetWidth());
            const float targetHeight = static_cast<float>(texture.GetHeight());
            if (requestedViewport.m_Width <= 0.0f || requestedViewport.m_Height <= 0.0f)
            {
                return Ant::RHI::ViewportDesc(targetWidth, targetHeight);
            }

            Ant::RHI::ViewportDesc viewport = requestedViewport;
            viewport.m_X = std::clamp(viewport.m_X, 0.0f, std::max(0.0f, targetWidth - 1.0f));
            viewport.m_Y = std::clamp(viewport.m_Y, 0.0f, std::max(0.0f, targetHeight - 1.0f));
            viewport.m_Width = std::clamp(viewport.m_Width, 1.0f, targetWidth - viewport.m_X);
            viewport.m_Height = std::clamp(viewport.m_Height, 1.0f, targetHeight - viewport.m_Y);
            viewport.m_MinDepth = std::clamp(viewport.m_MinDepth, 0.0f, 1.0f);
            viewport.m_MaxDepth = std::clamp(viewport.m_MaxDepth, viewport.m_MinDepth, 1.0f);
            return viewport;
        }

        bool HasRequestedViewport(const Ant::RHI::ViewportDesc& viewport) noexcept
        {
            return viewport.m_Width > 0.0f && viewport.m_Height > 0.0f;
        }

        D3D12_RECT MakeD3D12RectFromViewport(const Ant::RHI::ViewportDesc& viewport) noexcept
        {
            D3D12_RECT rect{};
            rect.left = static_cast<LONG>(std::floor(viewport.m_X));
            rect.top = static_cast<LONG>(std::floor(viewport.m_Y));
            rect.right = static_cast<LONG>(std::ceil(viewport.m_X + viewport.m_Width));
            rect.bottom = static_cast<LONG>(std::ceil(viewport.m_Y + viewport.m_Height));
            return rect;
        }

        void TraceSwapChainRenderPass(
            const D3D12SwapChain& swapChain,
            const Ant::RHI::SwapChainRenderPassDesc& desc,
            const Ant::RHI::ViewportDesc& resolvedViewport,
            bool bUseViewportClear,
            const D3D12_RECT& clearRect)
        {
            if (!IsDebugUITraceEnabled())
            {
                return;
            }

            static std::uint64_t passIndex = 0;
            ++passIndex;

            std::ostringstream stream;
            stream << "[DebugUI][RHI]"
                   << " Pass=" << passIndex
                   << " BackBuffer=" << swapChain.GetCurrentBackBufferIndex()
                   << " Target=(" << swapChain.GetWidth() << 'x' << swapChain.GetHeight() << ')'
                   << " RequestedViewport=("
                   << desc.m_Viewport.m_X << ','
                   << desc.m_Viewport.m_Y << ','
                   << desc.m_Viewport.m_Width << ','
                   << desc.m_Viewport.m_Height << ')'
                   << " ResolvedViewport=("
                   << resolvedViewport.m_X << ','
                   << resolvedViewport.m_Y << ','
                   << resolvedViewport.m_Width << ','
                   << resolvedViewport.m_Height << ')'
                   << " ColorClearMode=FullClear"
                   << " DepthClearMode="
                   << (desc.m_DepthAttachment.m_bEnabled
                        ? (bUseViewportClear ? "ViewportClear" : "FullClear")
                        : "Disabled")
                   << " ClearRect=("
                   << clearRect.left << ','
                   << clearRect.top << ','
                   << clearRect.right << ','
                   << clearRect.bottom << ')'
                   << " DepthEnabled=" << desc.m_DepthAttachment.m_bEnabled;

            static std::string previousLine;
            std::string line = stream.str();
            if (line != previousLine)
            {
                AppendDebugUITraceLine(line);
                previousLine = std::move(line);
            }
        }
    }

    void D3D12CommandListSubmissionState::ValidateCanBegin() const
    {
        if (m_Phase != Phase::Idle)
        {
            throw std::runtime_error("D3D12 command list Begin requires an idle submitted state");
        }
    }

    void D3D12CommandListSubmissionState::MarkRecording()
    {
        ValidateCanBegin();
        m_Phase = Phase::Recording;
    }

    void D3D12CommandListSubmissionState::ValidateRecording() const
    {
        if (m_Phase != Phase::Recording)
        {
            throw std::runtime_error("D3D12 command list End requires an active recording");
        }
    }

    void D3D12CommandListSubmissionState::MarkReadyForSubmit()
    {
        ValidateRecording();
        m_Phase = Phase::ReadyForSubmit;
    }

    void D3D12CommandListSubmissionState::ValidateReadyForSubmit() const
    {
        if (m_Phase != Phase::ReadyForSubmit)
        {
            throw std::runtime_error("D3D12 command list Execute requires a closed unsubmitted recording");
        }
    }

    void D3D12CommandListSubmissionState::MarkSubmitted()
    {
        ValidateReadyForSubmit();
        m_Phase = Phase::Idle;
    }

    D3D12CommandList::D3D12CommandList(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> commandQueue,
        ID3D12DescriptorHeap* shaderResourceDescriptorHeap)
        : m_Device(device)
        , m_CommandQueue(std::move(commandQueue))
        , m_ShaderResourceDescriptorHeap(shaderResourceDescriptorHeap)
        , m_FrameResources(device, FrameResourceCount)
    {
        ThrowIfFailed(
            device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                m_FrameResources.GetInitialFrameContext().GetCommandAllocator(),
                nullptr,
                IID_PPV_ARGS(&m_CommandList)),
            "Create direct command list");

        ThrowIfFailed(m_CommandList->Close(), "Close initial command list");
    }

    D3D12CommandList::~D3D12CommandList() noexcept
    {
        RunSubmitCallbacks(0);
        m_ReferencedShaderResourceDescriptors.clear();
        m_ReferencedResources.clear();
        if (m_CommandQueue != nullptr)
        {
            RunCleanupNoThrow(
                [this]()
                {
                    m_CommandQueue->WaitForFenceValue(
                        m_FrameResources.GetLastSubmittedFenceValue());
                });
        }
    }

    void D3D12CommandList::Begin()
    {
        if (m_CommandQueue == nullptr)
        {
            throw std::runtime_error("D3D12 command list requires a command queue for frame resource retirement");
        }

        m_SubmissionState.ValidateCanBegin();

        if (m_CurrentFrameContext != nullptr)
        {
            throw std::runtime_error("D3D12 command list Begin called before previous submission");
        }

        std::uint64_t completedFenceValue = m_CommandQueue->GetCompletedFenceValue();
        const std::uint64_t fenceToWait =
            m_FrameResources.GetFenceToWaitBeforeAcquire(completedFenceValue);
        if (fenceToWait != 0)
        {
            m_CommandQueue->WaitForFenceValue(fenceToWait);
            completedFenceValue = m_CommandQueue->GetCompletedFenceValue();
        }
        m_CommandQueue->RetireCompletedResources();

        m_CurrentFrameContext = &m_FrameResources.Acquire(completedFenceValue);
        ThrowIfFailed(
            m_CommandList->Reset(m_CurrentFrameContext->GetCommandAllocator(), nullptr),
            "Reset command list");
        m_bOpen = true;
        m_bRenderPassActive = false;
        m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentRenderTargetWidth = 0;
        m_CurrentRenderTargetHeight = 0;
        m_CurrentTextureRenderTarget = nullptr;
        m_CurrentRenderViewport = {};
        m_bCurrentDepthEnabled = false;
        m_MeshTransformState.Reset();
        m_CurrentMaterialBinding = {};
        m_ReferencedResources.clear();
        m_SubmissionState.MarkRecording();
    }

    void D3D12CommandList::BeginSwapChainRenderPass(
        Ant::RHI::IRHISwapChain& swapChain,
        const Ant::RHI::ClearColor& clearColor)
    {
        Ant::RHI::SwapChainRenderPassDesc desc;
        desc.m_ColorClear = clearColor;
        BeginSwapChainRenderPass(swapChain, desc);
    }

    void D3D12CommandList::Transition(const Ant::RHI::ResourceTransitionDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("Transition called before command list Begin");
        }
        if (desc.m_Resource == nullptr)
        {
            throw std::runtime_error("D3D12 transition requires a resource");
        }
        if (desc.m_After == Ant::RHI::ResourceAccess::Unknown)
        {
            throw std::runtime_error("D3D12 transition requires a known target access");
        }

        auto* texture = dynamic_cast<D3D12Texture*>(desc.m_Resource);
        auto* buffer = dynamic_cast<D3D12Buffer*>(desc.m_Resource);
        if (texture == nullptr && buffer == nullptr)
        {
            throw std::runtime_error("D3D12 transition received a resource from another backend");
        }

        if (desc.m_Before == desc.m_After ||
            desc.m_Resource->GetCurrentAccess() == desc.m_After)
        {
            desc.m_Resource->SetCurrentAccess(desc.m_After);
            return;
        }

        if (texture != nullptr)
        {
            const D3D12_RESOURCE_STATES before = desc.m_Before == Ant::RHI::ResourceAccess::Unknown
                ? texture->GetCurrentState()
                : ToD3D12ResourceState(desc.m_Before);
            const D3D12_RESOURCE_STATES after = ToD3D12ResourceState(desc.m_After);
            if (before != after)
            {
                D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
                    texture->GetResource(),
                    before,
                    after);
                m_CommandList->ResourceBarrier(1, &barrier);
                texture->SetCurrentState(after);
            }
            texture->SetCurrentAccess(desc.m_After);
            return;
        }

        if (buffer != nullptr)
        {
            desc.m_Resource->SetCurrentAccess(desc.m_After);
            return;
        }

        throw std::runtime_error("D3D12 transition received a resource from another backend");
    }

    void D3D12CommandList::BeginSwapChainRenderPass(
        Ant::RHI::IRHISwapChain& swapChain,
        const Ant::RHI::SwapChainRenderPassDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("BeginSwapChainRenderPass called before command list Begin");
        }

        if (m_bRenderPassActive)
        {
            throw std::runtime_error("BeginSwapChainRenderPass called while another render pass is active");
        }

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        m_CurrentRenderTargetFormat = d3d12SwapChain.GetFormat();
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_bCurrentDepthEnabled = desc.m_DepthAttachment.m_bEnabled;
        m_CurrentRenderTargetWidth = d3d12SwapChain.GetWidth();
        m_CurrentRenderTargetHeight = d3d12SwapChain.GetHeight();
        m_CurrentRenderViewport = ResolveSwapChainRenderViewport(d3d12SwapChain, desc.m_Viewport);
        const bool bUseViewportClear = HasRequestedViewport(desc.m_Viewport);
        D3D12_RECT clearRect{};
        if (bUseViewportClear)
        {
            clearRect = MakeD3D12RectFromViewport(m_CurrentRenderViewport);
        }
        TraceSwapChainRenderPass(
            d3d12SwapChain,
            desc,
            m_CurrentRenderViewport,
            bUseViewportClear,
            clearRect);
        ID3D12Resource* backBuffer = d3d12SwapChain.GetCurrentBackBuffer();
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12SwapChain.GetCurrentRenderTargetView();
        D3D12DepthBuffer* depthBuffer = nullptr;
        if (desc.m_DepthAttachment.m_bEnabled)
        {
            depthBuffer = &d3d12SwapChain.GetOrCreateDepthBuffer(desc.m_DepthAttachment);
            m_ReferencedResources.emplace_back(depthBuffer->GetResource());
        }
        m_ReferencedResources.emplace_back(backBuffer);

        m_bRenderPassActive = true;
        m_CurrentSwapChain = &swapChain;
        D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
            backBuffer,
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_CommandList->ResourceBarrier(1, &barrier);

        if (depthBuffer != nullptr)
        {
            m_CurrentDepthStencilFormat = depthBuffer->GetFormat();
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depthBuffer->GetDepthStencilView();
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
            if (bUseViewportClear)
            {
                m_CommandList->ClearDepthStencilView(
                    dsv,
                    D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                    desc.m_DepthAttachment.m_Clear.m_Depth,
                    desc.m_DepthAttachment.m_Clear.m_Stencil,
                    1,
                    &clearRect);
            }
            else
            {
                m_CommandList->ClearDepthStencilView(
                    dsv,
                    D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                    desc.m_DepthAttachment.m_Clear.m_Depth,
                    desc.m_DepthAttachment.m_Clear.m_Stencil,
                    0,
                    nullptr);
            }
        }
        else
        {
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        }

        const std::array<float, 4> color = {
            desc.m_ColorClear.m_R,
            desc.m_ColorClear.m_G,
            desc.m_ColorClear.m_B,
            desc.m_ColorClear.m_A,
        };
        m_CommandList->ClearRenderTargetView(rtv, color.data(), 0, nullptr);
    }

    void D3D12CommandList::EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("EndSwapChainRenderPass called before command list Begin");
        }

        if (!m_bRenderPassActive || m_CurrentSwapChain != &swapChain)
        {
            throw std::runtime_error("EndSwapChainRenderPass called without a render pass on this swap chain");
        }

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
            d3d12SwapChain.GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT);
        m_CommandList->ResourceBarrier(1, &barrier);
        m_CurrentSwapChain = nullptr;
        m_bRenderPassActive = false;
    }

    void D3D12CommandList::BeginTextureRenderPass(
        const Ant::RHI::TextureRenderPassDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("BeginTextureRenderPass called before command list Begin");
        }

        if (m_bRenderPassActive)
        {
            throw std::runtime_error("BeginTextureRenderPass called while another render pass is active");
        }

        if (desc.m_ColorTarget == nullptr)
        {
            throw std::runtime_error("BeginTextureRenderPass requires a color target");
        }

        D3D12Texture& texture = CastTexture(*desc.m_ColorTarget);
        if (!Ant::RHI::HasTextureUsage(
                texture.GetDesc().m_Usage,
                Ant::RHI::TextureUsage::RenderTarget))
        {
            throw std::runtime_error("BeginTextureRenderPass received a texture without render target usage");
        }

        m_CurrentRenderTargetFormat = texture.GetFormat();
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_bCurrentDepthEnabled = desc.m_DepthAttachment.m_bEnabled;
        m_CurrentRenderTargetWidth = texture.GetWidth();
        m_CurrentRenderTargetHeight = texture.GetHeight();
        m_CurrentRenderViewport = ResolveTextureRenderViewport(texture, desc.m_Viewport);
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = texture.GetRenderTargetView();
        D3D12DepthBuffer* depthBuffer = nullptr;
        if (desc.m_DepthAttachment.m_bEnabled)
        {
            depthBuffer = &texture.GetOrCreateDepthBuffer(desc.m_DepthAttachment);
            m_ReferencedResources.emplace_back(depthBuffer->GetResource());
        }
        m_ReferencedResources.push_back(texture.GetResourceRef());

        Transition(Ant::RHI::ResourceTransitionDesc{
            .m_Resource = &texture,
            .m_Before = texture.GetCurrentAccess(),
            .m_After = Ant::RHI::ResourceAccess::RenderTarget,
        });

        m_bRenderPassActive = true;
        m_CurrentTextureRenderTarget = &texture;
        if (depthBuffer != nullptr)
        {
            m_CurrentDepthStencilFormat = depthBuffer->GetFormat();
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depthBuffer->GetDepthStencilView();
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
            m_CommandList->ClearDepthStencilView(
                dsv,
                D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                desc.m_DepthAttachment.m_Clear.m_Depth,
                desc.m_DepthAttachment.m_Clear.m_Stencil,
                0,
                nullptr);
        }
        else
        {
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        }

        const std::array<float, 4> color = {
            desc.m_ColorClear.m_R,
            desc.m_ColorClear.m_G,
            desc.m_ColorClear.m_B,
            desc.m_ColorClear.m_A,
        };
        m_CommandList->ClearRenderTargetView(rtv, color.data(), 0, nullptr);
    }

    void D3D12CommandList::EndTextureRenderPass()
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("EndTextureRenderPass called before command list Begin");
        }

        if (!m_bRenderPassActive || m_CurrentTextureRenderTarget == nullptr)
        {
            throw std::runtime_error("EndTextureRenderPass called without an active texture render pass");
        }

        if (m_CurrentTextureRenderTarget->HasShaderResourceView())
        {
            Transition(Ant::RHI::ResourceTransitionDesc{
                .m_Resource = m_CurrentTextureRenderTarget,
                .m_Before = Ant::RHI::ResourceAccess::RenderTarget,
                .m_After = Ant::RHI::ResourceAccess::ShaderResource,
            });
        }

        m_CurrentTextureRenderTarget = nullptr;
        m_bRenderPassActive = false;
    }

    void D3D12CommandList::SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("SetMeshTransformConstants called before command list Begin");
        }
        m_MeshTransformState.Set(constants);
    }

    void D3D12CommandList::SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("SetMeshUniformData called before command list Begin");
        }
        m_MeshTransformState.Set(uniformData);
    }

    void D3D12CommandList::SetMaterialBinding(const Ant::RHI::MaterialBinding& binding)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("SetMaterialBinding called before command list Begin");
        }
        if (!m_bRenderPassActive)
        {
            throw std::runtime_error("SetMaterialBinding called outside an active render pass");
        }

        if (Ant::RHI::HasMaterialBindingFlag(
                binding.m_Flags,
                Ant::RHI::MaterialBindingFlags::HasAlbedoTexture))
        {
            if (binding.m_BaseColor.m_View == nullptr || binding.m_BaseColor.m_Sampler == nullptr)
            {
                throw std::runtime_error("D3D12 material binding requires texture view and sampler");
            }

            const D3D12ShaderResourceView& view = CastShaderResourceView(*binding.m_BaseColor.m_View);
            const D3D12Texture& texture = CastTexture(view.GetTexture());
            D3D12Sampler& sampler = CastSampler(*binding.m_BaseColor.m_Sampler);
            if (!IsSupportedBasePassStaticSampler(sampler.GetDesc()))
            {
                throw std::runtime_error(
                    "D3D12 material sampler must match the base-pass static linear-wrap sampler");
            }
            if (!Ant::RHI::HasTextureUsage(
                    texture.GetDesc().m_Usage,
                    Ant::RHI::TextureUsage::ShaderResource) ||
                !texture.HasShaderResourceView())
            {
                throw std::runtime_error("D3D12 material texture requires shader-resource usage and SRV");
            }
        }

        m_CurrentMaterialBinding = binding;
    }

    void D3D12CommandList::DrawMesh(const Ant::RHI::DrawMeshDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("DrawMesh called before command list Begin");
        }

        if (!m_bRenderPassActive)
        {
            throw std::runtime_error("DrawMesh called outside an active render pass");
        }

        if (desc.m_IndexFormat != Ant::RHI::IndexFormat::Uint32)
        {
            throw std::runtime_error("D3D12 DrawMesh currently supports only uint32 index buffers");
        }

        if (desc.m_VertexBuffer == nullptr ||
            desc.m_IndexBuffer == nullptr ||
            desc.m_VertexStrideInBytes == 0 ||
            desc.m_VertexStrideInBytes < Position3fStrideInBytes ||
            desc.m_VertexCount == 0 ||
            desc.m_IndexCount == 0 ||
            (desc.m_IndexCount % 3) != 0)
        {
            throw std::runtime_error("D3D12 DrawMesh received an invalid mesh draw description");
        }

        if (desc.m_BaseVertex != 0)
        {
            throw std::runtime_error("D3D12 DrawMesh currently requires BaseVertex 0");
        }

        auto* vertexBuffer = dynamic_cast<D3D12Buffer*>(desc.m_VertexBuffer);
        auto* indexBuffer = dynamic_cast<D3D12Buffer*>(desc.m_IndexBuffer);
        if (vertexBuffer == nullptr || indexBuffer == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh received non-D3D12 buffers");
        }

        if (vertexBuffer->GetDesc().m_Usage != Ant::RHI::BufferUsage::Vertex ||
            indexBuffer->GetDesc().m_Usage != Ant::RHI::BufferUsage::Index)
        {
            throw std::runtime_error("D3D12 DrawMesh received buffers with incorrect usages");
        }

        if (desc.m_VertexCount >
            (std::numeric_limits<std::uint64_t>::max() / desc.m_VertexStrideInBytes))
        {
            throw std::runtime_error("D3D12 DrawMesh received vertex data that overflows size validation");
        }

        const std::uint64_t vertexBytes =
            static_cast<std::uint64_t>(desc.m_VertexStrideInBytes) * desc.m_VertexCount;
        const std::uint64_t startIndexBytes =
            static_cast<std::uint64_t>(desc.m_StartIndex) * sizeof(std::uint32_t);
        const std::uint64_t indexBytes =
            static_cast<std::uint64_t>(desc.m_IndexCount) * sizeof(std::uint32_t);
        const std::uint64_t indexEndBytes = startIndexBytes + indexBytes;
        if (vertexBytes > vertexBuffer->GetDesc().m_SizeInBytes ||
            startIndexBytes > indexEndBytes ||
            indexEndBytes > indexBuffer->GetDesc().m_SizeInBytes ||
            vertexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<UINT>::max() ||
            indexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<UINT>::max())
        {
            throw std::runtime_error("D3D12 DrawMesh received buffer sizes that cannot contain the draw");
        }

        TrackDrawResource(*vertexBuffer);
        TrackDrawResource(*indexBuffer);

        const Ant::RHI::MeshUniformData& uniformData = m_MeshTransformState.GetForDraw();
        if (m_CurrentFrameContext == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh called without an active frame context");
        }

        const D3D12MeshUniformGpuBindings uniformBindings =
            UploadMeshUniformData(
                m_Device,
                m_CurrentFrameContext->GetTransientUniformAllocator(),
                uniformData);
        const bool bTextured = Ant::RHI::HasMaterialBindingFlag(
            m_CurrentMaterialBinding.m_Flags,
            Ant::RHI::MaterialBindingFlags::HasAlbedoTexture);
        if (bTextured)
        {
            if (m_ShaderResourceDescriptorHeap == nullptr)
            {
                throw std::runtime_error("D3D12 textured mesh draw requires a shader resource descriptor heap");
            }
            const auto* sampledView =
                dynamic_cast<const D3D12ShaderResourceView*>(m_CurrentMaterialBinding.m_BaseColor.m_View);
            if (sampledView == nullptr)
            {
                throw std::runtime_error("D3D12 textured mesh draw received a non-D3D12 albedo view");
            }
            TrackSampledTexture(*sampledView);
            ID3D12DescriptorHeap* descriptorHeaps[] = {m_ShaderResourceDescriptorHeap};
            m_CommandList->SetDescriptorHeaps(1, descriptorHeaps);
        }
        const D3D12MeshPipelineKey pipelineKey{
            .m_RenderTargetFormat = m_CurrentRenderTargetFormat,
            .m_DepthStencilFormat = m_CurrentDepthStencilFormat,
            .m_bDepthEnabled = m_bCurrentDepthEnabled,
            .m_bDepthWriteEnabled = m_bCurrentDepthEnabled,
            .m_bTextured = bTextured,
            .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
        };
        auto pipelineIt = m_MeshPipelineCache.find(pipelineKey);
        if (pipelineIt == m_MeshPipelineCache.end())
        {
            pipelineIt = m_MeshPipelineCache.emplace(
                pipelineKey,
                std::make_unique<D3D12MeshPipeline>(m_Device, pipelineKey)).first;
        }

        pipelineIt->second->DrawMesh(
            m_CommandList.Get(),
            m_CurrentRenderViewport,
            desc,
            uniformBindings,
            m_CurrentMaterialBinding,
            *vertexBuffer,
            *indexBuffer);
    }

    void D3D12CommandList::End()
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("Command list End called before Begin");
        }

        m_SubmissionState.ValidateRecording();

        if (m_bRenderPassActive)
        {
            throw std::runtime_error("Command list End called with an active render pass");
        }

        ThrowIfFailed(m_CommandList->Close(), "Close command list");
        m_bOpen = false;
        m_SubmissionState.MarkReadyForSubmit();
    }

    ID3D12GraphicsCommandList* D3D12CommandList::GetNativeCommandList() const noexcept
    {
        return m_CommandList.Get();
    }

    void D3D12CommandList::AddSubmitCallback(std::function<void(std::uint64_t)> callback)
    {
        if (!callback)
        {
            return;
        }

        m_SubmitCallbacks.push_back(std::move(callback));
    }

    void D3D12CommandList::ValidateReadyForSubmit() const
    {
        m_SubmissionState.ValidateReadyForSubmit();
        if (m_CurrentFrameContext == nullptr)
        {
            throw std::runtime_error("D3D12 command list submitted without an active frame context");
        }
    }

    void D3D12CommandList::MarkSubmitted(std::uint64_t fenceValue)
    {
        ValidateReadyForSubmit();

        m_FrameResources.MarkSubmitted(*m_CurrentFrameContext, fenceValue);
        m_CurrentFrameContext = nullptr;
        DeferReferencedResources(fenceValue);
        MarkReferencedShaderResourceDescriptors(fenceValue);
        RunSubmitCallbacks(fenceValue);
        m_SubmissionState.MarkSubmitted();
    }

    void D3D12CommandList::TrackDrawResource(const D3D12Buffer& buffer)
    {
        ComPtr<ID3D12Resource> resource = buffer.GetNativeResourceRef();
        if (resource == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh attempted to reference a null buffer resource");
        }
        m_ReferencedResources.push_back(std::move(resource));
    }

    void D3D12CommandList::TrackSampledTexture(const D3D12ShaderResourceView& view)
    {
        const D3D12Texture& texture = CastTexture(view.GetTexture());
        ComPtr<ID3D12Resource> resource = texture.GetResourceRef();
        if (resource == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh attempted to reference a null texture resource");
        }
        m_ReferencedResources.push_back(std::move(resource));
        m_ReferencedShaderResourceDescriptors.push_back(view.GetDescriptorLease());
    }

    void D3D12CommandList::DeferReferencedResources(std::uint64_t fenceValue)
    {
        if (m_CommandQueue == nullptr)
        {
            m_ReferencedResources.clear();
            return;
        }

        for (ComPtr<ID3D12Resource>& resource : m_ReferencedResources)
        {
            if (resource == nullptr)
            {
                continue;
            }

            ComPtr<IUnknown> object;
            ThrowIfFailed(resource.As(&object), "Keep D3D12 draw resource alive until submit fence");
            m_CommandQueue->DeferredDelete(std::move(object), fenceValue);
        }
        m_ReferencedResources.clear();
    }

    void D3D12CommandList::MarkReferencedShaderResourceDescriptors(
        std::uint64_t fenceValue) noexcept
    {
        for (const std::shared_ptr<D3D12ShaderVisibleDescriptorLease>& descriptor :
             m_ReferencedShaderResourceDescriptors)
        {
            if (descriptor != nullptr)
            {
                descriptor->MarkUsedByFence(fenceValue);
            }
        }
        m_ReferencedShaderResourceDescriptors.clear();
    }

    void D3D12CommandList::RunSubmitCallbacks(std::uint64_t fenceValue) noexcept
    {
        std::vector<std::function<void(std::uint64_t)>> callbacks;
        callbacks.swap(m_SubmitCallbacks);

        for (const std::function<void(std::uint64_t)>& callback : callbacks)
        {
            try
            {
                if (callback)
                {
                    callback(fenceValue);
                }
            }
            catch (...)
            {
            }
        }
    }

    D3D12CommandQueue::D3D12CommandQueue(ID3D12Device* device)
        : m_Fence(device)
    {
        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        queueDesc.NodeMask = 0;

        ThrowIfFailed(
            device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_CommandQueue)),
            "Create direct command queue");
    }

    D3D12CommandQueue::~D3D12CommandQueue() noexcept
    {
        RunCleanupNoThrow([this]() { WaitForIdle(); });
    }

    std::uint64_t D3D12CommandQueue::Execute(Ant::RHI::IRHICommandList& commandList)
    {
        D3D12CommandList* d3d12CommandList = dynamic_cast<D3D12CommandList*>(&commandList);
        if (d3d12CommandList == nullptr)
        {
            throw std::runtime_error("D3D12 queue received a non-D3D12 command list");
        }

        d3d12CommandList->ValidateReadyForSubmit();
        ID3D12CommandList* nativeCommandLists[] = {d3d12CommandList->GetNativeCommandList()};
        m_CommandQueue->ExecuteCommandLists(1, nativeCommandLists);
        const std::uint64_t fenceValue = m_Fence.Signal(m_CommandQueue.Get());
        d3d12CommandList->MarkSubmitted(fenceValue);
        RetireCompletedResources();
        return fenceValue;
    }

    std::uint64_t D3D12CommandQueue::GetCompletedFenceValue() const
    {
        return m_Fence.GetCompletedValue();
    }

    void D3D12CommandQueue::WaitForIdle()
    {
        const std::uint64_t value = m_Fence.Signal(m_CommandQueue.Get());
        m_Fence.WaitForValue(value);
        RetireCompletedResources();
    }

    void D3D12CommandQueue::WaitForFenceValue(std::uint64_t fenceValue)
    {
        if (fenceValue > 0)
        {
            m_Fence.WaitForValue(fenceValue);
        }
        RetireCompletedResources();
    }

    std::uint64_t D3D12CommandQueue::GetLastSubmittedFenceValue() const noexcept
    {
        return m_Fence.GetLastSignaledValue();
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object)
    {
        DeferredDelete(std::move(object), m_Fence.GetLastSignaledValue());
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object, std::uint64_t fenceValue)
    {
        m_DeferredDeletionQueue.Enqueue(std::move(object), fenceValue);
        RetireCompletedResources();
    }

    void D3D12CommandQueue::RetireCompletedResources()
    {
        m_DeferredDeletionQueue.Retire(m_Fence.GetCompletedValue());
    }

    std::size_t D3D12CommandQueue::GetPendingDeletionCount() const noexcept
    {
        return m_DeferredDeletionQueue.GetPendingObjectCount();
    }

    ID3D12CommandQueue* D3D12CommandQueue::GetNativeQueue() const noexcept
    {
        return m_CommandQueue.Get();
    }
}
