#include "D3D12CommandQueue.h"
#include <chrono>

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12ProgrammablePipeline.h"
#include "D3D12SwapChain.h"
#include "D3D12Texture.h"
#include "Logging/Log.h"
#include "ShaderArtifact.h"

#if defined(ANT_WITH_WINPIX_EVENT_RUNTIME)
#include <pix3.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <atomic>
#include <future>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <typeinfo>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>
#include <variant>

namespace Ant::D3D12
{
    namespace
    {
        ANT_DEFINE_LOG_CATEGORY_STATIC(LogD3D12RegionPipelines, Log, VeryVerbose);
        constexpr std::uint32_t Position3fStrideInBytes = sizeof(float) * 3u;
        constexpr std::uint64_t UnfencedSubmission = std::numeric_limits<std::uint64_t>::max();
        constexpr const char* DebugUITraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
        constexpr const char* DebugUITraceFileName = "AntEditorDebugUITrace.log";

        D3D12MeshPipelineKey MeshPipelineKey(DXGI_FORMAT color, DXGI_FORMAT depth, bool depthEnabled,
            bool skinned, bool textured, bool virtualTexture, bool doubleSided, bool thinGlass, bool alphaMasked,
            bool extended, bool prepassed) noexcept
        {
            static const bool earlyDepth = [] {
                wchar_t value[2]{};
                return GetEnvironmentVariableW(L"ANT_RENDER_DISABLE_EARLY_VT_DEPTH", value, 2) != 1 || value[0] != L'1';
            }();
            D3D12MeshPipelineKey key{.m_RenderTargetFormat = color, .m_DepthStencilFormat = depth,
                .m_bDepthEnabled = depthEnabled, .m_bDepthWriteEnabled = depthEnabled && !thinGlass,
                .m_bTextured = textured, .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
                .m_CullMode = doubleSided ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK,
                .m_VertexLayout = skinned ? D3D12MeshVertexLayout::PackedSkinnedMesh : D3D12MeshVertexLayout::PackedStaticMesh,
                .m_bBlendEnabled = thinGlass, .m_bVirtualTexture = virtualTexture};
            // Matched D32 draws already have their final depth. Keep the
            // material clip for coplanar cutouts and leave masked VT on its
            // original path: absent alpha texels must still request pages.
            static const bool matchedDepth = [] {
                wchar_t value[2]{};
                return GetEnvironmentVariableW(L"ANT_RENDER_MASK_LEQUAL", value, 2) != 1 || value[0] != L'1';
            }();
            if (matchedDepth && prepassed && depthEnabled && depth == DXGI_FORMAT_D32_FLOAT &&
                !thinGlass && !(alphaMasked && virtualTexture))
            {
                key.m_DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
                key.m_bDepthWriteEnabled = false;
            }
            key.m_bEarlyVirtualTextureDepth = CanUseEarlyVirtualTextureDepth(key, alphaMasked, earlyDepth);
            static const bool specialize = [] {
                wchar_t value[2]{};
                return GetEnvironmentVariableW(L"ANT_RENDER_GENERAL_SURFACE", value, 2) != 1 || value[0] != L'1';
            }();
            key.m_bStandardSurface = specialize && !extended && !thinGlass && !alphaMasked &&
                (!virtualTexture || key.m_bEarlyVirtualTextureDepth);
            return key;
        }

        ShadowCoverage MeshShadowCoverage(bool masked, bool textured, bool virtualTexture) noexcept
        {
            return !masked ? ShadowCoverage::Opaque : virtualTexture ? ShadowCoverage::VirtualTextured :
                textured ? ShadowCoverage::Textured : ShadowCoverage::Constant;
        }

        struct ShadowPipelineKey
        {
            DXGI_FORMAT m_Format;
            bool m_bSkinned;
            bool m_bDoubleSided;
            ShadowCoverage m_Coverage;
            bool m_bCameraDepth;
            friend bool operator==(const ShadowPipelineKey&, const ShadowPipelineKey&) = default;
        };
        using ScenePipelineKey = std::variant<D3D12MeshPipelineKey, ShadowPipelineKey, DXGI_FORMAT>;

        struct ScenePipelineKeyHash
        {
            std::size_t operator()(const ScenePipelineKey& key) const noexcept
            {
                return std::visit([](const auto& native) -> std::size_t {
                    using Key = std::decay_t<decltype(native)>;
                    if constexpr (std::is_same_v<Key, D3D12MeshPipelineKey>)
                        return D3D12MeshPipelineKeyHash{}(native);
                    else if constexpr (std::is_same_v<Key, ShadowPipelineKey>)
                        return (static_cast<std::size_t>(native.m_Format) << 5u) |
                            (static_cast<std::size_t>(native.m_bCameraDepth) << 4u) |
                            (static_cast<std::size_t>(native.m_Coverage) << 2u) |
                            (static_cast<std::size_t>(native.m_bDoubleSided) << 1u) |
                            static_cast<std::size_t>(native.m_bSkinned);
                    else
                        return static_cast<std::size_t>(native);
                }, key);
            }
        };

        D3D12MeshPipelineKey ResolveKey() noexcept
        {
            return {.m_RenderTargetFormat = DXGI_FORMAT_R16G16B16A16_FLOAT,
                .m_CullMode = D3D12_CULL_MODE_NONE, .m_bSurfaceResolve = true};
        }

        bool CanUseSurfaceTargets(const RHI::MeshPipelinePrecacheDesc& desc)
        {
            return !desc.m_bThinGlass && desc.m_DepthFormat == RHI::Format::D32Float &&
                desc.m_ColorFormat == RHI::Format::R16G16B16A16Float;
        }

