#include "D3D12CommandQueue.h"
#include <chrono>

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"
#include "D3D12Texture.h"
#include "ShaderArtifact.h"

#if defined(ANT_WITH_WINPIX_EVENT_RUNTIME)
#include <pix3.h>
#endif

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
        constexpr std::uint64_t UnfencedSubmission = std::numeric_limits<std::uint64_t>::max();
        constexpr const char* DebugUITraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
        constexpr const char* DebugUITraceFileName = "AntEditorDebugUITrace.log";

#if defined(ANT_WITH_WINPIX_EVENT_RUNTIME)
        bool IsPixEventRuntimeAvailable() noexcept
        {
            // Pin the delay-loaded library for this process if it was deployed.
            static const HMODULE runtime = LoadLibraryExW(
                L"WinPixEventRuntime.dll", nullptr,
                LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
            return runtime != nullptr;
        }
#endif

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
            case Ant::RHI::ResourceAccess::UnorderedAccess:
                return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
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

        D3D12_CLEAR_FLAGS DepthClearFlags(DXGI_FORMAT format)
        {
            return format == DXGI_FORMAT_D24_UNORM_S8_UINT
                ? D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL
                : D3D12_CLEAR_FLAG_DEPTH;
        }

        D3D12_TEXTURE_ADDRESS_MODE SamplerAddress(Ant::RHI::SamplerAddressMode mode)
        {
            return mode == Ant::RHI::SamplerAddressMode::Clamp
                ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        }

        void WriteNullTexture(ID3D12Device& device, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE destination)
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
            desc.Format = format;
            desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            desc.Texture2D.MipLevels = 1;
            device.CreateShaderResourceView(nullptr, &desc, destination);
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

    void D3D12CommandListSubmissionState::Abandon() noexcept
    {
        m_Phase = Phase::Idle;
    }

    D3D12CommandList::D3D12CommandList(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> commandQueue)
        : m_Device(device)
        , m_CommandQueue(std::move(commandQueue))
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
        Abandon();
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
        m_RecordingWaitMilliseconds = 0;
        if (fenceToWait != 0)
        {
            const auto start = std::chrono::steady_clock::now();
            m_CommandQueue->WaitForFenceValue(fenceToWait);
            m_RecordingWaitMilliseconds = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            completedFenceValue = m_CommandQueue->GetCompletedFenceValue();
        }
        CollectTimings(completedFenceValue);
        m_CommandQueue->RetireCompletedResources();

        auto frame = m_FrameResources.Acquire(completedFenceValue);
        ThrowIfFailed(m_CommandList->Reset(frame->GetCommandAllocator(), nullptr), "Reset command list");
        m_CurrentFrameContext = std::move(frame);
        m_bOpen = true;
        m_bRenderPassActive = false;
        m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentRenderTargetWidth = 0;
        m_CurrentRenderTargetHeight = 0;
        m_CurrentTextureRenderTarget = nullptr;
        m_CurrentDepthTarget = nullptr;
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_CurrentSwapChain = nullptr;
        m_SwapChainStates.clear();
        m_BufferStates.clear();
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

    void D3D12CommandList::ClaimAccess(const std::shared_ptr<D3D12ResourceAccessState>& state)
    {
        if (state->m_RecordingOwner == this)
        {
            return;
        }
        if (state->m_RecordingOwner != nullptr)
        {
            throw std::runtime_error("D3D12 resource is already in another unsubmitted recording");
        }
        m_AccessChanges.push_back({state, state->m_Access, state->m_Native});
        state->m_RecordingOwner = this;
    }

    void D3D12CommandList::ReleaseAccess(bool restore) noexcept
    {
        for (auto& change : m_AccessChanges)
        {
            if (restore)
            {
                change.m_State->m_Access = change.m_InitialAccess;
                change.m_State->m_Native = change.m_InitialNative;
            }
            change.m_State->m_RecordingOwner = nullptr;
        }
        m_AccessChanges.clear();
    }

    void D3D12CommandList::Transition(const Ant::RHI::ResourceTransitionDesc& desc)
    {
        using namespace Ant::RHI;
        if (!m_bOpen || m_bRenderPassActive)
        {
            throw std::runtime_error("D3D12 transition requires recording outside a render pass");
        }
        if (desc.m_Resource == nullptr || desc.m_After == ResourceAccess::Unknown ||
            (desc.m_Before != ResourceAccess::Unknown && desc.m_Before != desc.m_Resource->GetCurrentAccess()))
        {
            throw std::runtime_error("D3D12 transition requires a resource and matching source and target access");
        }
        if (auto* texture = dynamic_cast<D3D12Texture*>(desc.m_Resource); texture != nullptr)
        {
            const auto usage = texture->GetDesc().m_Usage;
            if (texture->GetOwnerQueue() != m_CommandQueue.get() ||
                (desc.m_After == ResourceAccess::RenderTarget && !HasTextureUsage(usage, TextureUsage::RenderTarget)) ||
                (desc.m_After == ResourceAccess::DepthWrite && !HasTextureUsage(usage, TextureUsage::DepthStencil)) ||
                (desc.m_After == ResourceAccess::ShaderResource && !HasTextureUsage(usage, TextureUsage::ShaderResource)) ||
                desc.m_After == ResourceAccess::VertexOrIndexBuffer ||
                desc.m_After == ResourceAccess::UnorderedAccess || desc.m_After == ResourceAccess::Present)
            {
                throw std::runtime_error("D3D12 texture transition is incompatible with resource usage or queue");
            }
            ClaimAccess(texture->GetAccessState());
            m_ReferencedResources.push_back(texture->GetResourceRef());
            const auto before = texture->GetCurrentState();
            const auto after = ToD3D12ResourceState(desc.m_After);
            if (before != after)
            {
                const auto barrier = MakeTransitionBarrier(texture->GetResource(), before, after);
                m_CommandList->ResourceBarrier(1, &barrier);
                texture->SetCurrentState(after);
            }
            texture->SetCurrentAccess(desc.m_After);
            return;
        }
        if (auto* buffer = dynamic_cast<D3D12Buffer*>(desc.m_Resource); buffer != nullptr)
        {
            TransitionBuffer(*buffer, desc.m_After);
            return;
        }
        throw std::runtime_error("D3D12 transition received a resource from another backend");
    }

    void D3D12CommandList::TransitionBuffer(D3D12Buffer& buffer, Ant::RHI::ResourceAccess after)
    {
        using namespace Ant::RHI;
        const auto usage = buffer.GetDesc().m_Usage;
        if (buffer.GetOwnerQueue() != m_CommandQueue.get() ||
            (after == ResourceAccess::VertexOrIndexBuffer && GetDefaultBufferAccess(usage) != after) ||
            (after == ResourceAccess::ShaderResource && usage != BufferUsage::Uniform) ||
            (after == ResourceAccess::CopyDest && usage == BufferUsage::Uniform) ||
            (after == ResourceAccess::UnorderedAccess && usage != BufferUsage::Storage) ||
            (after != ResourceAccess::VertexOrIndexBuffer && after != ResourceAccess::ShaderResource &&
             after != ResourceAccess::CopySource && after != ResourceAccess::CopyDest &&
             after != ResourceAccess::UnorderedAccess))
        {
            throw std::runtime_error("D3D12 buffer transition is incompatible with resource usage or queue");
        }
        ClaimAccess(buffer.GetAccessState());
        m_ReferencedResources.push_back(buffer.GetNativeResourceRef());
        if (usage != BufferUsage::Uniform)
        {
            // Default buffers decay to COMMON between ExecuteCommandLists calls.
            auto& state = m_BufferStates.try_emplace(buffer.GetNativeResource(), D3D12_RESOURCE_STATE_COMMON).first->second;
            const auto target = ToD3D12ResourceState(after);
            if (state != target)
            {
                const auto barrier = MakeTransitionBarrier(buffer.GetNativeResource(), state, target);
                m_CommandList->ResourceBarrier(1, &barrier);
                state = target;
            }
        }
        buffer.SetCurrentAccess(after);
    }

    void D3D12CommandList::TransitionSwapChain(
        Ant::RHI::IRHISwapChain& swapChain, Ant::RHI::ResourceAccess before, Ant::RHI::ResourceAccess after)
    {
        using Ant::RHI::ResourceAccess;
        if (!m_bOpen || m_bRenderPassActive ||
            (after != ResourceAccess::Present && after != ResourceAccess::RenderTarget))
        {
            throw std::runtime_error("D3D12 swap-chain transition requires valid access outside a render pass");
        }
        auto& current = m_SwapChainStates.try_emplace(&swapChain, ResourceAccess::Present).first->second;
        if (before != current)
        {
            throw std::runtime_error("D3D12 swap-chain transition source does not match current access");
        }
        auto* backBuffer = CastSwapChain(swapChain).GetCurrentBackBuffer();
        m_ReferencedResources.emplace_back(backBuffer);
        if (before != after)
        {
            const auto barrier = MakeTransitionBarrier(backBuffer, ToD3D12ResourceState(before), ToD3D12ResourceState(after));
            m_CommandList->ResourceBarrier(1, &barrier);
            current = after;
        }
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

        if (desc.m_bGraphManaged)
        {
            const auto state = m_SwapChainStates.find(&swapChain);
            if (state == m_SwapChainStates.end() || state->second != Ant::RHI::ResourceAccess::RenderTarget)
            {
                throw std::runtime_error("D3D12 graph swap-chain pass requires render-target access");
            }
        }
        else
        {
            TransitionSwapChain(swapChain, Ant::RHI::ResourceAccess::Present, Ant::RHI::ResourceAccess::RenderTarget);
        }
        ResetGraphicsBindings();
        m_bGraphManaged = desc.m_bGraphManaged;
        m_ColorStore = desc.m_ColorStore;
        m_CurrentMaterialBinding = {};
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_bRenderPassActive = true;
        m_CurrentSwapChain = &swapChain;

        if (depthBuffer != nullptr)
        {
            m_CurrentDepthStencilFormat = depthBuffer->GetFormat();
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depthBuffer->GetDepthStencilView();
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
            if (bUseViewportClear)
            {
                m_CommandList->ClearDepthStencilView(
                    dsv,
                    DepthClearFlags(depthBuffer->GetFormat()),
                    desc.m_DepthAttachment.m_Clear.m_Depth,
                    desc.m_DepthAttachment.m_Clear.m_Stencil,
                    1,
                    &clearRect);
            }
            else
            {
                m_CommandList->ClearDepthStencilView(
                    dsv,
                    DepthClearFlags(depthBuffer->GetFormat()),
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
        if (desc.m_ColorLoad == Ant::RHI::AttachmentLoadOp::Clear)
        {
            m_CommandList->ClearRenderTargetView(rtv, color.data(), 0, nullptr);
        }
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

        if (m_ColorStore == Ant::RHI::AttachmentStoreOp::Discard)
        {
            m_CommandList->DiscardResource(CastSwapChain(swapChain).GetCurrentBackBuffer(), nullptr);
        }
        m_CurrentSwapChain = nullptr;
        m_bRenderPassActive = false;
        if (!m_bGraphManaged)
        {
            TransitionSwapChain(swapChain, Ant::RHI::ResourceAccess::RenderTarget, Ant::RHI::ResourceAccess::Present);
        }
    }

    void D3D12CommandList::BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc& desc)
    {
        using namespace Ant::RHI;
        if (!m_bOpen || m_bRenderPassActive)
        {
            throw std::runtime_error("D3D12 texture render pass requires recording without an active pass");
        }
        D3D12Texture* color = desc.m_ColorTarget != nullptr ? &CastTexture(*desc.m_ColorTarget) : nullptr;
        D3D12Texture* depth = desc.m_DepthTarget != nullptr ? &CastTexture(*desc.m_DepthTarget) : nullptr;
        if (color == nullptr && depth == nullptr)
        {
            throw std::runtime_error("D3D12 texture render pass requires an attachment");
        }
        if (color != nullptr && depth != nullptr &&
            (color->GetWidth() != depth->GetWidth() || color->GetHeight() != depth->GetHeight()))
        {
            throw std::runtime_error("D3D12 color and depth extents differ");
        }
        if (depth != nullptr && (!desc.m_DepthAttachment.m_bEnabled || depth->GetDesc().m_Format != desc.m_DepthAttachment.m_Format))
        {
            throw std::runtime_error("D3D12 depth attachment format does not match the render pass");
        }

        const auto validateAttachment = [&](D3D12Texture& attachment, ResourceAccess access)
        {
            const auto state = attachment.GetAccessState();
            if (attachment.GetOwnerQueue() != m_CommandQueue.get() ||
                (state->m_RecordingOwner != nullptr && state->m_RecordingOwner != this))
            {
                throw std::runtime_error("D3D12 attachment belongs to a different queue or recording");
            }
            if (desc.m_bGraphManaged && attachment.GetCurrentAccess() != access)
            {
                throw std::runtime_error("D3D12 graph attachment requires an explicit transition");
            }
        };

        D3D12_CPU_DESCRIPTOR_HANDLE rtv{};
        if (color != nullptr)
        {
            validateAttachment(*color, ResourceAccess::RenderTarget);
            rtv = color->GetRenderTargetView();
        }
        D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
        DXGI_FORMAT depthFormat = DXGI_FORMAT_UNKNOWN;
        ID3D12Resource* implicitDepthResource = nullptr;
        if (depth != nullptr)
        {
            validateAttachment(*depth, ResourceAccess::DepthWrite);
            dsv = depth->GetDepthStencilView();
            depthFormat = depth->GetFormat();
        }
        else if (desc.m_DepthAttachment.m_bEnabled)
        {
            auto& depthBuffer = color->GetOrCreateDepthBuffer(desc.m_DepthAttachment);
            implicitDepthResource = depthBuffer.GetResource();
            dsv = depthBuffer.GetDepthStencilView();
            depthFormat = depthBuffer.GetFormat();
        }

        // Complete preflight before changing either attachment's access or recording barriers.
        m_AccessChanges.reserve(m_AccessChanges.size() + 2);
        m_ReferencedResources.reserve(m_ReferencedResources.size() + 4);
        m_ReferencedAttachmentHeaps.reserve(m_ReferencedAttachmentHeaps.size() + 2);
        const auto trackAttachment = [&](D3D12Texture& attachment, ResourceAccess access)
        {
            if (desc.m_bGraphManaged)
            {
                ClaimAccess(attachment.GetAccessState());
                m_ReferencedResources.push_back(attachment.GetResourceRef());
            }
            else
            {
                Transition(ResourceTransitionDesc{&attachment, attachment.GetCurrentAccess(), access});
            }
            m_ReferencedAttachmentHeaps.emplace_back(attachment.GetAttachmentDescriptorHeap());
        };
        if (color != nullptr)
        {
            trackAttachment(*color, ResourceAccess::RenderTarget);
        }
        if (depth != nullptr)
        {
            trackAttachment(*depth, ResourceAccess::DepthWrite);
        }
        if (implicitDepthResource != nullptr)
        {
            m_ReferencedResources.emplace_back(implicitDepthResource);
        }

        const auto& target = color != nullptr ? *color : *depth;
        m_CurrentTextureRenderTarget = color;
        m_CurrentDepthTarget = depth;
        m_CurrentRenderTargetFormat = color != nullptr ? color->GetFormat() : DXGI_FORMAT_UNKNOWN;
        m_CurrentDepthStencilFormat = depthFormat;
        m_bCurrentDepthEnabled = dsv.ptr != 0;
        m_CurrentRenderTargetWidth = target.GetWidth();
        m_CurrentRenderTargetHeight = target.GetHeight();
        m_CurrentRenderViewport = ResolveTextureRenderViewport(target, desc.m_Viewport);
        m_CurrentMaterialBinding = {};
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_ColorStore = desc.m_ColorStore;
        m_DepthStore = desc.m_DepthStore;
        ResetGraphicsBindings();
        m_bGraphManaged = desc.m_bGraphManaged;
        m_bRenderPassActive = true;
        m_CommandList->OMSetRenderTargets(rtv.ptr != 0 ? 1u : 0u, rtv.ptr != 0 ? &rtv : nullptr,
                                          FALSE, dsv.ptr != 0 ? &dsv : nullptr);
        if (dsv.ptr != 0 && desc.m_DepthLoad == AttachmentLoadOp::Clear)
        {
            m_CommandList->ClearDepthStencilView(
                dsv, DepthClearFlags(depthFormat),
                desc.m_DepthAttachment.m_Clear.m_Depth, desc.m_DepthAttachment.m_Clear.m_Stencil, 0, nullptr);
        }
        if (rtv.ptr != 0 && desc.m_ColorLoad == AttachmentLoadOp::Clear)
        {
            const std::array<float, 4> clear = {
                desc.m_ColorClear.m_R, desc.m_ColorClear.m_G, desc.m_ColorClear.m_B, desc.m_ColorClear.m_A};
            m_CommandList->ClearRenderTargetView(rtv, clear.data(), 0, nullptr);
        }
    }

    void D3D12CommandList::EndTextureRenderPass()
    {
        using namespace Ant::RHI;
        if (!m_bOpen || !m_bRenderPassActive || m_CurrentSwapChain != nullptr)
        {
            throw std::runtime_error("D3D12 texture render pass is not active");
        }
        auto* color = m_CurrentTextureRenderTarget;
        auto* depth = m_CurrentDepthTarget;
        if (color != nullptr && m_ColorStore == AttachmentStoreOp::Discard)
        {
            m_CommandList->DiscardResource(color->GetResource(), nullptr);
        }
        if (depth != nullptr && m_DepthStore == AttachmentStoreOp::Discard)
        {
            m_CommandList->DiscardResource(depth->GetResource(), nullptr);
        }
        m_CurrentTextureRenderTarget = nullptr;
        m_CurrentDepthTarget = nullptr;
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_CurrentMaterialBinding = {};
        m_bRenderPassActive = false;
        if (!m_bGraphManaged && color != nullptr && color->HasShaderResourceView())
        {
            Transition(ResourceTransitionDesc{color, ResourceAccess::RenderTarget, ResourceAccess::ShaderResource});
        }
    }

    void D3D12CommandList::SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants)
    {
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::runtime_error("SetMeshTransformConstants requires an active render pass");
        }
        m_MeshTransformState.Set(constants);
    }

    void D3D12CommandList::SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData)
    {
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::runtime_error("SetMeshUniformData requires an active render pass");
        }
        m_MeshTransformState.Set(uniformData);
    }

    void D3D12CommandList::SetMaterialBinding(const Ant::RHI::MaterialBinding& binding)
    {
        using namespace Ant::RHI;
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::runtime_error("D3D12 material binding requires an active render pass");
        }
        const SamplerDesc* sharedSampler = nullptr;
        const auto validate = [&](SampledTextureBinding slot, MaterialBindingFlags flag)
        {
            if (!HasMaterialBindingFlag(binding.m_Flags, flag))
            {
                if (slot.m_View != nullptr || slot.m_Sampler != nullptr)
                {
                    throw std::runtime_error("D3D12 material binding has an unflagged view or sampler");
                }
                return;
            }
            if (slot.m_View == nullptr || slot.m_Sampler == nullptr)
            {
                throw std::runtime_error("D3D12 material binding requires texture view and sampler");
            }
            const auto& texture = CastTexture(CastShaderResourceView(*slot.m_View).GetTexture());
            const auto& sampler = CastSampler(*slot.m_Sampler).GetDesc();
            if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
                texture.GetCurrentAccess() != ResourceAccess::ShaderResource ||
                !texture.HasShaderResourceView())
            {
                throw std::runtime_error("D3D12 material texture requires shader-resource access on this queue");
            }
            if (sharedSampler != nullptr &&
                (sampler.m_Filter != sharedSampler->m_Filter ||
                 sampler.m_AddressU != sharedSampler->m_AddressU ||
                 sampler.m_AddressV != sharedSampler->m_AddressV))
            {
                throw std::runtime_error("D3D12 textured slots must share one sampler description");
            }
            sharedSampler = &sampler;
        };
        validate(binding.m_BaseColor, MaterialBindingFlags::HasAlbedoTexture);
        validate(binding.m_Normal, MaterialBindingFlags::HasNormalTexture);
        validate(binding.m_Orm, MaterialBindingFlags::HasOrmTexture);
        m_CurrentMaterialBinding = binding;
    }

    void D3D12CommandList::SetShadowMap(const Ant::RHI::IRHIShaderResourceView* view)
    {
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::runtime_error("D3D12 shadow binding requires an active render pass");
        }
        if (view == nullptr)
        {
            m_CurrentShadowMap = nullptr;
            return;
        }
        const auto& nativeView = CastShaderResourceView(*view);
        const auto& texture = CastTexture(nativeView.GetTexture());
        if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
            texture.GetDesc().m_Format != Ant::RHI::Format::D32Float ||
            texture.GetCurrentAccess() != Ant::RHI::ResourceAccess::ShaderResource)
        {
            throw std::runtime_error("D3D12 shadow map requires shader-readable D32Float depth on this queue");
        }
        m_CurrentShadowMap = &nativeView;
    }

    bool D3D12CommandList::CanConsumeUpload(Ant::RHI::UploadDependency dependency) const
    {
        return dependency.m_FenceValue == 0 ||
            (dependency.m_Queue == m_CommandQueue.get() &&
             dependency.m_FenceValue <= m_CommandQueue->GetLastSubmittedFenceValue());
    }

    void D3D12CommandList::SetEnvironmentMap(const Ant::RHI::IRHIShaderResourceView* view)
    {
        ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline::Surface);
        m_CurrentEnvironmentMap = nullptr;
        if (!view)
            return;
        const auto& native = CastShaderResourceView(*view);
        const auto& texture = CastTexture(native.GetTexture());
        if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
            Ant::RHI::GetFormatInfo(texture.GetDesc().m_Format).m_bIsDepthStencil ||
            texture.GetCurrentAccess() != Ant::RHI::ResourceAccess::ShaderResource)
            throw std::runtime_error("D3D12 environment requires shader-readable color on this queue");
        m_CurrentEnvironmentMap = &native;
    }

    void D3D12CommandList::DrawTonemap(const Ant::RHI::IRHIShaderResourceView& view,
                                       const std::array<float, 4>& constants)
    {
        ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline::Surface);
        if (m_bCurrentDepthEnabled || !m_CurrentFrameContext || !IsFiniteFloatArray(constants.data(), constants.size()))
            throw std::logic_error("D3D12 tonemap requires an active color-only pass and finite exposure");
        const auto& native = CastShaderResourceView(view);
        const auto& texture = CastTexture(native.GetTexture());
        if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
            texture.GetDesc().m_Format != Ant::RHI::Format::R16G16B16A16Float ||
            texture.GetCurrentAccess() != Ant::RHI::ResourceAccess::ShaderResource ||
            texture.GetDesc().m_Width < static_cast<std::uint32_t>(m_CurrentRenderViewport.m_Width) ||
            texture.GetDesc().m_Height < static_cast<std::uint32_t>(m_CurrentRenderViewport.m_Height))
            throw std::logic_error("D3D12 tonemap requires scene HDR color covering the destination viewport");
        TrackSampledTexture(native);
        const auto descriptors = m_CurrentFrameContext->GetShaderResourceDescriptors().Allocate(m_Device, 1);
        m_Device->CopyDescriptorsSimple(1, descriptors.m_Cpu, native.GetCpuDescriptor(),
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        ID3D12DescriptorHeap* heaps[]{descriptors.m_Heap};
        m_CommandList->SetDescriptorHeaps(1, heaps);
        auto& pipeline = m_TonemapPipelineCache[m_CurrentRenderTargetFormat];
        if (!pipeline)
            pipeline = std::make_unique<D3D12TonemapPipeline>(m_Device, m_CurrentRenderTargetFormat);
        pipeline->Draw(*m_CommandList.Get(), m_CurrentRenderViewport, descriptors.m_Gpu, constants);
    }

    void D3D12CommandList::CopyBuffer(
        Ant::RHI::IRHIBuffer& source, std::uint64_t sourceOffset,
        Ant::RHI::IRHIBuffer& destination, std::uint64_t destinationOffset, std::uint64_t size)
    {
        using Ant::RHI::ResourceAccess;
        auto* src = dynamic_cast<D3D12Buffer*>(&source);
        auto* dst = dynamic_cast<D3D12Buffer*>(&destination);
        if (!m_bOpen || m_bRenderPassActive || src == nullptr || dst == nullptr || src == dst || size == 0 ||
            source.GetCurrentAccess() != ResourceAccess::CopySource ||
            destination.GetCurrentAccess() != ResourceAccess::CopyDest ||
            sourceOffset > source.GetDesc().m_SizeInBytes || size > source.GetDesc().m_SizeInBytes - sourceOffset ||
            destinationOffset > destination.GetDesc().m_SizeInBytes ||
            size > destination.GetDesc().m_SizeInBytes - destinationOffset)
        {
            throw std::runtime_error("D3D12 buffer copy requires a recording outside a pass and compatible buffers and ranges");
        }
        TransitionBuffer(*src, ResourceAccess::CopySource);
        TransitionBuffer(*dst, ResourceAccess::CopyDest);
        m_CommandList->CopyBufferRegion(dst->GetNativeResource(), destinationOffset,
                                        src->GetNativeResource(), sourceOffset, size);
    }

    void D3D12CommandList::InitBufferFillPipeline()
    {
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[0].Constants.Num32BitValues = static_cast<UINT>(Ant::RHI::FillUint32Constants{}.size());
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 2;
        desc.pParameters = parameters;

        ComPtr<ID3DBlob> serialized;
        ThrowIfFailed(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr),
                      "Serialize D3D12 buffer fill root signature");
        ComPtr<ID3D12RootSignature> signature;
        ThrowIfFailed(m_Device->CreateRootSignature(
                          0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&signature)),
                      "Create D3D12 buffer fill root signature");

        const auto shader = Ant::Render::LoadBuiltinShaderBytecode(
            Ant::Render::BuiltinShader::FillUint32Compute, SupportsShaderModel6(m_Device));
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = signature.Get();
        pipeline.CS = {shader.data(), shader.size()};
        ThrowIfFailed(m_Device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&m_BufferFillPipeline)),
                      "Create D3D12 uint32 fill compute pipeline");
        m_BufferFillRootSignature = std::move(signature);
    }

    void D3D12CommandList::FillBufferUint32(
        Ant::RHI::IRHIBuffer& buffer, std::uint32_t value,
        std::uint32_t elementCount, std::uint32_t elementOffset)
    {
        DispatchCompute(Ant::RHI::MakeFillUint32Dispatch(buffer, value, elementCount, elementOffset));
    }

    void D3D12CommandList::DispatchCompute(const Ant::RHI::ComputeDispatchDesc& desc)
    {
        using namespace Ant::RHI;
        auto* storage = dynamic_cast<D3D12Buffer*>(desc.m_StorageBuffer);
        if (!m_bOpen || m_bRenderPassActive || storage == nullptr || !IsComputeDispatchValid(desc))
        {
            throw std::runtime_error("D3D12 compute requires recording outside a render pass and valid bindings and groups");
        }
        TransitionBuffer(*storage, ResourceAccess::UnorderedAccess);
        if (m_BufferFillPipeline == nullptr)
        {
            InitBufferFillPipeline();
        }
        m_CommandList->SetPipelineState(m_BufferFillPipeline.Get());
        m_CommandList->SetComputeRootSignature(m_BufferFillRootSignature.Get());
        m_CommandList->SetComputeRoot32BitConstants(
            0, static_cast<UINT>(desc.m_Constants.size()), desc.m_Constants.data(), 0);
        m_CommandList->SetComputeRootUnorderedAccessView(1, storage->GetNativeResource()->GetGPUVirtualAddress());
        m_CommandList->Dispatch(desc.m_GroupCountX, desc.m_GroupCountY, desc.m_GroupCountZ);
    }

    void D3D12CommandList::UnorderedAccessBarrier(Ant::RHI::IRHIBuffer& buffer)
    {
        auto* storage = dynamic_cast<D3D12Buffer*>(&buffer);
        if (!m_bOpen || m_bRenderPassActive || storage == nullptr ||
            storage->GetCurrentAccess() != Ant::RHI::ResourceAccess::UnorderedAccess)
        {
            throw std::runtime_error("D3D12 unordered access barrier requires a writable storage buffer outside a pass");
        }
        TransitionBuffer(*storage, Ant::RHI::ResourceAccess::UnorderedAccess);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = storage->GetNativeResource();
        m_CommandList->ResourceBarrier(1, &barrier);
    }

    void D3D12CommandList::BeginDebugLabel(std::string_view name)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("D3D12 debug label requires an active recording");
        }

        if (m_bCaptureTimings)
        {
            auto& slot = m_TimingSlots[m_TimingSlotIndex];
            if (m_TimingLabelDepth < m_TimingLabelStack.size() &&
                slot.m_Ranges.size() < TimestampCapacity / 2)
            {
                const auto range = slot.m_Ranges.size();
                slot.m_Ranges.push_back({std::string(name), slot.m_Count++});
                m_TimingLabelStack[m_TimingLabelDepth] = range;
                m_CommandList->EndQuery(m_TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                    static_cast<UINT>(m_TimingSlotIndex) * TimestampCapacity + slot.m_Ranges.back().m_Begin);
            }
            else
            {
                slot.m_bTruncated = true;
                if (m_TimingLabelDepth < m_TimingLabelStack.size())
                    m_TimingLabelStack[m_TimingLabelDepth] = TimestampCapacity;
            }
            ++m_TimingLabelDepth;
        }

