#pragma once
#include "ActorHandle.h"
#include "ForwardLightUniformData.h"
#include "ProjectRenderSettings.h"

#include "Window.h"
#include "Misc/Result.h"
#include "RHI.h"
#include "RenderFrame.h"
#include "RenderCpuTrace.h"
#include "RenderCamera.h"
#include "LevelSequence.h"
#include "RenderGraphResource.h"
#include "RenderGraphTransientPool.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Render
{
    struct SceneSyncStats;
    struct SceneTransformPreview;
    struct SceneLightPreview;
    class SceneRenderer;
    class DiffuseGIPreviewCache;
    struct SceneRenderStats;
    class RenderGraphBuilder;
    struct RenderGraphRasterPassDesc;
    class StaticMeshRenderResource;
}

namespace Ant::Scene
{
    class World;
}

namespace Ant::Asset
{
    class IRenderAssetResolver;
    struct ScenePipelineInputs;
    class StaticMeshAsset;
    class TextureAsset;
}

namespace Ant::DebugUI
{
    class DebugUISystem;
    struct DebugUIFrameContext;
}

namespace Ant::Render
{
    enum class FirstLightFrameStage
    {
        SyncWorld,
        ViewportAllocation,
        GraphExecution,
        Submit,
    };

    [[nodiscard]] std::optional<FirstLightFrameStage> ParseFirstLightFrameStage(
        std::string_view token) noexcept;
    [[nodiscard]] std::string_view GetFirstLightFrameStageToken(
        FirstLightFrameStage stage) noexcept;

    enum class RenderTimingStage : std::size_t
    {
        PrepareSurface,
        SyncWorld,
        AcquireCommands,
        ExecuteGraph,
        QueryVideoMemory,
        Submit,
        Present,
        Count,
    };

    struct RenderTimingSpan
    {
        double m_OffsetMilliseconds = 0;
        double m_Milliseconds = -1;
    };

    struct RenderCpuTimeline
    {
        std::chrono::steady_clock::time_point m_RenderStart;
        std::chrono::steady_clock::time_point m_PresentReturn;
        std::array<RenderTimingSpan, static_cast<std::size_t>(RenderTimingStage::Count)> m_Phases;
        std::vector<RenderCpuEvent> m_Events;
        std::uint32_t m_RenderWidth = 0;
        std::uint32_t m_RenderHeight = 0;
    };

    struct RenderFrameTiming
    {
        double m_SyncMilliseconds = 0;
        double m_CullMilliseconds = 0;
        double m_PacketMilliseconds = 0;
        double m_GraphCompileMilliseconds = 0;
        double m_RecordMilliseconds = 0;
        double m_SubmitMilliseconds = 0;
        double m_PresentMilliseconds = 0;
        double m_WaitMilliseconds = 0;
        double m_RenderToSubmitMilliseconds = 0;
        double m_VideoMemoryQueryMilliseconds = 0;
        std::uint64_t m_SubmittedFenceValue = 0;
        Ant::RHI::VideoMemoryUsage m_RecordedVideoMemory;
        Ant::RHI::ResourceReleaseStats m_ResourceReleases;
        RHI::RecordingResourceUsage m_RecordingResources;
        RenderGraphTransientUsage m_TransientResources;
        std::vector<Ant::RHI::GpuFrameTiming> m_GPU;
        std::optional<RenderCpuTimeline> m_CPUTimeline;
    };

    struct RenderDrawCounts
    {
        std::uint64_t m_Surface = 0;
        std::uint64_t m_Shadow = 0;
        std::uint64_t m_Composite = 0;

        friend bool operator==(const RenderDrawCounts&, const RenderDrawCounts&) = default;
    };

    struct RenderFrameResult
    {
        Ant::Status m_Status = Ant::Status::Success();
        std::uint64_t m_FrameNumber = 0;
        std::uint32_t m_SubmittedDraws = 0;
        std::uint32_t m_ExecutedPasses = 0;
        bool m_bPresented = false;
        RenderFrameTiming m_Timing;
        RenderDrawCounts m_DrawCounts;
        std::optional<std::chrono::steady_clock::time_point> m_PresentReturn;
    };

    class IRenderFrameSource
    {
    public:
        virtual ~IRenderFrameSource() = default;
        [[nodiscard]] virtual RenderFrameResult RenderFrame() = 0;
    };

    struct RenderSmokeSummary
    {
        std::uint64_t m_Frames = 0;
        std::uint64_t m_Presented = 0;
        std::uint64_t m_Draws = 0;
        std::uint64_t m_Passes = 0;
        RenderDrawCounts m_DrawCounts;
    };

