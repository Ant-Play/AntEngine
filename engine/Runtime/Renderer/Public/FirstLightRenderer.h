#pragma once
#include "ActorHandle.h"
#include "ForwardLightUniformData.h"

#include "Window.h"
#include "Misc/Result.h"
#include "RHI.h"
#include "RenderFrame.h"
#include "RenderCamera.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Ant::Render
{
    class SceneRenderer;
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
        Ant::RHI::RHIBackendType m_Backend = Ant::RHI::RHIBackendType::Default;
        const Ant::Scene::World* m_World = nullptr;
        const Ant::Asset::IRenderAssetResolver* m_AssetManager = nullptr;
        Ant::DebugUI::DebugUISystem* m_DebugUI = nullptr;
        std::string m_DebugUIIniFilename;
        Ant::RHI::ClearColor m_ClearColor = Ant::RHI::ClearColor(0.02f, 0.04f, 0.08f, 1.0f);
        std::function<Ant::Status(FirstLightFrameStage)> m_FrameStageHook;
        bool m_bCaptureFrameTiming = false;
        std::function<void(std::uint64_t, Ant::RHI::IRHISwapChain&)> m_BeforePresent;
    };

    class FirstLightRenderer final : public IRenderFrameSource
    {
    public:
        FirstLightRenderer();
        ~FirstLightRenderer();

        bool Init(Ant::Application::IWindow& window, const FirstLightRendererDesc& desc);
        [[nodiscard]] RenderFrameResult RenderFrame() override;
        void Resize(std::uint32_t width, std::uint32_t height);
        void SetScenePreview(LightingDebugView view, Ant::Scene::ActorHandle selected) noexcept;
        void SetEditorView(const RenderCamera* camera) noexcept;
        void SetSceneWorld(const Ant::Scene::World* world) noexcept;
        void SetSceneLighting(const SceneLightingOptions& options);
        [[nodiscard]] std::vector<Ant::RHI::GpuFrameTiming> FlushGpuTimings();
        [[nodiscard]] const SceneRenderStats* GetLastSceneRenderStats() const noexcept;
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
        [[nodiscard]] std::string GetDriverVersion() const;
        [[nodiscard]] const std::string& GetLastFrameReport() const noexcept { return m_LastFrameReport; }
        [[nodiscard]] std::uint64_t GetCompletedFrameCount() const noexcept;
        [[nodiscard]] std::uint64_t GetSuspendedFrameCount() const noexcept;
        [[nodiscard]] std::uint64_t GetAppliedResizeCount() const noexcept;

    private:
        bool TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc);
        [[nodiscard]] Ant::Status InvokeFrameStageHook(FirstLightFrameStage stage) const;
        void PopulateEditorViewportImage(Ant::DebugUI::DebugUIFrameContext& context) const;
        bool EnsureEditorViewportTexture(std::uint32_t width, std::uint32_t height);
        void ResetEditorViewportTexture();
        void DeclareDemoMeshInputs(Ant::Render::RenderGraphBuilder& graph, Ant::Render::RenderGraphRasterPassDesc& pass) const;
        void DrawSceneContentForCurrentPass(Ant::RHI::IRHIGraphicsEncoder& encoder);

        FirstLightRendererDesc m_Desc;
        std::optional<RenderCamera> m_EditorView;
        Ant::UniquePtr<Ant::RHI::IRHIDevice> m_Device;
        Ant::UniquePtr<Ant::RHI::IRHISwapChain> m_SwapChain;
        Ant::UniquePtr<Ant::RHI::IRHICommandList> m_CommandList;
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_EditorViewportTexture;
        Ant::UniquePtr<Ant::Render::SceneRenderer> m_SceneRenderer;
        Ant::UniquePtr<Ant::Render::StaticMeshRenderResource> m_DemoMeshResource;
        Ant::Render::RenderFrame m_RenderFrame;
        FirstLightRenderSurfaceState m_RenderSurface;
        std::string m_AdapterName;
        std::string m_LastFrameReport;
        std::uint32_t m_EditorViewportTextureWidth = 0;
        std::uint32_t m_EditorViewportTextureHeight = 0;
        std::uint32_t m_WindowWidth = 0;
        std::uint32_t m_WindowHeight = 0;
        bool m_bInitialized = false;
        bool m_bSceneDrawnThisFrame = false;
    };
}