        std::optional<ScenePipelineKey> PrecacheKey(const RHI::MeshPipelinePrecacheDesc& desc)
        {
            const auto color = ToDxgiFormat(desc.m_ColorFormat);
            const auto depth = ToDxgiFormat(desc.m_DepthFormat);
            if (desc.m_bInstanced && (desc.m_bSkinned || desc.m_bThinGlass || color == DXGI_FORMAT_UNKNOWN))
                return std::nullopt;
            if (color != DXGI_FORMAT_UNKNOWN)
            {
                auto key = MeshPipelineKey(color, depth, depth != DXGI_FORMAT_UNKNOWN, desc.m_bSkinned,
                    desc.m_bTextured, desc.m_bVirtualTexture, desc.m_bDoubleSided, desc.m_bThinGlass, desc.m_bAlphaMasked,
                    desc.m_bExtendedSurface, desc.m_bPrepassedDepth);
                if (desc.m_bInstanced) key.m_VertexLayout = D3D12MeshVertexLayout::PackedInstancedMesh;
                return key;
            }
            if (depth != DXGI_FORMAT_UNKNOWN)
                return ShadowPipelineKey{depth, desc.m_bSkinned, desc.m_bDoubleSided,
                    MeshShadowCoverage(desc.m_bAlphaMasked, desc.m_bTextured, desc.m_bVirtualTexture), desc.m_bCameraDepth};
            return {};
        }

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
                return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            case Ant::RHI::ResourceAccess::VertexOrIndexBuffer:
                return D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
                    D3D12_RESOURCE_STATE_INDEX_BUFFER;
            case Ant::RHI::ResourceAccess::CopySource:
                return D3D12_RESOURCE_STATE_COPY_SOURCE;
            case Ant::RHI::ResourceAccess::CopyDest:
                return D3D12_RESOURCE_STATE_COPY_DEST;
            case Ant::RHI::ResourceAccess::UnorderedAccess:
                return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            case Ant::RHI::ResourceAccess::IndirectArgument:
                return D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
            default:
                return D3D12_RESOURCE_STATE_COMMON;
            }
        }

        // Draws revisit the same final classes thousands of times. Exact
        // RTTI identity proves this downcast without a hierarchy walk. Leave
        // null, cross-module and foreign objects to the standard cast.
        template<class Native, class Interface>
        Native* CheckedResource(Interface* resource) noexcept
        {
            static_assert(std::is_final_v<Native>);
            if (resource && &typeid(*resource) == &typeid(Native))
                return static_cast<Native*>(resource);
            return dynamic_cast<Native*>(resource);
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
            D3D12Texture* d3d12Texture = CheckedResource<D3D12Texture>(&texture);
            if (d3d12Texture == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture");
            }
            return *d3d12Texture;
        }

        const D3D12Texture& CastTexture(const Ant::RHI::IRHITexture& texture)
        {
            const D3D12Texture* d3d12Texture = CheckedResource<const D3D12Texture>(&texture);
            if (d3d12Texture == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture");
            }
            return *d3d12Texture;
        }

        const D3D12ShaderResourceView& CastShaderResourceView(
            const Ant::RHI::IRHIShaderResourceView& view)
        {
            const D3D12ShaderResourceView* d3d12View = CheckedResource<const D3D12ShaderResourceView>(&view);
            if (d3d12View == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 texture view");
            }
            return *d3d12View;
        }

        D3D12Sampler& CastSampler(Ant::RHI::IRHISampler& sampler)
        {
            D3D12Sampler* d3d12Sampler = CheckedResource<D3D12Sampler>(&sampler);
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

        void WriteMaterialSampler(ID3D12Device& device, const RHI::SamplerDesc& sampler,
            D3D12_CPU_DESCRIPTOR_HANDLE destination)
        {
            D3D12_SAMPLER_DESC desc{};
            desc.Filter = sampler.m_Filter == RHI::SamplerFilter::Point
                ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            desc.AddressU = SamplerAddress(sampler.m_AddressU);
            desc.AddressV = SamplerAddress(sampler.m_AddressV);
            desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            desc.MaxAnisotropy = 1;
            desc.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            desc.MaxLOD = D3D12_FLOAT32_MAX;
            device.CreateSampler(&desc, destination);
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

    struct D3D12CommandList::ScenePipelineCache
    {
        using Clock = std::chrono::steady_clock;
        using Pipeline = std::variant<std::unique_ptr<D3D12MeshPipeline>,
            std::unique_ptr<D3D12ShadowPipeline>, std::unique_ptr<D3D12TonemapPipeline>>;
        enum class State { Queued, Compiling, Ready, Failed, Canceled };

        struct Entry
        {
            ScenePipelineKey m_Key;
            Pipeline m_Pipeline;
            std::exception_ptr m_Error;
            State m_State = State::Queued;
            std::size_t m_Leases = 0;
            std::uint64_t m_RequestedBy = 0;
        };

        struct Request
        {
            std::vector<std::shared_ptr<Entry>> m_Entries;
            std::uint64_t m_Frame = 0;
            Clock::time_point m_Start = Clock::now();
            bool m_bReportedReady = false;
        };

        explicit ScenePipelineCache(ID3D12Device& device, std::shared_ptr<D3D12PipelineLibrary> library)
            : m_Library(std::move(library)), m_Device(&device) {}
        std::shared_ptr<D3D12PipelineLibrary> m_Library;

        ~ScenePipelineCache()
        {
            if (!m_Worker.joinable())
                return;
            {
                std::lock_guard lock(m_Mutex);
                m_Worker.request_stop();
            }
            m_Condition.notify_all();
            m_Worker.join();
        }

        std::pair<Pipeline*, bool> Get(const ScenePipelineKey& key, D3D12PipelineCreationContext context)
        {
            std::unique_lock lock(m_Mutex);
            for (;;)
            {
                const auto found = m_Entries.find(key);
                if (found == m_Entries.end())
                {
                    auto entry = std::make_shared<Entry>();
                    entry->m_Key = key;
                    entry->m_State = State::Compiling;
                    if (!m_Entries.emplace(key, entry).second)
                        continue;
                    lock.unlock();
                    Compile(entry, context);
                    if (entry->m_Error)
                        std::rethrow_exception(entry->m_Error);
                    return {&entry->m_Pipeline, true};
                }

                const auto entry = found->second;
                if (entry->m_State == State::Ready)
                    return {&entry->m_Pipeline, false};
                if (entry->m_State == State::Queued || entry->m_State == State::Compiling)
                {
                    ANT_LOG(LogD3D12RegionPipelines, Warning, "Live pipeline demand joined region precache request={} phase={}",
                        entry->m_RequestedBy, context.m_Phase);
                    m_Condition.wait(lock, [&] {
                        return entry->m_State != State::Queued && entry->m_State != State::Compiling;
                    });
                }
                if (entry->m_Error)
                    std::rethrow_exception(entry->m_Error);
                if (entry->m_State == State::Ready)
                    return {&entry->m_Pipeline, false};
                // A canceled queued entry was erased. A new ticket may already own its key.
            }
        }

        std::size_t CompileBatch(std::span<const ScenePipelineKey> keys, std::span<const std::size_t> principal,
            unsigned workers);

        bool Warm(std::uint64_t id, std::span<const ScenePipelineKey> keys)
        {
            std::unique_lock lock(m_Mutex);
            auto& request = m_Requests[id];
            if (!std::ranges::equal(request.m_Entries, keys, {}, [](const auto& entry) { return entry->m_Key; }))
            {
                Request replacement;
                replacement.m_Entries.reserve(keys.size());
                try
                {
                    for (const auto& key : keys)
                    {
                        auto found = m_Entries.find(key);
                        if (found == m_Entries.end())
                        {
                            auto entry = std::make_shared<Entry>();
                            entry->m_Key = key;
                            entry->m_RequestedBy = id;
                            m_Work.emplace_back(entry);
                            found = m_Entries.emplace(key, std::move(entry)).first;
                        }
                        ++found->second->m_Leases;
                        replacement.m_Entries.push_back(found->second);
                    }
                    if (!m_Worker.joinable() && !m_Work.empty())
                        m_Worker = std::jthread([this](std::stop_token stop) { Run(stop); });
                }
                catch (...)
                {
                    Release(replacement);
                    m_Condition.notify_all();
                    throw;
                }
                Release(request);
                request = std::move(replacement);
                m_Condition.notify_all();
                ANT_LOG(LogD3D12RegionPipelines, Display, "Region PSO warmup requested request={} keys={}", id, keys.size());
            }
            request.m_Frame = m_Frame;
            for (const auto& entry : request.m_Entries)
                if (entry->m_Error)
                    std::rethrow_exception(entry->m_Error);
            const bool ready = std::ranges::all_of(request.m_Entries, [](const auto& entry) {
                return entry->m_State == State::Ready;
            });
            if (ready && !request.m_bReportedReady)
            {
                request.m_bReportedReady = true;
                ANT_LOG(LogD3D12RegionPipelines, Display, "Region PSO warmup ready request={} keys={} elapsedMs={}",
                    id, keys.size(), std::chrono::duration<double, std::milli>(Clock::now() - request.m_Start).count());
            }
            return ready;
        }

        void EndFrame() noexcept
        {
            std::lock_guard lock(m_Mutex);
            for (auto it = m_Requests.begin(); it != m_Requests.end();)
            {
                if (it->second.m_Frame == m_Frame)
                {
                    ++it;
                    continue;
                }
                if (!it->second.m_bReportedReady)
                    RunCleanupNoThrow([&] { ANT_LOG(LogD3D12RegionPipelines, Display,
                        "Region PSO warmup released request={} keys={}", it->first, it->second.m_Entries.size()); });
                Release(it->second);
                it = m_Requests.erase(it);
            }
            m_Condition.notify_all();
        }

        std::uint64_t m_Frame = 0;

      private:
        void Release(const Request& request) noexcept
        {
            for (const auto& entry : request.m_Entries)
            {
                if (--entry->m_Leases != 0)
                    continue;
                if (entry->m_State == State::Queued)
                    entry->m_State = State::Canceled;
                if (entry->m_State == State::Canceled || entry->m_State == State::Failed)
                    m_Entries.erase(entry->m_Key);
            }
        }

        void Run(std::stop_token stop) noexcept
        {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            std::unique_lock lock(m_Mutex);
            for (;;)
            {
                m_Condition.wait(lock, [&] { return stop.stop_requested() || !m_Work.empty(); });
                if (stop.stop_requested())
                    return;
                auto entry = m_Work.front().lock();
                m_Work.pop_front();
                if (!entry || entry->m_State != State::Queued)
                    continue;
                entry->m_State = State::Compiling;
                lock.unlock();
                Compile(entry, {"region-async", 0});
                lock.lock();
            }
        }

        void Compile(const std::shared_ptr<Entry>& entry, D3D12PipelineCreationContext context) noexcept
        {
            context.m_Library = m_Library.get();
            Pipeline pipeline;
            std::exception_ptr failure;
            try
            {
                pipeline = std::visit([&](const auto& key) -> Pipeline {
                    using Key = std::decay_t<decltype(key)>;
                    if constexpr (std::is_same_v<Key, D3D12MeshPipelineKey>)
                        return std::make_unique<D3D12MeshPipeline>(m_Device.Get(), key, context);
                    else if constexpr (std::is_same_v<Key, ShadowPipelineKey>)
                        return std::make_unique<D3D12ShadowPipeline>(m_Device.Get(), key.m_Format,
                            key.m_bSkinned, key.m_bDoubleSided, key.m_Coverage, key.m_bCameraDepth, context);
                    else
                        return std::make_unique<D3D12TonemapPipeline>(m_Device.Get(), key, context);
                }, entry->m_Key);
            }
            catch (...) { failure = std::current_exception(); }

            {
                std::lock_guard lock(m_Mutex);
                entry->m_Error = failure;
                entry->m_Pipeline = std::move(pipeline);
                entry->m_State = failure ? State::Failed : State::Ready;
                if (failure && !entry->m_Leases)
                    m_Entries.erase(entry->m_Key);
            }
            m_Condition.notify_all();
        }

        ComPtr<ID3D12Device> m_Device;
        std::mutex m_Mutex;
        std::condition_variable m_Condition;
        std::unordered_map<ScenePipelineKey, std::shared_ptr<Entry>, ScenePipelineKeyHash> m_Entries;
        std::unordered_map<std::uint64_t, Request> m_Requests;
        std::deque<std::weak_ptr<Entry>> m_Work;
        std::jthread m_Worker;
    };

    D3D12CommandList::D3D12CommandList(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> commandQueue,
        std::shared_ptr<D3D12PipelineLibrary> library)
        : m_Device(device)
        , m_CommandQueue(std::move(commandQueue))
        , m_FrameResources(device, FrameResourceCount)
        , m_ScenePipelines(std::make_shared<ScenePipelineCache>(*device, std::move(library)))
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
        InvalidateDrawState();
        m_SurfacePipelineBinds = 0;
        static const bool cacheDrawBindings =
            GetEnvironmentVariableW(L"ANT_RHI_DISABLE_DRAW_BINDINGS", nullptr, 0) == 0;
        m_DrawBindings.Begin(cacheDrawBindings);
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
        m_CompletedBeforeAcquire = completedFenceValue;
        m_AcquireWaitFence = fenceToWait;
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
        m_CurrentVirtualShadowAtlas = nullptr;
        m_LocalShadowAtlas = nullptr;
        m_RadianceHistory = nullptr;
        m_CurrentLightingBuffers = {};
        m_SwapChainStates.clear();
        m_BufferStates.clear();
        m_CurrentRenderViewport = {};
        m_bCurrentDepthEnabled = false;
        m_bCurrentCameraDepth = false;
        m_bPrepassedDepth = false;
        m_MeshTransformState.Reset();
        InvalidateMaterialTables();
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
        if (desc.m_Resource == nullptr || desc.m_After == ResourceAccess::Unknown)
        {
            throw std::runtime_error("D3D12 transition requires a resource and matching source and target access");
        }
        if (auto* texture = CheckedResource<D3D12Texture>(desc.m_Resource); texture != nullptr)
        {
            const auto usage = texture->GetDesc().m_Usage;
            if (texture->GetOwnerQueue() != m_CommandQueue.get() ||
                (desc.m_After == ResourceAccess::RenderTarget && !HasTextureUsage(usage, TextureUsage::RenderTarget)) ||
                (desc.m_After == ResourceAccess::DepthWrite && !HasTextureUsage(usage, TextureUsage::DepthStencil)) ||
                (desc.m_After == ResourceAccess::ShaderResource && !HasTextureUsage(usage, TextureUsage::ShaderResource)) ||
                desc.m_After == ResourceAccess::VertexOrIndexBuffer ||
                (desc.m_After == ResourceAccess::UnorderedAccess && !HasTextureUsage(usage, TextureUsage::UnorderedAccess)) ||
                desc.m_After == ResourceAccess::Present || desc.m_After == ResourceAccess::IndirectArgument)
            {
                throw std::runtime_error("D3D12 texture transition is incompatible with resource usage or queue");
            }
            const auto first = desc.m_TextureRange.m_FirstMip;
            const auto count = GetMipRangeCount(desc.m_TextureRange, texture->GetDesc().m_MipLevels);
            if (!count)
                throw std::invalid_argument("D3D12 texture transition has an invalid mip range");
            for (auto mip = first; mip < first + count; ++mip)
            {
                const auto state = texture->GetMipAccessState(mip);
                if (desc.m_Before != ResourceAccess::Unknown && desc.m_Before != state->m_Access)
                    throw std::invalid_argument("D3D12 texture transition source does not match the selected mip");
                if (state->m_RecordingOwner && state->m_RecordingOwner != this)
                    throw std::runtime_error("D3D12 texture mip is already in another unsubmitted recording");
            }
            m_ReferencedResources.push_back(texture->GetResourceRef());
            const auto after = ToD3D12ResourceState(desc.m_After);
            for (auto mip = first; mip < first + count; ++mip)
            {
                const auto state = texture->GetMipAccessState(mip);
                ClaimAccess(state);
                if (state->m_Native != after)
                {
                    auto barrier = MakeTransitionBarrier(texture->GetResource(), state->m_Native, after);
                    if (texture->GetDesc().m_MipLevels > 1)
                        barrier.Transition.Subresource = mip;
                    m_CommandList->ResourceBarrier(1, &barrier);
                    state->m_Native = after;
                }
                state->m_Access = desc.m_After;
            }
            return;
        }
        if (auto* buffer = CheckedResource<D3D12Buffer>(desc.m_Resource); buffer != nullptr)
        {
            if (desc.m_TextureRange.m_FirstMip || desc.m_TextureRange.m_MipCount ||
                (desc.m_Before != ResourceAccess::Unknown && desc.m_Before != buffer->GetCurrentAccess()))
                throw std::invalid_argument("D3D12 buffer transition source or resource range is invalid");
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
            (usage == BufferUsage::HostRead && after != ResourceAccess::CopyDest) ||
            (after == ResourceAccess::VertexOrIndexBuffer && GetDefaultBufferAccess(usage) != after) ||
            (after == ResourceAccess::ShaderResource && usage != BufferUsage::Uniform && usage != BufferUsage::Storage) ||
            (after == ResourceAccess::CopyDest && usage == BufferUsage::Uniform) ||
            (after == ResourceAccess::UnorderedAccess && usage != BufferUsage::Storage) ||
            (after == ResourceAccess::IndirectArgument && usage != BufferUsage::Storage) ||
            (after != ResourceAccess::VertexOrIndexBuffer && after != ResourceAccess::ShaderResource &&
             after != ResourceAccess::CopySource && after != ResourceAccess::CopyDest &&
             after != ResourceAccess::UnorderedAccess && after != ResourceAccess::IndirectArgument))
        {
            throw std::runtime_error("D3D12 buffer transition is incompatible with resource usage or queue");
        }
        ClaimAccess(buffer.GetAccessState());
        m_ReferencedResources.push_back(buffer.GetNativeResourceRef());
        if (usage != BufferUsage::Uniform && usage != BufferUsage::HostRead)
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
        m_bCurrentCameraDepth = false;
        m_bPrepassedDepth = false;
        m_bSurfaceTargets = false;
        m_CurrentRenderTargetWidth = d3d12SwapChain.GetWidth();
        m_CurrentRenderTargetHeight = d3d12SwapChain.GetHeight();
        InvalidateDrawState();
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
        InvalidateMaterialTables();
        m_CurrentMaterialBinding = {};
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_bRenderPassActive = true;
        m_CurrentVirtualShadowAtlas = nullptr;
        m_LocalShadowAtlas = nullptr;
        m_RadianceHistory = nullptr;
        m_CurrentLightingBuffers = {};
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

        const bool surfaces = std::ranges::any_of(desc.m_SurfaceTargets, [](auto* p) { return p != nullptr; });
        std::array<D3D12_CPU_DESCRIPTOR_HANDLE, 5> views{rtv};
        if (surfaces)
        {
            if (!color || !depth || color->GetFormat() != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                depthFormat != DXGI_FORMAT_D32_FLOAT || !desc.m_bGraphManaged ||
                !desc.m_DepthAttachment.m_bPrepassedDepth || desc.m_DepthLoad != AttachmentLoadOp::Load)
                throw std::invalid_argument("D3D12 surface pass requires HDR with prepassed D32 depth");
            for (std::size_t i = 0; i < desc.m_SurfaceTargets.size(); ++i)
            {
                auto* attachment = desc.m_SurfaceTargets[i];
                if (!attachment || std::ranges::count(desc.m_SurfaceTargets, attachment) != 1)
                    throw std::invalid_argument("D3D12 missing or duplicate surface attachment");
                auto& image = CastTexture(*attachment);
                validateAttachment(image, ResourceAccess::RenderTarget);
                if (image.GetWidth() != color->GetWidth() || image.GetHeight() != color->GetHeight() ||
                    image.GetFormat() != DXGI_FORMAT_R32G32B32A32_FLOAT)
                    throw std::invalid_argument("D3D12 incompatible surface attachment");
                views[i+1] = image.GetRenderTargetView();
            }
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

        m_bSurfaceTargets = surfaces;
        if (surfaces)
            for (auto* surface : desc.m_SurfaceTargets)
                trackAttachment(CastTexture(*surface), ResourceAccess::RenderTarget);
        const auto& target = color != nullptr ? *color : *depth;
        m_CurrentTextureRenderTarget = color;
        m_CurrentDepthTarget = depth;
        m_CurrentRenderTargetFormat = color != nullptr ? color->GetFormat() : DXGI_FORMAT_UNKNOWN;
        m_CurrentDepthStencilFormat = depthFormat;
        m_bCurrentDepthEnabled = dsv.ptr != 0;
        m_bCurrentCameraDepth = color == nullptr && desc.m_DepthAttachment.m_bCameraDepth;
        m_bPrepassedDepth = color && depth && desc.m_DepthLoad == RHI::AttachmentLoadOp::Load &&
            desc.m_DepthAttachment.m_bPrepassedDepth;
        m_CurrentRenderTargetWidth = target.GetWidth();
        m_CurrentRenderTargetHeight = target.GetHeight();
        InvalidateDrawState();
        m_CurrentRenderViewport = ResolveTextureRenderViewport(target, desc.m_Viewport);
        InvalidateMaterialTables();
        m_CurrentMaterialBinding = {};
        m_CurrentShadowMap = nullptr;
        m_CurrentEnvironmentMap = nullptr;
        m_CurrentVirtualShadowAtlas = nullptr;
        m_LocalShadowAtlas = nullptr;
        m_RadianceHistory = nullptr;
        m_CurrentLightingBuffers = {};
        m_ColorStore = desc.m_ColorStore;
        m_DepthStore = desc.m_DepthStore;
        ResetGraphicsBindings();
        m_bGraphManaged = desc.m_bGraphManaged;
        m_bRenderPassActive = true;
        m_CommandList->OMSetRenderTargets(surfaces ? 5u : rtv.ptr != 0 ? 1u : 0u, rtv.ptr ? views.data() : nullptr,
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
        m_CurrentVirtualShadowAtlas = nullptr;
        m_LocalShadowAtlas = nullptr;
        m_RadianceHistory = nullptr;
        m_CurrentLightingBuffers = {};
        InvalidateMaterialTables();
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
        for (std::size_t index = 0; index < binding.m_VirtualTextures.size(); ++index)
        {
            const auto& slot = binding.m_VirtualTextures[index];
            if (!slot.m_Atlas && !slot.m_PageTable && !slot.m_Feedback)
                continue;
            auto* table = const_cast<D3D12Buffer*>(CheckedResource<const D3D12Buffer>(slot.m_PageTable));
            auto* feedback = CheckedResource<D3D12Buffer>(slot.m_Feedback);
            static constexpr std::array flags{MaterialBindingFlags::HasAlbedoTexture,
                MaterialBindingFlags::HasNormalTexture, MaterialBindingFlags::HasOrmTexture};
            const auto validBuffer = [&](const D3D12Buffer* native, ResourceAccess access) {
                return native && native->GetOwnerQueue() == m_CommandQueue.get() &&
                    native->GetDesc().m_Usage == BufferUsage::Storage &&
                    native->GetDesc().m_SizeInBytes % 4 == 0 &&
                    native->GetDesc().m_SizeInBytes / 4 <= std::numeric_limits<UINT>::max() &&
                    native->GetCurrentAccess() == access;
            };
            if (!slot.m_Atlas || !validBuffer(table, ResourceAccess::ShaderResource) ||
                (!m_bCurrentCameraDepth && !validBuffer(feedback, ResourceAccess::UnorderedAccess)) ||
                !HasMaterialBindingFlag(binding.m_Flags, flags[index]))
                throw std::invalid_argument("D3D12 virtual texture requires a mip tail, page table and feedback");
            if (!m_bCurrentCameraDepth)
            {
                const auto words = feedback->GetDesc().m_SizeInBytes / 4;
                if (slot.m_FeedbackFirstWord % (D3D12_RAW_UAV_SRV_BYTE_ALIGNMENT / 4) ||
                    (!slot.m_FeedbackWordCount && slot.m_FeedbackFirstWord) ||
                    std::uint64_t(slot.m_FeedbackFirstWord) + slot.m_FeedbackWordCount > words)
                    throw std::invalid_argument("Invalid D3D12 virtual feedback subview");
            }
            const auto& nativeView = CastShaderResourceView(*slot.m_Atlas);
            const auto& atlas = CastTexture(nativeView.GetTexture());
            if (atlas.GetOwnerQueue() != m_CommandQueue.get() ||
                atlas.GetCurrentAccess() != ResourceAccess::ShaderResource || atlas.GetDesc().m_MipLevels != 1)
                throw std::invalid_argument("D3D12 virtual texture atlas requires shader-resource access on this queue");
            if (!m_bCurrentCameraDepth)
                TransitionBuffer(*feedback, ResourceAccess::UnorderedAccess);
            TransitionBuffer(*table, ResourceAccess::ShaderResource);
        }
        m_CurrentMaterialBinding = binding;
    }

    void D3D12CommandList::SetShadowMap(const Ant::RHI::IRHIShaderResourceView* view)
    {
        InvalidateMaterialTables();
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
        InvalidateMaterialTables();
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

    void D3D12CommandList::SetSceneLightingBinding(const Ant::RHI::SceneLightingBinding& binding)
    {
        InvalidateMaterialTables();
        using namespace Ant::RHI;
        ValidateGraphicsPipeline(GraphicsPipeline::Surface);
        const std::array buffers{binding.m_DiffuseProbes, binding.m_VirtualShadowPages, binding.m_LocalLights, binding.m_ScreenOcclusion};
        for (std::size_t index = 0; index < buffers.size(); ++index)
        {
            m_CurrentLightingBuffers[index] = nullptr;
            if (!buffers[index])
                continue;
            auto* native = CheckedResource<D3D12Buffer>(buffers[index]);
            const bool localLights = index == 2;
            if (!native || native->GetOwnerQueue() != m_CommandQueue.get() ||
                native->GetDesc().m_Usage != BufferUsage::Storage ||
                (native->GetCurrentAccess() != ResourceAccess::ShaderResource &&
                    !(localLights && !m_bGraphManaged && native->GetCurrentAccess() == ResourceAccess::Unknown)) ||
                native->GetDesc().m_SizeInBytes % 4 != 0 ||
                native->GetDesc().m_SizeInBytes / 4 > std::numeric_limits<UINT>::max() ||
                !CanConsumeUpload(native->GetUploadDependency()))
                throw std::runtime_error("D3D12 lighting requires shader-readable raw buffers on this queue");
            if (localLights)
                TransitionBuffer(*native, ResourceAccess::ShaderResource);
            else
            {
                ClaimAccess(native->GetAccessState());
                m_ReferencedResources.push_back(native->GetNativeResourceRef());
            }
            m_CurrentLightingBuffers[index] = native;
        }
        m_CurrentVirtualShadowAtlas = nullptr;
        m_LocalShadowAtlas = nullptr;
        m_RadianceHistory = nullptr;
        const auto bindView = [&](const IRHIShaderResourceView* view, Format format) -> const D3D12ShaderResourceView* {
            if (!view) return nullptr;
            const auto& native = CastShaderResourceView(*view);
            const auto& texture = CastTexture(native.GetTexture());
            if (texture.GetOwnerQueue() != m_CommandQueue.get() || texture.GetDesc().m_Format != format ||
                texture.GetCurrentAccess() != ResourceAccess::ShaderResource)
                throw std::runtime_error("D3D12 lighting image requires the declared format and shader access on this queue");
            TrackSampledTexture(native);
            return &native;
        };
        m_LocalShadowAtlas = bindView(binding.m_LocalShadowAtlas, Format::D32Float);
        m_RadianceHistory = bindView(binding.m_RadianceHistory, Format::R16G16B16A16Float);
        if (binding.m_VirtualShadowAtlas)
        {
            const auto& native = CastShaderResourceView(*binding.m_VirtualShadowAtlas);
            const auto& texture = CastTexture(native.GetTexture());
            if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
                texture.GetDesc().m_Format != Format::D32Float ||
                texture.GetCurrentAccess() != ResourceAccess::ShaderResource)
                throw std::runtime_error("D3D12 virtual shadow atlas requires shader-readable D32Float on this queue");
            TrackSampledTexture(native);
            m_CurrentVirtualShadowAtlas = &native;
        }
    }

    void D3D12CommandList::BeginDepthTile(const Ant::RHI::ViewportDesc& viewport)
    {
        using namespace Ant::RHI;
        ValidateGraphicsPipeline(GraphicsPipeline::DepthOnly);
        if (!m_CurrentDepthTarget || m_CurrentDepthTarget->GetDesc().m_Format != Format::D32Float ||
            !std::isfinite(viewport.m_X) || !std::isfinite(viewport.m_Y) ||
            !std::isfinite(viewport.m_Width) || !std::isfinite(viewport.m_Height) ||
            viewport.m_X < 0 || viewport.m_Y < 0 || viewport.m_Width < 1 || viewport.m_Height < 1 ||
            viewport.m_X + viewport.m_Width > static_cast<float>(m_CurrentRenderTargetWidth) ||
            viewport.m_Y + viewport.m_Height > static_cast<float>(m_CurrentRenderTargetHeight) ||
            std::floor(viewport.m_X) != viewport.m_X || std::floor(viewport.m_Y) != viewport.m_Y ||
            std::floor(viewport.m_Width) != viewport.m_Width || std::floor(viewport.m_Height) != viewport.m_Height ||
            viewport.m_MinDepth != 0 || viewport.m_MaxDepth != 1)
            throw std::invalid_argument("D3D12 depth tiles require a pixel-aligned rectangle inside a D32Float target");
        const D3D12_RECT rect{static_cast<LONG>(viewport.m_X), static_cast<LONG>(viewport.m_Y),
            static_cast<LONG>(viewport.m_X + viewport.m_Width),
            static_cast<LONG>(viewport.m_Y + viewport.m_Height)};
        InvalidateDrawState();
        m_CurrentRenderViewport = viewport;
        m_CommandList->ClearDepthStencilView(m_CurrentDepthTarget->GetDepthStencilView(),
            D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 1, &rect);
    }

    void D3D12CommandList::OnSuccessfulSubmit(std::function<void()> callback)
    {
        if (m_bOpen && callback)
            AddSubmitCallback([callback = std::move(callback)](std::uint64_t fence) {
                if (fence != 0 && fence != UnfencedSubmission)
                    callback();
            });
    }

    bool D3D12CommandList::SupportsOrderedAttachmentReuse(const Ant::RHI::IRHICommandQueue& queue) const noexcept
    {
        // Execute validates the owner queue before every submission.
        return m_bOpen && m_CommandQueue.get() == &queue;
    }

    void D3D12CommandList::OnSubmitFence(std::function<void(std::uint64_t)> callback)
    {
        if (!m_bOpen)
            throw std::logic_error("D3D12 submit callback requires an open command list");
        if (callback)
            AddSubmitCallback([callback = std::move(callback)](std::uint64_t fence) {
                callback(fence == UnfencedSubmission ? 0 : fence);
            });
    }

    D3D12PipelineCreationContext D3D12CommandList::DrawPipelineCreation() const noexcept
    {
        return {"draw", m_bCaptureTimings ? m_TimingSlots[m_TimingSlotIndex].m_FrameNumber : 0};
    }

    std::pair<D3D12MeshPipeline*, bool> D3D12CommandList::GetMeshPipeline(
        const D3D12MeshPipelineKey& key, D3D12PipelineCreationContext context)
    {
        const auto [pipeline, created] = m_ScenePipelines->Get(key, context);
        return {std::get<std::unique_ptr<D3D12MeshPipeline>>(*pipeline).get(), created};
    }

    std::pair<D3D12ShadowPipeline*, bool> D3D12CommandList::GetShadowPipeline(DXGI_FORMAT format,
        bool skinned, bool doubleSided, ShadowCoverage coverage, bool cameraDepth, D3D12PipelineCreationContext context)
    {
        const auto [pipeline, created] = m_ScenePipelines->Get(
            ShadowPipelineKey{format, skinned, doubleSided, coverage, cameraDepth}, context);
        return {std::get<std::unique_ptr<D3D12ShadowPipeline>>(*pipeline).get(), created};
    }

    std::pair<D3D12TonemapPipeline*, bool> D3D12CommandList::GetTonemapPipeline(
        DXGI_FORMAT format, D3D12PipelineCreationContext context)
    {
        const auto [pipeline, created] = m_ScenePipelines->Get(format, context);
        return {std::get<std::unique_ptr<D3D12TonemapPipeline>>(*pipeline).get(), created};
    }

    bool D3D12CommandList::SupportsMeshPipelinePrecache() const noexcept
    {
        static const bool enabled = GetEnvironmentVariableW(L"ANT_RHI_DISABLE_SCENE_PIPELINE_PRECACHE", nullptr, 0) == 0;
        return enabled;
    }

    bool D3D12CommandList::PrecacheMeshPipeline(const RHI::MeshPipelinePrecacheDesc& desc)
    {
        const auto key = PrecacheKey(desc);
        if (!key) return false;
        const bool created = m_ScenePipelines->Get(*key, {"precache", 0}).second;
        if (CanUseSurfaceTargets(desc))
        {
            auto surface = std::get<D3D12MeshPipelineKey>(*key);
            surface.m_bSurfaceTargets = true;
            m_ScenePipelines->Get(surface, {"precache", 0});
            m_ScenePipelines->Get(ResolveKey(), {"precache", 0});
        }
        return created;
    }

    bool D3D12CommandList::PrecacheTonemapPipeline(RHI::Format format)
    {
        const auto color = ToDxgiFormat(format);
        return color != DXGI_FORMAT_UNKNOWN && GetTonemapPipeline(color, {"precache", 0}).second;
    }

    bool D3D12CommandList::SupportsAsyncMeshPipelinePrecache() const noexcept
    {
        static const bool enabled = GetEnvironmentVariableW(L"ANT_RHI_DISABLE_REGION_PIPELINE_PRECACHE", nullptr, 0) == 0;
        return enabled;
    }

    void D3D12CommandList::BeginAsyncMeshPipelinePrecache() noexcept
    {
        ++m_ScenePipelines->m_Frame;
    }

    static std::vector<ScenePipelineKey> NativePrecacheKeys(
        std::span<const RHI::MeshPipelinePrecacheDesc> descs,RHI::Format tonemap,
        std::vector<std::size_t>* principal=nullptr)
    {
        std::vector<ScenePipelineKey> keys;
        keys.reserve(descs.size() + 1);
        const auto add = [&](ScenePipelineKey key,bool requested=false) {
            if (std::ranges::find(keys, key) != keys.end()) return;
            if (principal && requested) principal->push_back(keys.size());
            keys.push_back(key);
        };
        for (const auto& desc : descs)
        {
            auto key = PrecacheKey(desc);
            if (!key) continue;
            add(*key,true);
            if (CanUseSurfaceTargets(desc))
            {
                auto surface = std::get<D3D12MeshPipelineKey>(*key);
                surface.m_bSurfaceTargets = true;
                add(surface);
                add(ResolveKey());
            }
        }
        if (const auto output = ToDxgiFormat(tonemap); output != DXGI_FORMAT_UNKNOWN)
            add(output,true);
        return keys;
    }

    static unsigned PrecacheWorkerCount()
    {
        const auto processors=std::thread::hardware_concurrency();
        unsigned workers=std::clamp(processors/2,1u,8u);
        wchar_t overrideCount[3]{};
        if(GetEnvironmentVariableW(L"ANT_RHI_PRECACHE_WORKERS",overrideCount,3)==1 &&
            overrideCount[0]>=L'1' && overrideCount[0]<=L'8')
            workers=unsigned(overrideCount[0]-L'0');
        return workers;
    }

    std::size_t D3D12CommandList::PrecacheMeshPipelineBatch(
        std::span<const RHI::MeshPipelinePrecacheDesc> descs, RHI::Format tonemap)
    {
        const auto workers=PrecacheWorkerCount();
        if(workers<2 || descs.size()<2)
            return IRHICommandList::PrecacheMeshPipelineBatch(descs,tonemap);
        std::vector<std::size_t> principal;
        const auto keys=NativePrecacheKeys(descs,tonemap,&principal);
        return m_ScenePipelines->CompileBatch(keys,principal,workers);
    }

    std::future<std::size_t> D3D12CommandList::BeginMeshPipelineBatch(
        std::span<const RHI::MeshPipelinePrecacheDesc> descs, RHI::Format tonemap)
    {
        const auto workers=PrecacheWorkerCount();
        if(workers<2 || descs.size()<2 || GetEnvironmentVariableW(L"ANT_RHI_SERIAL_STARTUP",nullptr,0))
            return {};
        // Detach all data from the command list before graph preparation.
        // Only this device's pipeline cache is shared with the worker.
        std::vector<std::size_t> principal;
        auto keys=NativePrecacheKeys(descs,tonemap,&principal);
        if(keys.empty()) return {};
        try
        {
            return std::async(std::launch::async,
                [cache=m_ScenePipelines,keys=std::move(keys),principal=std::move(principal),workers] {
                    return cache->CompileBatch(keys,principal,workers);
                });
        }
        catch(const std::system_error&) { return {}; }
    }

    std::size_t D3D12CommandList::ScenePipelineCache::CompileBatch(std::span<const ScenePipelineKey> keys,
        std::span<const std::size_t> principal,unsigned workers)
    {
        if(keys.empty()) return 0;
        std::vector<std::uint8_t> created(keys.size());
        std::atomic_size_t cursor{0};
        const auto compile=[&]{
            for(;;)
            {
                const auto i=cursor.fetch_add(1,std::memory_order_relaxed);
                if(i>=keys.size()) break;
                created[i]=Get(keys[i],{"precache",0}).second?1:0;
            }
        };
        const auto count=std::min<std::size_t>(workers,keys.size());
        std::vector<std::future<void>> pending;
        pending.reserve(count-1);
        for(std::size_t i=1;i<count;++i)
            pending.push_back(std::async(std::launch::async|std::launch::deferred,compile));
        compile();
        for(auto& task:pending) task.get();
        ANT_LOG(LogD3D12RegionPipelines,Display,"Scene PSO batch keys={} workers={}",keys.size(),count);
        return static_cast<std::size_t>(std::ranges::count_if(principal,[&](auto i){return created[i]!=0;}));
    }

    bool D3D12CommandList::PrecacheMeshPipelinesAsync(std::uint64_t request,
        std::span<const RHI::MeshPipelinePrecacheDesc> descs, RHI::Format tonemap)
    {
        const auto keys=NativePrecacheKeys(descs,tonemap);
        return m_ScenePipelines->Warm(request, keys);
    }

    void D3D12CommandList::EndAsyncMeshPipelinePrecache() noexcept
    {
        m_ScenePipelines->EndFrame();
    }

    void D3D12CommandList::DrawSurfaceLighting(const std::array<const RHI::IRHIShaderResourceView*, 5>& inputs,
        std::span<const RHI::SurfaceMaterial> materials, const RHI::MeshUniformData& uniforms)
    {
        InvalidateDrawState();
        ValidateGraphicsPipeline(RHI::GraphicsPipeline::Surface);
        if (m_bCurrentDepthEnabled || m_bSurfaceTargets || !m_CurrentFrameContext ||
            m_CurrentRenderTargetFormat != DXGI_FORMAT_R16G16B16A16_FLOAT ||
            materials.empty() || materials.size() > RHI::MaxSurfaceMaterials)
            throw std::logic_error("D3D12 lighting resolve requires a material table and one HDR color target");
        const auto tables = BuildMaterialTable(false, true);
        const auto& descriptors = tables.m_Resources;
        for (UINT i = 0; i < inputs.size(); ++i)
        {
            if (!inputs[i]) throw std::invalid_argument("Missing D3D12 surface input");
            const auto& native = CastShaderResourceView(*inputs[i]);
            const auto& texture = CastTexture(native.GetTexture());
            if (texture.GetOwnerQueue() != m_CommandQueue.get() ||
                texture.GetCurrentAccess() != RHI::ResourceAccess::ShaderResource ||
                texture.GetFormat() != (i == 0 ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT) ||
                texture.GetWidth() != m_CurrentRenderTargetWidth || texture.GetHeight() != m_CurrentRenderTargetHeight)
                throw std::invalid_argument("D3D12 surface input format, extent or state mismatch");
            TrackSampledTexture(native);
            m_Device->CopyDescriptorsSimple(1, descriptors.CpuAt(i), native.GetCpuDescriptor(),
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        auto& allocator = m_CurrentFrameContext->GetTransientUniformAllocator();
        const auto materialBuffer = allocator.Upload(m_Device, materials.data(), materials.size_bytes(),
            RHI::RecordingUploadKind::Programmable);
        auto resolveUniforms = uniforms;
        resolveUniforms.m_Primitive.m_BoundsOrigin[3] = static_cast<float>(materials.size());
        const auto bindings = UploadMeshUniformData(m_Device, allocator, resolveUniforms, nullptr, true);
        BindDrawHeaps(descriptors.m_Heap, nullptr);
        const auto* pipeline = GetMeshPipeline(ResolveKey(), DrawPipelineCreation()).first;
        pipeline->Resolve(*m_CommandList.Get(), m_CurrentRenderViewport, bindings,
            tables.m_Lighting, descriptors.m_Gpu, materialBuffer);
        InvalidateDrawState();
    }

    void D3D12CommandList::DrawTonemap(const Ant::RHI::IRHIShaderResourceView& view,
                                       const std::array<float, 4>& constants)
    {
        InvalidateDrawState();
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
        const auto* pipeline = GetTonemapPipeline(m_CurrentRenderTargetFormat, DrawPipelineCreation()).first;
        pipeline->Draw(*m_CommandList.Get(), m_CurrentRenderViewport, descriptors.m_Gpu, constants);
    }

    void D3D12CommandList::CopyBuffer(
        Ant::RHI::IRHIBuffer& source, std::uint64_t sourceOffset,
        Ant::RHI::IRHIBuffer& destination, std::uint64_t destinationOffset, std::uint64_t size)
    {
        using Ant::RHI::ResourceAccess;
        auto* src = CheckedResource<D3D12Buffer>(&source);
        auto* dst = CheckedResource<D3D12Buffer>(&destination);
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

    void D3D12CommandList::UploadBufferRange(Ant::RHI::IRHIBuffer& destination,
        std::uint64_t offset, std::span<const std::byte> bytes)
    {
        using namespace Ant::RHI;
        auto* native = CheckedResource<D3D12Buffer>(&destination);
        if (!m_bOpen || m_bRenderPassActive || !native || destination.GetCurrentAccess() != ResourceAccess::CopyDest ||
            destination.GetDesc().m_Usage == BufferUsage::HostRead || bytes.empty() ||
            offset > destination.GetDesc().m_SizeInBytes || bytes.size() > destination.GetDesc().m_SizeInBytes - offset)
            throw std::invalid_argument("D3D12 buffer upload requires a valid default-heap copy destination range");
        TransitionBuffer(*native, ResourceAccess::CopyDest);
        auto& allocator = m_CurrentFrameContext->GetTransferUploadAllocator();
        while (!bytes.empty())
        {
            const auto count = std::min(allocator.TransferCapacity(16), bytes.size());
            const auto region = allocator.UploadRegion(m_Device, RecordingUploadKind::BufferTransfer, bytes.first(count), 16);
            m_CommandList->CopyBufferRegion(native->GetNativeResource(), offset,
                region.m_Buffer, region.m_Offset, count);
            offset += count;
            bytes = bytes.subspan(count);
        }
    }

    void D3D12CommandList::UploadTextureRegion(Ant::RHI::IRHITexture& destination,
        std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t height,
        std::uint32_t pitch, std::span<const std::byte> bytes)
    {
        using namespace Ant::RHI;
        auto* native = CheckedResource<D3D12Texture>(&destination);
        const auto& desc = destination.GetDesc();
        const auto info = GetFormatInfo(desc.m_Format);
        if (!m_bOpen || m_bRenderPassActive || !native || native->GetOwnerQueue() != m_CommandQueue.get() ||
            destination.GetCurrentAccess() != ResourceAccess::CopyDest || desc.m_MipLevels != 1 ||
            info.m_bIsDepthStencil || info.m_BytesPerPixel == 0 || width == 0 || height == 0 ||
            x >= desc.m_Width || width > desc.m_Width - x || y >= desc.m_Height ||
            height > desc.m_Height - y || pitch < width * info.m_BytesPerPixel ||
            static_cast<std::uint64_t>(pitch) * height != bytes.size())
            throw std::invalid_argument("D3D12 texture upload requires a valid color copy destination region");

        ClaimAccess(native->GetAccessState());
        m_ReferencedResources.push_back(native->GetResourceRef());
        const auto rowSize = width * info.m_BytesPerPixel;
        const auto paddedPitch = (rowSize + D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u) &
            ~(D3D12_TEXTURE_DATA_PITCH_ALIGNMENT - 1u);
        auto& allocator = m_CurrentFrameContext->GetTransferUploadAllocator();
        if (paddedPitch > allocator.GetPageBytes())
            throw std::invalid_argument("D3D12 texture upload row exceeds the transient page size");
        for (std::uint32_t firstRow = 0; firstRow < height;)
        {
            const auto capacity = allocator.TransferCapacity(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, paddedPitch);
            const auto rows = std::min(static_cast<std::uint32_t>(capacity), height - firstRow);
            const auto region = allocator.UploadTextureRows(m_Device,
                bytes.subspan(static_cast<std::size_t>(firstRow) * pitch, static_cast<std::size_t>(rows) * pitch),
                rowSize, pitch, paddedPitch);
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = region.m_Buffer;
            source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            source.PlacedFootprint.Offset = region.m_Offset;
            source.PlacedFootprint.Footprint = {
                native->GetResource()->GetDesc().Format, width, rows, 1, paddedPitch};
            D3D12_TEXTURE_COPY_LOCATION dest{};
            dest.pResource = native->GetResource();
            dest.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            m_CommandList->CopyTextureRegion(&dest, x, y + firstRow, 0, &source, nullptr);
            firstRow += rows;
        }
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
        IdentifyPipelineRoot(*signature.Get(), *serialized.Get());

        const auto shader = Ant::Render::LoadBuiltinShaderBytecode(
            Ant::Render::BuiltinShader::FillUint32Compute, SupportsShaderModel6(m_Device));
        D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = signature.Get();
        pipeline.CS = {shader.data(), shader.size()};
        auto context = DrawPipelineCreation();
        context.m_Library = m_ScenePipelines->m_Library.get();
        ThrowIfFailed(CreateComputePipelineTimed(*m_Device, pipeline, m_BufferFillPipeline, "BufferFill", context),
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
        auto* storage = CheckedResource<D3D12Buffer>(desc.m_StorageBuffer);
        if (!m_bOpen || m_bRenderPassActive || storage == nullptr || !IsComputeDispatchValid(desc))
        {
            throw std::runtime_error("D3D12 compute requires recording outside a render pass and valid bindings and groups");
        }
        TransitionBuffer(*storage, ResourceAccess::UnorderedAccess);
        if (m_BufferFillPipeline == nullptr)
        {
            InitBufferFillPipeline();
        }
        InvalidateDrawState();
        m_CommandList->SetPipelineState(m_BufferFillPipeline.Get());
        m_CommandList->SetComputeRootSignature(m_BufferFillRootSignature.Get());
        m_CommandList->SetComputeRoot32BitConstants(
            0, static_cast<UINT>(desc.m_Constants.size()), desc.m_Constants.data(), 0);
        m_CommandList->SetComputeRootUnorderedAccessView(1, storage->GetNativeResource()->GetGPUVirtualAddress());
        m_CommandList->Dispatch(desc.m_GroupCountX, desc.m_GroupCountY, desc.m_GroupCountZ);
    }

    void D3D12CommandList::UnorderedAccessBarrier(Ant::RHI::IRHIBuffer& buffer)
    {
        auto* storage = CheckedResource<D3D12Buffer>(&buffer);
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
        const auto* native = CheckedResource<const D3D12Buffer>(&buffer);
        if (native == nullptr || native->GetOwnerQueue() != m_CommandQueue.get() ||
            native->GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
        {
            throw std::invalid_argument("D3D12 graphics input requires vertex or index access on this queue");
        }
    }

    void D3D12CommandList::DrawMesh(const Ant::RHI::DrawMeshDesc& desc)
    {
        DrawMeshInternal(desc, nullptr, 0, 0);
    }

    void D3D12CommandList::DrawMeshIndexedIndirect(const Ant::RHI::DrawMeshDesc& desc,
        Ant::RHI::IRHIBuffer& arguments, std::uint64_t offset, std::uint32_t count)
    {
        using namespace Ant::RHI;
        auto* native = CheckedResource<D3D12Buffer>(&arguments);
        if (!native || count == 0 || offset % 4 != 0 ||
            arguments.GetDesc().m_Usage != BufferUsage::Storage ||
            arguments.GetCurrentAccess() != ResourceAccess::IndirectArgument ||
            offset > arguments.GetDesc().m_SizeInBytes ||
            static_cast<std::uint64_t>(count) * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS) >
                arguments.GetDesc().m_SizeInBytes - offset ||
            desc.m_SkinPalette != nullptr || desc.m_Instances != nullptr || desc.m_InstanceCount != 1)
            throw std::invalid_argument("D3D12 indirect mesh draw requires rigid geometry and valid GPU arguments");
        DrawMeshInternal(desc, native, offset, count);
    }

    D3D12CommandList::DescriptorIdentity D3D12CommandList::MaterialKey() const
    {
        // SetMaterialBinding has checked the native types, resource access and
        // shared sampler. Use the retained resources, not temporary wrapper addresses.
        DescriptorIdentity key{};
        const auto& binding = m_CurrentMaterialBinding;
        const std::array slots{binding.m_BaseColor, binding.m_Normal, binding.m_Orm};
        for (std::size_t i = 0; i < slots.size(); ++i)
        {
            const auto& slot = slots[i];
            if (!slot.m_View) continue;
            key.m_Resources[i] = static_cast<const D3D12Texture&>(slot.m_View->GetTexture()).GetResource();
            const auto& sampler = slot.m_Sampler->GetDesc();
            key.m_Sampler = {static_cast<unsigned>(sampler.m_Filter),
                static_cast<unsigned>(sampler.m_AddressU), static_cast<unsigned>(sampler.m_AddressV)};
            const auto& pages = binding.m_VirtualTextures[i];
            if (!pages.m_Atlas) continue;
            key.m_Resources[3 + 3*i] = static_cast<const D3D12Texture&>(pages.m_Atlas->GetTexture()).GetResource();
            key.m_Resources[4 + 3*i] = static_cast<const D3D12Buffer*>(pages.m_PageTable)->GetNativeResource();
            if (!m_bCurrentCameraDepth && pages.m_Feedback)
            {
                key.m_Resources[5 + 3*i] = static_cast<const D3D12Buffer*>(pages.m_Feedback)->GetNativeResource();
                key.m_FeedbackRanges[i] = (std::uint64_t(pages.m_FeedbackFirstWord) << 32) | pages.m_FeedbackWordCount;
            }
        }
        return key;
    }

    void D3D12CommandList::WriteLightingTable(const D3D12FrameDescriptorRange& table)
    {
        if (m_CurrentShadowMap != nullptr)
        {
            TrackSampledTexture(*m_CurrentShadowMap);
            m_Device->CopyDescriptorsSimple(1, table.CpuAt(0), m_CurrentShadowMap->GetCpuDescriptor(),
                                             D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        else
        {
            WriteNullTexture(*m_Device, DXGI_FORMAT_R32_FLOAT, table.CpuAt(0));
        }
        if (m_CurrentEnvironmentMap)
        {
            TrackSampledTexture(*m_CurrentEnvironmentMap);
            m_Device->CopyDescriptorsSimple(1, table.CpuAt(1), m_CurrentEnvironmentMap->GetCpuDescriptor(),
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        else
        {
            WriteNullTexture(*m_Device, DXGI_FORMAT_R8G8B8A8_UNORM, table.CpuAt(1));
        }
        constexpr std::array lightingBufferSlots{2u, 3u, 5u, 6u};
        for (std::uint32_t index = 0; index < m_CurrentLightingBuffers.size(); ++index)
        {
            const auto* buffer = m_CurrentLightingBuffers[index];
            D3D12_SHADER_RESOURCE_VIEW_DESC raw{};
            raw.Format = DXGI_FORMAT_R32_TYPELESS;
            raw.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            raw.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            raw.Buffer.NumElements = buffer ? static_cast<UINT>(buffer->GetDesc().m_SizeInBytes / 4) : 1u;
            raw.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
            m_Device->CreateShaderResourceView(buffer ? buffer->GetNativeResource() : nullptr,
                &raw, table.CpuAt(lightingBufferSlots[index]));
        }
        if (m_CurrentVirtualShadowAtlas)
            m_Device->CopyDescriptorsSimple(1, table.CpuAt(4), m_CurrentVirtualShadowAtlas->GetCpuDescriptor(),
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        else
            WriteNullTexture(*m_Device, DXGI_FORMAT_R32_FLOAT, table.CpuAt(4));
        if (m_LocalShadowAtlas)
            m_Device->CopyDescriptorsSimple(1, table.CpuAt(7), m_LocalShadowAtlas->GetCpuDescriptor(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        else
            WriteNullTexture(*m_Device, DXGI_FORMAT_R32_FLOAT, table.CpuAt(7));
        if (m_RadianceHistory)
            m_Device->CopyDescriptorsSimple(1, table.CpuAt(8), m_RadianceHistory->GetCpuDescriptor(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        else
            WriteNullTexture(*m_Device, DXGI_FORMAT_R16G16B16A16_FLOAT, table.CpuAt(8));
    }

    D3D12CommandList::MaterialTable D3D12CommandList::BuildMaterialTable(bool virtualTexture, bool resolve)
    {
        // The lighting descriptors are pass-wide, while each material
        // needs at most twelve slots. Both root tables must reside on the
        // same heap, including when we return to a cached material.
        auto& heap = m_CurrentFrameContext->GetShaderResourceDescriptors();
        const auto count = resolve ? 5u : virtualTexture ? 12u : 3u;
        const bool reuse = m_bGraphManaged && heap.CanAppend(m_LightingTable.m_Heap, count);
        const auto textures = heap.Allocate(m_Device, count + (reuse ? 0u : 9u));
        if (!reuse)
        {
            auto table = textures;
            table.m_Cpu = textures.CpuAt(count);
            table.m_Gpu = textures.GpuAt(count);
            WriteLightingTable(table);
            m_LightingTable = table;
        }
        if (resolve) return {textures, {}, m_LightingTable.m_Gpu};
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
        if (virtualTexture)
            for (std::uint32_t slot = 0; slot < m_CurrentMaterialBinding.m_VirtualTextures.size(); ++slot)
            {
                const auto index = 3 + 2 * slot;
                WriteVirtualTextureDescriptors(m_CurrentMaterialBinding.m_VirtualTextures[slot],
                    textures.CpuAt(index), textures.CpuAt(index + 1), textures.CpuAt(9 + slot));
            }
        const bool bTextured = sampler != nullptr;
        D3D12FrameDescriptorRange samplerRange;
        if (bTextured)
        {
            samplerRange = m_CurrentFrameContext->GetSamplerDescriptors().Allocate(m_Device, 1);
            WriteMaterialSampler(*m_Device, *sampler, samplerRange.m_Cpu);
        }
        return {textures, samplerRange, m_LightingTable.m_Gpu};
    }

    void D3D12CommandList::InvalidateDrawState() const noexcept
    {
        m_DrawBindings.Invalidate();
        m_BoundSurfacePipeline = nullptr;
        m_BoundDepthPipeline = nullptr;
        m_BoundResources = nullptr;
        m_BoundSamplers = nullptr;
    }

    void D3D12CommandList::BindDrawHeaps(ID3D12DescriptorHeap* resources, ID3D12DescriptorHeap* samplers)
    {
        if (resources == m_BoundResources && samplers == m_BoundSamplers)
            return;
        m_DrawBindings.InvalidateTables();
        ID3D12DescriptorHeap* heaps[]{resources, samplers};
        m_CommandList->SetDescriptorHeaps(samplers ? 2u : 1u, heaps);
        m_BoundResources = resources;
        m_BoundSamplers = samplers;
    }

    D3D12CommandList::MaterialTable D3D12CommandList::BuildDepthTable(bool virtualTexture)
    {
        const auto& material = m_CurrentMaterialBinding;
        const auto& view = CastShaderResourceView(*material.m_BaseColor.m_View);
        TrackSampledTexture(view);
        const bool writeFeedback = virtualTexture && !m_bCurrentCameraDepth;
        const auto texture = m_CurrentFrameContext->GetShaderResourceDescriptors().Allocate(
            m_Device, virtualTexture ? (writeFeedback ? 4 : 3) : 1);
        const auto sampler = m_CurrentFrameContext->GetSamplerDescriptors().Allocate(m_Device, 1);
        m_Device->CopyDescriptorsSimple(1, texture.m_Cpu, view.GetCpuDescriptor(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (virtualTexture)
            WriteVirtualTextureDescriptors(material.m_VirtualTextures.front(),
                texture.CpuAt(1), texture.CpuAt(2), writeFeedback ? texture.CpuAt(3) : D3D12_CPU_DESCRIPTOR_HANDLE{});
        WriteMaterialSampler(*m_Device, material.m_BaseColor.m_Sampler->GetDesc(), sampler.m_Cpu);
        return {texture, sampler};
    }

    D3D12CommandList::MaterialTable D3D12CommandList::ResolveTable(bool depth, bool virtualTexture)
    {
        // Attachment layout and camera-depth feedback policy are fixed for one pass.
        const auto build = [&] { return depth ? BuildDepthTable(virtualTexture) : BuildMaterialTable(virtualTexture); };
        if (!m_bGraphManaged) return build();
        const auto key = MaterialKey();
        if (const auto found = m_MaterialTables.find(key); found != m_MaterialTables.end())
            return found->second;
        const auto tables = build();
        m_MaterialTables.emplace(key, tables);
        return tables;
    }

    void D3D12CommandList::DrawMeshInternal(const Ant::RHI::DrawMeshDesc& desc,
        D3D12Buffer* indirect, std::uint64_t indirectOffset, std::uint32_t indirectCount)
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

        auto* vertexBuffer = CheckedResource<D3D12Buffer>(desc.m_VertexBuffer);
        auto* indexBuffer = CheckedResource<D3D12Buffer>(desc.m_IndexBuffer);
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
        if (indirect)
        {
            TransitionBuffer(*indirect, Ant::RHI::ResourceAccess::IndirectArgument);
            if (!m_MeshIndirectSignature)
            {
                D3D12_INDIRECT_ARGUMENT_DESC argument{};
                argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
                const D3D12_COMMAND_SIGNATURE_DESC signature{
                    sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), 1, &argument, 0};
                ThrowIfFailed(m_Device->CreateCommandSignature(&signature, nullptr,
                    IID_PPV_ARGS(&m_MeshIndirectSignature)), "Create indexed mesh indirect signature");
            }
        }

        const Ant::RHI::MeshUniformData& uniformData = m_MeshTransformState.GetForDraw();
        if (m_CurrentFrameContext == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh called without an active frame context");
        }
        const bool skinned = desc.m_SkinPalette != nullptr;
        if (!RHI::ValidMeshInstances(desc) || (desc.m_Instances &&
            (m_CurrentRenderTargetFormat == DXGI_FORMAT_UNKNOWN || m_CurrentMaterialBinding.m_bThinGlass ||
             desc.m_VertexStrideInBytes != sizeof(Ant::Render::PackedStaticMeshVertex))))
            throw std::invalid_argument("instancing requires a rigid, opaque surface and valid instance count");
        if (skinned && desc.m_VertexStrideInBytes != sizeof(Ant::Render::PackedSkinnedMeshVertex))
            throw std::runtime_error("D3D12 skin palette requires the skinned vertex layout");
        auto& allocator = m_CurrentFrameContext->GetTransientUniformAllocator();
        const auto skinAddress = skinned
            ? allocator.Upload(m_Device, desc.m_SkinPalette, sizeof(*desc.m_SkinPalette), RHI::RecordingUploadKind::SkinPalette) : 0;

        static const bool cachePipeline = GetEnvironmentVariableW(L"ANT_RHI_DISABLE_MESH_STATE_CACHE", nullptr, 0) == 0;
        if (m_CurrentRenderTargetFormat == DXGI_FORMAT_UNKNOWN)
        {
            m_BoundSurfacePipeline = nullptr;
            const auto& material = m_CurrentMaterialBinding;
            const auto coverage = MeshShadowCoverage(!(material.m_AlphaCutoff < 0.0f),
                material.m_BaseColor.m_View != nullptr, material.m_VirtualTextures.front().m_Atlas != nullptr);
            const auto* pipeline = m_BoundDepthPipeline;
            if (!cachePipeline || !pipeline || !pipeline->Matches(m_CurrentDepthStencilFormat, skinned,
                    material.m_bDoubleSided, coverage, m_bCurrentCameraDepth))
                pipeline = GetShadowPipeline(m_CurrentDepthStencilFormat, skinned, material.m_bDoubleSided,
                    coverage, m_bCurrentCameraDepth, DrawPipelineCreation()).first;
            D3D12_GPU_DESCRIPTOR_HANDLE alphaTexture{};
            D3D12_GPU_DESCRIPTOR_HANDLE alphaSampler{};
            if (coverage == ShadowCoverage::Textured || coverage == ShadowCoverage::VirtualTextured)
            {
                if (desc.m_VertexStrideInBytes < offsetof(Ant::Render::PackedStaticMeshVertex, m_UV) + sizeof(float) * 2)
                    throw std::invalid_argument("Textured shadow coverage requires packed position and UV");
                const auto tables = ResolveTable(true, coverage == ShadowCoverage::VirtualTextured);
                BindDrawHeaps(tables.m_Resources.m_Heap, tables.m_Samplers.m_Heap);
                alphaTexture = tables.m_Resources.m_Gpu;
                alphaSampler = tables.m_Samplers.m_Gpu;
            }
            auto uniformBindings = UploadMeshUniformData(m_Device, allocator, uniformData, &material, false);
            uniformBindings.m_SkinConstantBuffer = skinAddress;
            pipeline->Draw(*m_CommandList.Get(), m_CurrentRenderViewport, desc,
                uniformBindings, *vertexBuffer, *indexBuffer, alphaTexture, alphaSampler,
                indirect ? m_MeshIndirectSignature.Get() : nullptr,
                indirect ? indirect->GetNativeResource() : nullptr, indirectOffset, indirectCount,
                !cachePipeline || m_BoundDepthPipeline != pipeline, m_DrawBindings);
            m_BoundDepthPipeline = pipeline;
            return;
        }

        auto uniformBindings = UploadMeshUniformData(m_Device, allocator, uniformData, &m_CurrentMaterialBinding);
        uniformBindings.m_SkinConstantBuffer = skinAddress;
        if (desc.m_Instances)
            uniformBindings.m_SkinConstantBuffer = allocator.Upload(m_Device, desc.m_Instances,
                sizeof(*desc.m_Instances), RHI::RecordingUploadKind::Primitive);
        const bool virtualTexture = std::ranges::any_of(m_CurrentMaterialBinding.m_VirtualTextures,
            [](const auto& binding) { return binding.m_Atlas != nullptr; });
        // Descriptor contents are invariant for a set of native resources and a
        // sampler inside one graph pass. Constants and PSO selection remain per draw.
        // The first use claims and retains the native resources until the frame fence.
        m_BoundDepthPipeline = nullptr;
        const auto tables = ResolveTable(false, virtualTexture);
        const auto& textures = tables.m_Resources;
        const auto& samplerRange = tables.m_Samplers;
        const bool bTextured = samplerRange.m_Heap != nullptr;
        BindDrawHeaps(textures.m_Heap, samplerRange.m_Heap);

        auto pipelineKey = MeshPipelineKey(m_CurrentRenderTargetFormat, m_CurrentDepthStencilFormat,
            m_bCurrentDepthEnabled, skinned, bTextured, virtualTexture,
            m_CurrentMaterialBinding.m_bDoubleSided, m_CurrentMaterialBinding.m_bThinGlass,
            !(m_CurrentMaterialBinding.m_AlphaCutoff < 0.0f), RHI::RequiresExtendedSurface(m_CurrentMaterialBinding),
            m_bPrepassedDepth);
        pipelineKey.m_bSurfaceTargets = m_bSurfaceTargets;
        if (desc.m_Instances) pipelineKey.m_VertexLayout = D3D12MeshVertexLayout::PackedInstancedMesh;
        if (uniformData.m_Primitive.m_Flags & RHI::CountSurfaceFragments)
        {
            pipelineKey.m_bCountFragments=true;
            pipelineKey.m_bDepthEnabled=pipelineKey.m_bDepthWriteEnabled=false;
        }
        const auto* pipeline = m_BoundSurfacePipeline;
        if (!cachePipeline || !pipeline || !pipeline->Matches(pipelineKey))
            pipeline = GetMeshPipeline(pipelineKey, DrawPipelineCreation()).first;
        const bool bindPipeline = !cachePipeline || m_BoundSurfacePipeline != pipeline;
        pipeline->DrawMesh(
            m_CommandList.Get(),
            m_CurrentRenderViewport,
            desc,
            uniformBindings,
            m_CurrentMaterialBinding,
            *vertexBuffer,
            *indexBuffer,
            textures.GpuAt(0),
            tables.m_Lighting,
            samplerRange.m_Gpu, indirect ? m_MeshIndirectSignature.Get() : nullptr,
            indirect ? indirect->GetNativeResource() : nullptr, indirectOffset, indirectCount, bindPipeline, m_DrawBindings);
        m_BoundSurfacePipeline = pipeline;
        m_SurfacePipelineBinds += bindPipeline ? 1u : 0u;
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
        m_FrameResources.PrimePeers(m_Device, *m_CurrentFrameContext);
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
        m_ReferencedPipelineObjects.clear();
        RunSubmitCallbacks(0);
        m_SubmissionState.Abandon();
    }

    ID3D12GraphicsCommandList* D3D12CommandList::GetNativeCommandList() const noexcept
    {
        InvalidateDrawState();
        return m_CommandList.Get();
    }

    RHI::RecordingResourceUsage D3D12CommandList::GetRecordingResourceUsage() const noexcept
    {
        if (!m_CurrentFrameContext) return {};
        const auto constants = m_CurrentFrameContext->GetTransientUniformAllocator().GetUsage();
        const auto transfers = m_CurrentFrameContext->GetTransferUploadAllocator().GetUsage();
        const auto& resources = m_CurrentFrameContext->GetShaderResourceDescriptors();
        const auto& samplers = m_CurrentFrameContext->GetSamplerDescriptors();
        return {constants.m_CopiedBytes + transfers.m_CopiedBytes, constants.m_ReservedBytes + transfers.m_ReservedBytes,
            resources.GetUsedCount(), resources.GetCapacity(), samplers.GetUsedCount(), samplers.GetCapacity(),
            m_SurfacePipelineBinds, constants, transfers, m_CompletedBeforeAcquire, m_AcquireWaitFence,
            m_DrawBindings.Writes(), m_DrawBindings.Reuses()};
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
            m_ReferencedPipelineObjects,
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
        // Every state in this recording was retained on transition or first use.
        if (!m_BufferStates.try_emplace(
                buffer.GetNativeResource(),
                buffer.GetDesc().m_Usage == Ant::RHI::BufferUsage::Vertex
                    ? D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER : D3D12_RESOURCE_STATE_INDEX_BUFFER).second)
            return;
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
        if (texture.GetOwnerQueue() != m_CommandQueue.get() || texture.GetCurrentAccess() != RHI::ResourceAccess::ShaderResource)
            throw std::runtime_error("D3D12 default texture view requires every mip in shader resource access on this queue");
        for (std::uint32_t mip = 0; mip < texture.GetDesc().m_MipLevels; ++mip)
            ClaimAccess(texture.GetMipAccessState(mip));
        ComPtr<ID3D12Resource> resource = texture.GetResourceRef();
        if (resource == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh attempted to reference a null texture resource");
        }
        m_ReferencedResources.push_back(std::move(resource));
    }

    void D3D12CommandList::WriteVirtualTextureDescriptors(const Ant::RHI::VirtualTextureBinding& binding,
        D3D12_CPU_DESCRIPTOR_HANDLE atlasHandle, D3D12_CPU_DESCRIPTOR_HANDLE tableHandle,
        D3D12_CPU_DESCRIPTOR_HANDLE feedbackHandle)
    {
        if (binding.m_Atlas)
        {
            const auto& view = CastShaderResourceView(*binding.m_Atlas);
            TrackSampledTexture(view);
            m_Device->CopyDescriptorsSimple(1, atlasHandle, view.GetCpuDescriptor(),
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        }
        else
            WriteNullTexture(*m_Device, DXGI_FORMAT_R8G8B8A8_UNORM, atlasHandle);
        const auto* table = static_cast<const D3D12Buffer*>(binding.m_PageTable);
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R32_TYPELESS;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.NumElements = table ? static_cast<UINT>(table->GetDesc().m_SizeInBytes / 4) : 1u;
        srv.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
        m_Device->CreateShaderResourceView(table ? table->GetNativeResource() : nullptr, &srv, tableHandle);
        if (!feedbackHandle.ptr)
            return;
        const auto* feedback = static_cast<const D3D12Buffer*>(binding.m_Feedback);
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_R32_TYPELESS;
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        uav.Buffer.FirstElement = feedback ? binding.m_FeedbackFirstWord : 0;
        uav.Buffer.NumElements = !feedback ? 1u : binding.m_FeedbackWordCount ?
            binding.m_FeedbackWordCount : static_cast<UINT>(feedback->GetDesc().m_SizeInBytes / 4);
        uav.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
        m_Device->CreateUnorderedAccessView(feedback ? feedback->GetNativeResource() : nullptr,
            nullptr, &uav, feedbackHandle);
    }

    D3D12Buffer& D3D12CommandList::TrackProgrammableBuffer(RHI::IRHIBuffer& buffer, RHI::ResourceAccess access)
    {
        auto* native = CheckedResource<D3D12Buffer>(&buffer);
        if (!native || native->GetOwnerQueue() != m_CommandQueue.get() || buffer.GetCurrentAccess() != access)
            throw std::invalid_argument("Programmable binding requires a D3D12 buffer in the requested state on this queue");
        // A retained logical access persists across lists. Reestablish native state after buffer decay.
        TransitionBuffer(*native, access);
        return *native;
    }

    void D3D12CommandList::TrackProgrammableBindings(const RHI::IRHIPipeline& pipeline,
        std::span<const RHI::ShaderBinding> bindings)
    {
        for (const auto& reflected : pipeline.GetBindings())
        {
            const auto& binding = FindShaderBinding(bindings, reflected.m_Name);
            const auto access = GetBindingAccess(reflected.m_Kind);
            if (binding.m_Buffer)
                TrackProgrammableBuffer(*binding.m_Buffer, access);
            if (binding.m_Texture)
            {
                auto& texture = CastTexture(*binding.m_Texture);
                if (texture.GetOwnerQueue() != m_CommandQueue.get())
                    throw std::invalid_argument("Programmable texture binding belongs to another queue");
                const auto count = RHI::GetMipRangeCount(binding.m_TextureRange, texture.GetDesc().m_MipLevels);
                for (std::uint32_t mip = 0; mip < count; ++mip)
                    ClaimAccess(texture.GetMipAccessState(binding.m_TextureRange.m_FirstMip + mip));
                m_ReferencedResources.push_back(texture.GetResourceRef());
            }
            if (binding.m_Sampler)
                CastSampler(*binding.m_Sampler);
        }
    }

    void D3D12CommandList::Dispatch(const RHI::ProgrammableDispatchDesc& desc)
    {
        InvalidateDrawState();
        if (!m_bOpen || m_bRenderPassActive || !m_CurrentFrameContext)
            throw std::logic_error("Programmable compute requires recording outside a raster pass");
        const auto* pipeline = dynamic_cast<const D3D12ProgrammablePipeline*>(desc.m_Pipeline);
        if (!pipeline || pipeline->GetDevice() != m_Device)
            throw std::invalid_argument("Programmable compute pipeline belongs to another device");
        RHI::ValidateDispatch(desc);
        TrackProgrammableBindings(*pipeline, desc.m_Bindings);
        pipeline->Retain(m_ReferencedPipelineObjects, false, false);
        pipeline->Bind(*m_CommandList.Get(), desc.m_Bindings, m_CurrentFrameContext->GetShaderResourceDescriptors(),
            m_CurrentFrameContext->GetSamplerDescriptors(), m_CurrentFrameContext->GetTransientUniformAllocator());
        m_CommandList->Dispatch(desc.m_GroupCountX, desc.m_GroupCountY, desc.m_GroupCountZ);
    }

    void D3D12CommandList::DrawProgrammable(const RHI::ProgrammableDrawDesc& desc)
    {
        InvalidateDrawState();
        if (!m_bOpen || !m_bRenderPassActive || !m_CurrentFrameContext)
            throw std::logic_error("Programmable raster requires an active render pass");
        const auto* pipeline = dynamic_cast<const D3D12ProgrammablePipeline*>(desc.m_Pipeline);
        if (!pipeline || pipeline->GetDevice() != m_Device || pipeline->GetColorFormat() != m_CurrentRenderTargetFormat ||
            pipeline->GetDepthFormat() != m_CurrentDepthStencilFormat ||
            (pipeline->GetMinimumVertexStride() && (!desc.m_VertexBuffer ||
              desc.m_VertexStrideInBytes < pipeline->GetMinimumVertexStride())))
            throw std::invalid_argument("Programmable raster pipeline attachment or input layout is incompatible with this pass");
        RHI::ValidateDraw(desc);
        TrackProgrammableBindings(*pipeline, desc.m_Bindings);
        auto trackDraw = [&](RHI::IRHIBuffer* buffer) -> D3D12Buffer*
        {
            if (!buffer) return nullptr;
            auto* native = CheckedResource<D3D12Buffer>(buffer);
            if (!native) throw std::invalid_argument("Programmable draw buffer belongs to another backend");
            TrackDrawResource(*native);
            return native;
        };
        const auto* vertices = trackDraw(desc.m_VertexBuffer);
        const auto* indices = trackDraw(desc.m_IndexBuffer);
        ID3D12Resource* arguments = desc.m_IndirectArguments ?
            TrackProgrammableBuffer(*desc.m_IndirectArguments, RHI::ResourceAccess::IndirectArgument).GetNativeResource() : nullptr;
        ID3D12Resource* countBuffer = desc.m_IndirectCountBuffer ?
            TrackProgrammableBuffer(*desc.m_IndirectCountBuffer, RHI::ResourceAccess::IndirectArgument).GetNativeResource() : nullptr;
        pipeline->Retain(m_ReferencedPipelineObjects, arguments != nullptr, indices != nullptr);
        pipeline->Bind(*m_CommandList.Get(), desc.m_Bindings, m_CurrentFrameContext->GetShaderResourceDescriptors(),
            m_CurrentFrameContext->GetSamplerDescriptors(), m_CurrentFrameContext->GetTransientUniformAllocator());

        const auto& vp = m_CurrentRenderViewport;
        const D3D12_VIEWPORT viewport{vp.m_X, vp.m_Y, vp.m_Width, vp.m_Height, vp.m_MinDepth, vp.m_MaxDepth};
        const D3D12_RECT scissor{static_cast<LONG>(vp.m_X), static_cast<LONG>(vp.m_Y),
            static_cast<LONG>(vp.m_X + vp.m_Width), static_cast<LONG>(vp.m_Y + vp.m_Height)};
        m_CommandList->RSSetViewports(1, &viewport);
        m_CommandList->RSSetScissorRects(1, &scissor);
        m_CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        if (vertices)
        {
            const D3D12_VERTEX_BUFFER_VIEW view{vertices->GetNativeResource()->GetGPUVirtualAddress(),
                static_cast<UINT>(vertices->GetDesc().m_SizeInBytes), desc.m_VertexStrideInBytes};
            m_CommandList->IASetVertexBuffers(0, 1, &view);
        }
        else
            m_CommandList->IASetVertexBuffers(0, 1, nullptr);
        if (indices)
        {
            const D3D12_INDEX_BUFFER_VIEW view{indices->GetNativeResource()->GetGPUVirtualAddress(),
                static_cast<UINT>(indices->GetDesc().m_SizeInBytes), DXGI_FORMAT_R32_UINT};
            m_CommandList->IASetIndexBuffer(&view);
        }
        else
            m_CommandList->IASetIndexBuffer(nullptr);
        if (arguments)
            m_CommandList->ExecuteIndirect(pipeline->GetDrawSignature(indices != nullptr), desc.m_MaxIndirectCount,
                arguments, desc.m_IndirectOffset, countBuffer, desc.m_IndirectCountOffset);
        else if (indices)
            m_CommandList->DrawIndexedInstanced(desc.m_IndexCount, 1, desc.m_StartIndex, desc.m_BaseVertex, 0);
        else
            m_CommandList->DrawInstanced(desc.m_VertexCount, 1, 0, 0);
    }

    void D3D12CommandList::UnorderedAccessBarrier(RHI::IRHITexture& resource)
    {
        if (!m_bOpen || m_bRenderPassActive)
            throw std::logic_error("Texture UAV barriers require recording outside a raster pass");
        auto& texture = CastTexture(resource);
        if (texture.GetOwnerQueue() != m_CommandQueue.get())
            throw std::invalid_argument("Texture UAV barrier belongs to another queue");
        bool hasUav = false;
        for (std::uint32_t mip = 0; mip < texture.GetDesc().m_MipLevels; ++mip)
        {
            const auto state = texture.GetMipAccessState(mip);
            if (state->m_Access != RHI::ResourceAccess::UnorderedAccess) continue;
            ClaimAccess(state);
            hasUav = true;
        }
        if (!hasUav) throw std::invalid_argument("Texture has no mips in UAV access");
        m_ReferencedResources.push_back(texture.GetResourceRef());
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = texture.GetResource();
        m_CommandList->ResourceBarrier(1, &barrier);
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

    bool D3D12CommandQueue::WaitForSubmittedFence(std::uint64_t fenceValue)
    {
        if (fenceValue == UnfencedSubmission || fenceValue > GetLastSubmittedFenceValue())
            return false;

        WaitForFenceValue(fenceValue);
        return GetCompletedFenceValue() >= fenceValue;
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

    std::uint64_t D3D12CommandQueue::TrySubmitUpload(
        ID3D12Resource& destination, std::uint64_t size, std::uint64_t alignment,
        const D3D12UploadPages::Record& record)
    {
        std::lock_guard lock(m_Mutex);
        if (m_bSignalFailed)
            throw std::runtime_error("D3D12 queue is unavailable after a signal failure");
        m_Fence.ValidateCanSignal();
        return m_UploadPages.Submit(*m_CommandQueue.Get(), m_Fence, destination, size, alignment, record, false);
    }

    void D3D12CommandQueue::WaitForIdle()
    {
        std::unique_lock lock(m_Mutex);
        const auto value = m_Fence.Signal(m_CommandQueue.Get());
        m_Fence.WaitForValue(value);
        m_bUnfencedWorkDrained = m_bSignalFailed;
        RetireCompletedResources();
        const auto dispatched = m_ResourceReleases.Stats().m_Dispatched;
        lock.unlock();
        m_ResourceReleases.WaitFor(dispatched);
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

    void D3D12CommandQueue::DeferredDeleteResource(ComPtr<ID3D12Resource> resource)
    {
        std::lock_guard lock(m_Mutex);
        const auto fence = m_Fence.GetLastSignaledValue();
        if (fence <= m_Fence.GetCompletedValue()) return;
        try
        {
            // Keep the caller's strong reference until insertion succeeds.
            m_ResourceReleases.Enqueue(resource, fence);
        }
        catch (const std::bad_alloc&)
        {
            WaitForFenceValue(fence);
        }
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
        m_ResourceReleases.Retire(completed);
        m_UploadPages.Retire(completed);
    }

    std::size_t D3D12CommandQueue::GetPendingDeletionCount() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_DeferredDeletionQueue.GetPendingObjectCount() + m_ResourceReleases.PendingCount();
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