    class RenderSmokeTracker final
    {
    public:
        [[nodiscard]] Ant::Status Tick(IRenderFrameSource& renderer,
            RenderFrameResult* resultOut = nullptr);
        [[nodiscard]] Ant::Status Validate(
            std::uint64_t expectedFrames,
            std::uint64_t expectedPresented,
            std::uint64_t expectedDraws,
            std::uint64_t expectedPasses,
            std::optional<RenderDrawCounts> expectedDrawCounts = std::nullopt);
        void Fail(Ant::Status status);
        [[nodiscard]] const Ant::Status& GetStatus() const noexcept;
        [[nodiscard]] const RenderSmokeSummary& GetSummary() const noexcept;

    private:
        Ant::Status m_Status = Ant::Status::Success();
        RenderSmokeSummary m_Summary;
    };

    class FirstLightRenderSurfaceState final
    {
    public:
        void RequestResize(std::uint32_t width, std::uint32_t height) noexcept;
        [[nodiscard]] bool PrepareFrame(Ant::RHI::IRHISwapChain& swapChain);
        [[nodiscard]] bool IsSuspended() const noexcept;
        [[nodiscard]] bool HasPendingResize() const noexcept { return m_bHasPendingResize; }
        [[nodiscard]] std::uint64_t GetSuspendedFrameCount() const noexcept;
        [[nodiscard]] std::uint64_t GetAppliedResizeCount() const noexcept;
        void Reset() noexcept;

    private:
        std::uint32_t m_PendingWidth = 0;
        std::uint32_t m_PendingHeight = 0;
        bool m_bHasPendingResize = false;
        bool m_bSuspended = false;
        std::uint64_t m_SuspendedFrameCount = 0;
        std::uint64_t m_AppliedResizeCount = 0;
    };

    struct FirstLightRendererDesc
    {
        bool m_bEnableDebugLayer = true;
        bool m_bRequireRHIValidation = false;
        bool m_bEnableVSync = true;
        bool m_bCaptureFrameReport = false;
        // A bounded command only consumes the final diagnostic. Interactive
        // clients that inspect every frame leave this at zero.
        std::uint64_t m_ReportFromFrame = 0;
        Ant::RHI::RHIBackendType m_Backend = Ant::RHI::RHIBackendType::Default;
        const Ant::Scene::World* m_World = nullptr;
        const Ant::Asset::IRenderAssetResolver* m_AssetManager = nullptr;
        Ant::DebugUI::DebugUISystem* m_DebugUI = nullptr;
        std::string m_DebugUIIniFilename;
        Ant::RHI::ClearColor m_ClearColor = Ant::RHI::ClearColor(0.02f, 0.04f, 0.08f, 1.0f);
        std::function<Ant::Status(FirstLightFrameStage)> m_FrameStageHook;
        bool m_bCaptureFrameTiming = false;
        std::function<void(std::uint64_t, Ant::RHI::IRHISwapChain&)> m_BeforePresent;
        ProjectRenderSettings m_RenderSettings;
        std::filesystem::path m_ProjectShaderRoot;
        bool m_bDrawProjectOverlays = true;
        std::function<Ant::Status(const std::filesystem::path&, const std::filesystem::path&)> m_BuildProjectShaders;
        std::uint32_t m_MaxWindowFrameLatency = 0;
        bool m_bAllowWindowedTearing = false;
        // Resolve pass timestamps on normal logged runs without building a CPU event trace.
        bool m_bCaptureGpuDurations = false;
        bool m_bReuseProgramPipelines = false;
        std::filesystem::path m_PipelineLibraryDirectory;
        bool m_bEditorAssetPreview = false;
        bool m_bShareEditorResources = true;
        bool m_bSharePlayGeometry = false;
        bool m_bWarmVirtualPreviews = false;
        // The first editor frame can be covered by a modal or use a
        // texture inspector, so no 3D viewport is required for batching.
        bool m_bBatchEditorPipelines = false;
    };

    struct EditorViewportCaptureSource
    {
        Ant::RHI::IRHITexture* m_Texture = nullptr;
        std::uint64_t m_Frame = 0;
        std::string_view m_FrameReport;
    };

    class FirstLightRenderer final : public IRenderFrameSource
    {
    public:
        FirstLightRenderer();
        ~FirstLightRenderer();