#if defined(ANT_WITH_WINPIX_EVENT_RUNTIME)
        if (IsPixEventRuntimeAvailable())
        {
            const std::string label(name);
            PIXBeginEvent(m_CommandList.Get(), PIX_COLOR_DEFAULT, "%s", label.c_str());
        }
#else
        // Pass names continue to be available through the RenderGraph dumps.
        (void)name;
#endif
    }

    void D3D12CommandList::EndDebugLabel() noexcept
    {
        if (m_bCaptureTimings && m_TimingLabelDepth)
        {
            --m_TimingLabelDepth;
            if (m_TimingLabelDepth < m_TimingLabelStack.size() &&
                m_TimingLabelStack[m_TimingLabelDepth] != TimestampCapacity)
            {
                auto& slot = m_TimingSlots[m_TimingSlotIndex];
                auto& range = slot.m_Ranges[m_TimingLabelStack[m_TimingLabelDepth]];
                range.m_End = slot.m_Count++;
                m_CommandList->EndQuery(m_TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                    static_cast<UINT>(m_TimingSlotIndex) * TimestampCapacity + range.m_End);
            }
        }
#if defined(ANT_WITH_WINPIX_EVENT_RUNTIME)
        if (m_bOpen && IsPixEventRuntimeAvailable())
        {
            PIXEndEvent(m_CommandList.Get());
        }
#endif
    }

    void D3D12CommandList::CaptureGpuTiming(std::uint64_t frameNumber)
    {
        if (!m_bOpen || m_bRenderPassActive || m_bCaptureTimings)
            throw std::logic_error("GPU timings must begin once before recording passes");
        if (!m_TimestampReadback)
        {
            auto* queue = m_CommandQueue->GetNativeQueue();
            ThrowIfFailed(queue->GetTimestampFrequency(&m_TimestampFrequency), "Read graphics timestamp frequency");
            if (!m_TimestampFrequency)
                throw std::runtime_error("Graphics queue has no usable timestamp frequency");
            D3D12_QUERY_HEAP_DESC queries{};
            queries.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
            queries.Count = TimestampCapacity * FrameResourceCount;
            ThrowIfFailed(m_Device->CreateQueryHeap(&queries, IID_PPV_ARGS(&m_TimestampHeap)),
                "Allocate graphics timestamp queries");

            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            heap.CreationNodeMask = 1;
            heap.VisibleNodeMask = 1;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = static_cast<UINT64>(queries.Count) * sizeof(std::uint64_t);
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            ThrowIfFailed(m_Device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&m_TimestampReadback)),
                "Allocate graphics timestamp readback");
        }
        auto& slot = m_TimingSlots[m_TimingSlotIndex];
        if (slot.m_Fence)
            throw std::logic_error("Graphics timing slot reused before its fence completed");
        slot.m_FrameNumber = frameNumber;
        slot.m_Count = 1;
        slot.m_bTruncated = false;
        slot.m_Ranges.clear();
        slot.m_Ranges.push_back({"Frame", 0});
        m_TimingLabelDepth = 0;
        m_bCaptureTimings = true;
        m_CommandList->EndQuery(m_TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
            static_cast<UINT>(m_TimingSlotIndex) * TimestampCapacity);
    }

    void D3D12CommandList::CollectTimings(std::uint64_t completedFence)
    {
        for (auto index = 0u; index < m_TimingSlots.size(); ++index)
        {
            auto& slot = m_TimingSlots[index];
            if (!slot.m_Fence || slot.m_Fence > completedFence)
                continue;
            Ant::RHI::GpuFrameTiming frame;
            frame.m_FrameNumber = slot.m_FrameNumber;
            frame.m_FenceValue = slot.m_Fence;
            frame.m_bTruncated = slot.m_bTruncated;
            frame.m_Ranges.reserve(slot.m_Ranges.size());
            const std::size_t offset = index * TimestampCapacity;
            const D3D12_RANGE used{offset * sizeof(std::uint64_t), (offset + slot.m_Count) * sizeof(std::uint64_t)};
            void* mapped = nullptr;
            ThrowIfFailed(m_TimestampReadback->Map(0, &used, &mapped), "Read graphics timestamps");
            const auto* ticks = static_cast<const std::uint64_t*>(mapped) + offset;
            const auto scale = 1000.0 / static_cast<double>(m_TimestampFrequency);
            frame.m_FirstTimestamp = ticks[0];
            frame.m_TimestampFrequency = m_TimestampFrequency;
            for (auto& range : slot.m_Ranges)
            {
                const double duration = static_cast<double>(ticks[range.m_End] - ticks[range.m_Begin]) * scale;
                const double start = static_cast<double>(ticks[range.m_Begin] - ticks[0]) * scale;
                frame.m_Ranges.push_back({std::move(range.m_Name), duration, start});
            }
            const D3D12_RANGE written{};
            m_TimestampReadback->Unmap(0, &written);
            m_CompletedTimings.push_back(std::move(frame));
            slot.m_Fence = 0;
        }
    }

    std::vector<Ant::RHI::GpuFrameTiming> D3D12CommandList::TakeCompletedGpuTimings()
    {
        CollectTimings(m_CommandQueue->GetCompletedFenceValue());
        std::vector<Ant::RHI::GpuFrameTiming> result;
        result.swap(m_CompletedTimings);
        std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
            return a.m_FenceValue < b.m_FenceValue;
        });
        return result;
    }

    void D3D12CommandList::ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline pipeline) const
    {
        using Ant::RHI::GraphicsPipeline;
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::logic_error("D3D12 graphics pipeline binding requires an active render pass");
        }
        const bool hasColor = m_CurrentRenderTargetFormat != DXGI_FORMAT_UNKNOWN;
        if ((pipeline == GraphicsPipeline::Surface && !hasColor) ||
            (pipeline == GraphicsPipeline::DepthOnly && (hasColor || !m_bCurrentDepthEnabled)))
        {
            throw std::invalid_argument("D3D12 graphics pipeline does not match the active attachments");
        }
    }

    void D3D12CommandList::ValidateGraphicsInput(const Ant::RHI::IRHIBuffer& buffer) const
    {
        if (!m_bOpen || !m_bRenderPassActive)
        {
            throw std::logic_error("D3D12 graphics input binding requires an active render pass");
        }
        const auto* native = dynamic_cast<const D3D12Buffer*>(&buffer);
        if (native == nullptr || native->GetOwnerQueue() != m_CommandQueue.get() ||
            native->GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
        {
            throw std::invalid_argument("D3D12 graphics input requires vertex or index access on this queue");
        }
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
        const bool skinned = desc.m_SkinPalette != nullptr;
        if (skinned && desc.m_VertexStrideInBytes != sizeof(Ant::Render::PackedSkinnedMeshVertex))
            throw std::runtime_error("D3D12 skin palette requires the skinned vertex layout");
        auto& allocator = m_CurrentFrameContext->GetTransientUniformAllocator();
        const auto skinAddress = skinned
            ? allocator.Upload(m_Device, desc.m_SkinPalette, sizeof(*desc.m_SkinPalette)) : 0;

        if (m_CurrentRenderTargetFormat == DXGI_FORMAT_UNKNOWN)
        {
            const auto key = (static_cast<std::uint64_t>(m_CurrentDepthStencilFormat) << 1u) |
                static_cast<std::uint64_t>(skinned);
            auto& pipeline = m_ShadowPipelineCache[key];
            if (pipeline == nullptr)
            {
                pipeline = std::make_unique<D3D12ShadowPipeline>(m_Device, m_CurrentDepthStencilFormat, skinned);
            }
            auto uniformBindings = UploadMeshUniformData(m_Device, allocator, uniformData);
            uniformBindings.m_SkinConstantBuffer = skinAddress;
            pipeline->Draw(*m_CommandList.Get(), m_CurrentRenderViewport, desc,
                           uniformBindings, *vertexBuffer, *indexBuffer);
            return;
        }

        auto uniformBindings = UploadMeshUniformData(m_Device, allocator, uniformData, &m_CurrentMaterialBinding);
        uniformBindings.m_SkinConstantBuffer = skinAddress;
        const auto textures = m_CurrentFrameContext->GetShaderResourceDescriptors().Allocate(m_Device, 5);
        const std::array materialSlots{
            m_CurrentMaterialBinding.m_BaseColor, m_CurrentMaterialBinding.m_Normal, m_CurrentMaterialBinding.m_Orm};
        const Ant::RHI::SamplerDesc* sampler = nullptr;
        for (std::uint32_t index = 0; index < materialSlots.size(); ++index)
        {
            const auto& slot = materialSlots[index];
            if (slot.m_View == nullptr)
            {
                WriteNullTexture(*m_Device, DXGI_FORMAT_R8G8B8A8_UNORM, textures.CpuAt(index));
                continue;
            }
            const auto& nativeView = CastShaderResourceView(*slot.m_View);
            TrackSampledTexture(nativeView);
            m_Device->CopyDescriptorsSimple(1, textures.CpuAt(index), nativeView.GetCpuDescriptor(),
                                             D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            sampler = &slot.m_Sampler->GetDesc();
        }
        if (m_CurrentShadowMap != nullptr)
        {
            TrackSampledTexture(*m_CurrentShadowMap);
            m_Device->CopyDescriptorsSimple(1, textures.CpuAt(3), m_CurrentShadowMap->GetCpuDescriptor(),
                                             D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        else
        {
            WriteNullTexture(*m_Device, DXGI_FORMAT_R32_FLOAT, textures.CpuAt(3));
        }
        if (m_CurrentEnvironmentMap)
        {
            TrackSampledTexture(*m_CurrentEnvironmentMap);
            m_Device->CopyDescriptorsSimple(1, textures.CpuAt(4), m_CurrentEnvironmentMap->GetCpuDescriptor(),
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        else
        {
            WriteNullTexture(*m_Device, DXGI_FORMAT_R8G8B8A8_UNORM, textures.CpuAt(4));
        }
        const bool bTextured = sampler != nullptr;
        D3D12FrameDescriptorRange samplerRange;
        if (bTextured)
        {
            samplerRange = m_CurrentFrameContext->GetSamplerDescriptors().Allocate(m_Device, 1);
            D3D12_SAMPLER_DESC samplerDesc{};
            samplerDesc.Filter = sampler->m_Filter == Ant::RHI::SamplerFilter::Point
                ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            samplerDesc.AddressU = SamplerAddress(sampler->m_AddressU);
            samplerDesc.AddressV = SamplerAddress(sampler->m_AddressV);
            samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            samplerDesc.MaxAnisotropy = 1;
            samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
            m_Device->CreateSampler(&samplerDesc, samplerRange.m_Cpu);
        }
        ID3D12DescriptorHeap* descriptorHeaps[] = {textures.m_Heap, samplerRange.m_Heap};
        m_CommandList->SetDescriptorHeaps(bTextured ? 2u : 1u, descriptorHeaps);

        const D3D12MeshPipelineKey pipelineKey{
            .m_RenderTargetFormat = m_CurrentRenderTargetFormat,
            .m_DepthStencilFormat = m_CurrentDepthStencilFormat,
            .m_bDepthEnabled = m_bCurrentDepthEnabled,
            .m_bDepthWriteEnabled = m_bCurrentDepthEnabled,
            .m_bTextured = bTextured,
            .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
            .m_VertexLayout = skinned ? D3D12MeshVertexLayout::PackedSkinnedMesh : D3D12MeshVertexLayout::PackedStaticMesh,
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
            *indexBuffer,
            textures.GpuAt(0),
            textures.GpuAt(3),
            samplerRange.m_Gpu);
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

        if (m_bCaptureTimings)
        {
            if (m_TimingLabelDepth)
                throw std::logic_error("Cannot resolve timestamps with open GPU timing labels");
            auto& slot = m_TimingSlots[m_TimingSlotIndex];
            slot.m_Ranges.front().m_End = slot.m_Count++;
            const auto first = static_cast<UINT>(m_TimingSlotIndex) * TimestampCapacity;
            m_CommandList->EndQuery(m_TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                first + slot.m_Ranges.front().m_End);
            m_CommandList->ResolveQueryData(m_TimestampHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP,
                first, slot.m_Count, m_TimestampReadback.Get(), first * sizeof(std::uint64_t));
            m_ReferencedResources.push_back(m_TimestampReadback);
        }
        ThrowIfFailed(m_CommandList->Close(), "Close command list");
        m_bOpen = false;
        m_SubmissionState.MarkReadyForSubmit();
    }

    void D3D12CommandList::Abandon() noexcept
    {
        if (m_bOpen)
        {
            (void)m_CommandList->Close();
        }
        m_bOpen = false;
        m_bCaptureTimings = false;
        m_bRenderPassActive = false;
        m_CurrentFrameContext = nullptr;
        ResetGraphicsBindings();
        ReleaseAccess(true);
        m_ReferencedAttachmentHeaps.clear();
        m_ReferencedResources.clear();
        RunSubmitCallbacks(0);
        m_SubmissionState.Abandon();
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

    std::shared_ptr<D3D12FrameContext> D3D12CommandList::StageSubmission() noexcept
    {
        m_CurrentFrameContext->RetainSubmittedResources(m_ReferencedResources, m_ReferencedAttachmentHeaps,
            m_bCaptureTimings ? m_TimestampHeap.Get() : nullptr);
        return m_CurrentFrameContext;
    }

    void D3D12CommandList::MarkSubmitted(std::uint64_t fenceValue)
    {
        ValidateReadyForSubmit();

        m_FrameResources.MarkSubmitted(*m_CurrentFrameContext, fenceValue);
        if (m_bCaptureTimings)
        {
            m_TimingSlots[m_TimingSlotIndex].m_Fence = fenceValue;
            m_TimingSlotIndex = (m_TimingSlotIndex + 1) % m_TimingSlots.size();
            m_bCaptureTimings = false;
        }
        m_CurrentFrameContext.reset();
        ReleaseAccess(false);
        RunSubmitCallbacks(fenceValue);
        m_SubmissionState.MarkSubmitted();
    }

    void D3D12CommandList::TrackDrawResource(const D3D12Buffer& buffer)
    {
        if (buffer.GetOwnerQueue() != m_CommandQueue.get() ||
            buffer.GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
        {
            throw std::runtime_error("D3D12 draw buffer requires vertex or index access on this queue");
        }
        ClaimAccess(buffer.GetAccessState());
        m_BufferStates.try_emplace(
            buffer.GetNativeResource(),
            buffer.GetDesc().m_Usage == Ant::RHI::BufferUsage::Vertex
                ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER : D3D12_RESOURCE_STATE_INDEX_BUFFER);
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
        ClaimAccess(texture.GetAccessState());
        ComPtr<ID3D12Resource> resource = texture.GetResourceRef();
        if (resource == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh attempted to reference a null texture resource");
        }
        m_ReferencedResources.push_back(std::move(resource));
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
        , m_UploadPages(device)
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
        std::lock_guard lock(m_Mutex);
        auto* commands = dynamic_cast<D3D12CommandList*>(&commandList);
        if (commands == nullptr || commands->GetOwnerQueue() != this)
        {
            throw std::runtime_error("D3D12 queue received a command list from a different queue");
        }
        if (m_bSignalFailed)
        {
            throw std::runtime_error("D3D12 queue is unavailable after a signal failure");
        }
        commands->ValidateReadyForSubmit();
        m_Fence.ValidateCanSignal();

        // Allocate before executing. Only the queue can release these references
        // once the fence completes, including when Resize runs before another Begin.
        auto& submitted = m_SubmittedFrames.emplace_back();
        submitted.m_Frame = commands->StageSubmission();
        submitted.m_FenceValue = UnfencedSubmission;
        ID3D12CommandList* lists[] = {commands->GetNativeCommandList()};
        m_CommandQueue->ExecuteCommandLists(1, lists);
        std::uint64_t fenceValue = 0;
        try
        {
            fenceValue = m_Fence.Signal(m_CommandQueue.Get());
        }
        catch (...)
        {
            // ExecuteCommandLists already ran. Keep the frame, and let an idle
            // drain or device teardown release it instead of treating it as abandoned.
            m_bSignalFailed = true;
            commands->MarkSubmitted(UnfencedSubmission);
            throw;
        }
        submitted.m_FenceValue = fenceValue;
        commands->MarkSubmitted(fenceValue);
        RetireCompletedResources();
        return fenceValue;
    }

    std::uint64_t D3D12CommandQueue::GetCompletedFenceValue() const
    {
        return m_Fence.GetCompletedValue();
    }

    std::uint64_t D3D12CommandQueue::SubmitUpload(
        ID3D12Resource& destination, std::uint64_t size, std::uint64_t alignment,
        const D3D12UploadPages::Record& record)
    {
        std::lock_guard lock(m_Mutex);
        if (m_bSignalFailed)
        {
            throw std::runtime_error("D3D12 queue is unavailable after a signal failure");
        }
        m_Fence.ValidateCanSignal();
        return m_UploadPages.Submit(*m_CommandQueue.Get(), m_Fence, destination, size, alignment, record);
    }

    void D3D12CommandQueue::WaitForIdle()
    {
        std::lock_guard lock(m_Mutex);
        const auto value = m_Fence.Signal(m_CommandQueue.Get());
        m_Fence.WaitForValue(value);
        m_bUnfencedWorkDrained = m_bSignalFailed;
        RetireCompletedResources();
    }

    void D3D12CommandQueue::WaitForFenceValue(std::uint64_t fenceValue)
    {
        std::lock_guard lock(m_Mutex);
        if (fenceValue == UnfencedSubmission)
        {
            if (!m_bUnfencedWorkDrained && m_Fence.GetCompletedValue() != UnfencedSubmission)
            {
                WaitForIdle();
                return;
            }
        }
        else if (fenceValue > 0)
        {
            m_Fence.WaitForValue(fenceValue);
        }
        RetireCompletedResources();
    }

    std::uint64_t D3D12CommandQueue::GetLastSubmittedFenceValue() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_Fence.GetLastSignaledValue();
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object)
    {
        std::lock_guard lock(m_Mutex);
        DeferredDelete(std::move(object), m_Fence.GetLastSignaledValue());
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object, std::uint64_t fenceValue)
    {
        std::lock_guard lock(m_Mutex);
        if (fenceValue <= m_Fence.GetCompletedValue())
        {
            return;
        }
        // In an allocation failure, the caller still holds the object while the fence is drained.
        try
        {
            m_DeferredDeletionQueue.Enqueue(object, fenceValue);
        }
        catch (const std::bad_alloc&)
        {
            WaitForFenceValue(fenceValue);
        }
    }

    void D3D12CommandQueue::RetireCompletedResources()
    {
        std::lock_guard lock(m_Mutex);
        const auto completed = m_bUnfencedWorkDrained ? UnfencedSubmission : m_Fence.GetCompletedValue();
        std::erase_if(m_SubmittedFrames, [completed](const SubmittedFrame& submitted)
        {
            if (submitted.m_FenceValue > completed)
            {
                return false;
            }
            submitted.m_Frame->ReleaseSubmittedResources();
            return true;
        });
        m_DeferredDeletionQueue.Retire(completed);
        m_UploadPages.Retire(completed);
    }

    std::size_t D3D12CommandQueue::GetPendingDeletionCount() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_DeferredDeletionQueue.GetPendingObjectCount();
    }

    std::size_t D3D12CommandQueue::GetPendingSubmissionCount() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_SubmittedFrames.size();
    }

    std::size_t D3D12CommandQueue::GetUploadPageCount() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_UploadPages.GetPageCount();
    }

    ID3D12CommandQueue* D3D12CommandQueue::GetNativeQueue() const noexcept
    {
        return m_CommandQueue.Get();
    }
}
