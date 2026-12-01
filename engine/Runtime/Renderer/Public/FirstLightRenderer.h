#pragma once
#include "ActorHandle.h"
#include "ForwardLightUniformData.h"

#include "Window.h"
#include "Misc/Result.h"
#include "RHI.h"
#include "RenderFrame.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Ant::Render
{
    class SceneRenderer;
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

    struct RenderFrameResult
    {
        Ant::Status m_Status = Ant::Status::Success();
        std::uint64_t m_FrameNumber = 0;
        std::uint32_t m_SubmittedDraws = 0;
        std::uint32_t m_ExecutedPasses = 0;
        bool m_bPresented = false;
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
    };

    class RenderSmokeTracker final
    {
    public:
        [[nodiscard]] Ant::Status Tick(IRenderFrameSource& renderer);
        [[nodiscard]] Ant::Status Validate(
            std::uint64_t expectedFrames,
            std::uint64_t expectedPresented,
            std::uint64_t expectedDraws,
            std::uint64_t expectedPasses);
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
        [[nodiscard]] bool HandleRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult);
        [[nodiscard]] Ant::Status Shutdown();

        [[nodiscard]] const std::string& GetAdapterName() const noexcept;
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
        bool m_bInitialized = false;
        bool m_bSceneDrawnThisFrame = false;
    };
}