        bool Init(Ant::Application::IWindow& window, const FirstLightRendererDesc& desc);
        [[nodiscard]] RenderFrameResult RenderFrame() override;
        [[nodiscard]] std::uint32_t GetActiveWindowFrameLatency() const noexcept;
        [[nodiscard]] Ant::RHI::PresentTearingStatus GetPresentTearingStatus() const noexcept;
        [[nodiscard]] Ant::RHI::FrameOpportunity WaitForFrameOpportunity(std::uint32_t timeoutMilliseconds) noexcept;
        void Resize(std::uint32_t width, std::uint32_t height);
        void SetScenePreview(LightingDebugView view, Ant::Scene::ActorHandle selected,
                             std::span<const Ant::Scene::ActorHandle> others={}, bool outline=false);
        // Toggle instrumentation only between frames. GPU timestamps are
        // collected asynchronously and are keyed by the submitted fence.
        void CaptureFrameTiming(bool enable) noexcept {m_Desc.m_bCaptureFrameTiming=enable;}
        void SetVSync(bool enable) noexcept {m_Desc.m_bEnableVSync=enable;}
        void ReuseStationaryEditorDepth(bool enable) noexcept {m_ReuseEditorDepth=enable;}
        void SetEditorView(const RenderCamera* camera) noexcept;
        void SuppressEditorGrid(bool suppress) noexcept { m_SuppressGrid=suppress; }
        void SetLightPreview(Ant::SharedPtr<const SceneLightPreview> preview);
        void SetTransformPreview(std::span<const SceneTransformPreview> transforms);
        // Sample a cinematic view without publishing transforms to the scene or the simulation.
        [[nodiscard]] Ant::Status SetSequenceFrame(const LevelSequence& clip,double frame,bool strict=true);
        void ClearSequenceFrame();
        void SetEditorHiddenActors(std::span<const Ant::Scene::ActorHandle> actors);
        void SetSceneWorld(const Ant::Scene::World* world,
                           const Ant::Asset::IRenderAssetResolver* resolver=nullptr) noexcept;
        // A level may stay resident while a temporary asset or play world
        // is active. Lighting, selection and simulation remain world-local.
        void SetEditorScene(const Scene::World& world, const Asset::IRenderAssetResolver& resolver,
                            bool assetPreview, bool retainLevel, bool playSession=false);
        [[nodiscard]] bool AreVirtualPreviewPipelinesReady() const noexcept
        {
            return !m_PreviewPipelinesPending;
        }
        void BeginStreamedTextureWarmup();
        [[nodiscard]] bool WarmStreamedTextures(
            std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures);
        void MarkStreamedTexturesPublished(
            std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures) noexcept;
        [[nodiscard]] bool WarmStreamedMeshes(
            std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes);
        void MarkStreamedMeshesPublished(
            std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes) noexcept;
        void EndStreamedMeshWarmup() noexcept;
        [[nodiscard]] bool SupportsAsyncRegionPipelinePrecache() const noexcept;
        [[nodiscard]] bool WarmStreamedPipelines(std::uint64_t ticket, const Ant::Asset::ScenePipelineInputs&);
        [[nodiscard]] Ant::Status ReloadProjectShaders();
        void SetSceneLighting(const SceneLightingOptions& options);
        void UpdateOverlay(std::uint32_t width, std::uint32_t height, std::uint64_t revision,
                           std::span<const std::byte> bgra);
        void SetWorldTimeSeconds(double seconds) noexcept { m_WorldTimeSeconds = seconds; }
        [[nodiscard]] VirtualRenderingStats GetVirtualRenderingStats() const;
        [[nodiscard]] std::vector<Ant::RHI::GpuFrameTiming> PollGpuTimings();
        [[nodiscard]] std::vector<Ant::RHI::GpuFrameTiming> FlushGpuTimings();
        [[nodiscard]] const SceneRenderStats* GetLastSceneRenderStats() const noexcept;
        [[nodiscard]] const SceneSyncStats* GetLastSceneSyncStats() const noexcept;
        [[nodiscard]] Ant::RHI::VideoMemoryUsage QueryVideoMemoryUsage() const noexcept;
        [[nodiscard]] bool SupportsShaderModel6() const noexcept;
        [[nodiscard]] bool SupportsHdrPostProcess() const noexcept;
        [[nodiscard]] bool HandleRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult);
        [[nodiscard]] Ant::Status Shutdown();

        [[nodiscard]] const std::string& GetAdapterName() const noexcept;
        [[nodiscard]] const std::string& GetInitializationError() const noexcept { return m_InitializationError; }
        [[nodiscard]] std::string GetDriverVersion() const;
        [[nodiscard]] const std::string& GetLastFrameReport() const noexcept { return m_LastFrameReport; }
        // Borrowed until the next RenderFrame or Shutdown. Empty until a viewport frame finishes successfully.
        [[nodiscard]] EditorViewportCaptureSource GetLastEditorViewportCaptureSource() const noexcept;
        // Between frames only. Pin the existing image rather than reading it
        // back to the CPU. Rendering continues into a fresh live target.
        [[nodiscard]] Ant::Status PinEditorReference();
        void ReleaseEditorReference() noexcept;
        [[nodiscard]] std::uint64_t GetCompletedFrameCount() const noexcept;
        [[nodiscard]] std::uint64_t GetSuspendedFrameCount() const noexcept;
        [[nodiscard]] std::uint64_t GetAppliedResizeCount() const noexcept;

    private:
        bool TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc);
        [[nodiscard]] Ant::Status InvokeFrameStageHook(FirstLightFrameStage stage) const;
        void PopulateEditorViewportImage(Ant::DebugUI::DebugUIFrameContext& context) const;
        bool EnsureEditorViewportTexture(std::uint32_t width, std::uint32_t height);
        void ResetEditorViewportTexture();
        void WarmVirtualPreviewPipelines(bool discover);
        void DeclareDemoMeshInputs(Ant::Render::RenderGraphBuilder& graph, Ant::Render::RenderGraphRasterPassDesc& pass) const;
        void DrawSceneContentForCurrentPass(Ant::RHI::IRHIGraphicsEncoder& encoder);
        void LoadProjectShaderPipelines(const std::filesystem::path& shaderDirectory);
        void AddProjectRasterPasses(RenderGraphBuilder& graph, RenderGraphTextureHandle color,
            RenderGraphSwapChainHandle swapChain) const;

        FirstLightRendererDesc m_Desc;
        std::optional<RenderCamera> m_EditorView;
        bool m_SuppressGrid=false;
        std::optional<SequenceKey> m_SequenceCamera;
        std::optional<RenderCamera> m_PreviousSequenceView;
        double m_SequenceFrame=-1;
        std::size_t m_SequenceObjects=0,m_MissingSequenceObjects=0;
        Ant::UniquePtr<Ant::RHI::IRHIDevice> m_Device;
        Ant::UniquePtr<Ant::RHI::IRHISwapChain> m_SwapChain;
        Ant::UniquePtr<Ant::RHI::IRHICommandList> m_CommandList;
        Ant::UniquePtr<RHI::IRHIPipeline> m_OverlayPipeline;
        Ant::UniquePtr<RHI::IRHITexture> m_OverlayTexture;
        std::uint64_t m_OverlayRevision = 0;
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_EditorViewportTexture;
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_EditorReference;
        std::uint64_t m_ReferenceFrame=0;
        Ant::UniquePtr<Ant::Render::SceneRenderer> m_SceneRenderer;
        Ant::UniquePtr<Ant::Render::SceneRenderer> m_SuspendedLevel;
        Ant::SharedPtr<Ant::Render::DiffuseGIPreviewCache> m_PreviewCache;
        Ant::SharedPtr<Ant::Render::DiffuseGIPreviewCache> m_PlayGeometry;
        const Ant::Asset::IRenderAssetResolver* m_LevelResolver = nullptr;
        bool m_PlayScene = false;
        std::uint64_t m_LevelSuspensions=0,m_LevelResumes=0,m_LevelEvictions=0;
        std::vector<Ant::RHI::MeshPipelinePrecacheDesc> m_PreviewPipelines;
        bool m_PreviewPipelinesPending=false;
        Ant::UniquePtr<Ant::Render::StaticMeshRenderResource> m_DemoMeshResource;
        struct ProjectRasterPipeline
        {
            std::string m_Name;
            Ant::UniquePtr<RHI::IRHIPipeline> m_Pipeline;
        };
        std::vector<ProjectRasterPipeline> m_ProjectRasterPipelines;
        std::uint64_t m_ProjectShaderManifestHash = 0;
        RenderGraphTransientPool m_TransientPool{RenderGraphTransientPool::DefaultBudgetBytes,
            RenderGraphTransientPool::DefaultEntryLimit, RenderGraphTransientMode::Committed,
            RenderGraphTransientBudgetPolicy::OrderedAttachments};
        Ant::Render::RenderFrame m_RenderFrame;
        FirstLightRenderSurfaceState m_RenderSurface;
        std::string m_AdapterName;
        std::string m_InitializationError;
        std::string m_LastFrameReport;
        std::string m_LastEditorViewportFrameReport;
        std::uint64_t m_LastEditorViewportFrame = 0;
        std::uint32_t m_EditorViewportTextureWidth = 0;
        std::uint32_t m_EditorViewportTextureHeight = 0;
        std::uint32_t m_WindowWidth = 0;
        double m_WorldTimeSeconds = 0;
        bool m_ReuseEditorDepth=false;
        std::uint32_t m_WindowHeight = 0;
        bool m_bInitialized = false;
        bool m_bSceneDrawnThisFrame = false;
    };
}
