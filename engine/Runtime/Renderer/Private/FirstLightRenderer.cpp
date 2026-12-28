#include "FirstLightRenderer.h"
#include "ProjectShaderPack.h"
#include "ShaderArtifact.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"
#include "DebugUISystem.h"
#include "RHIBackend.h"
#include "RenderGraphBuilder.h"
#include "SceneRenderer.h"
#include "Serialization/Json.h"
#include "StaticMeshAsset.h"
#include "StaticMeshRenderResource.h"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <exception>
#include <cstdint>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogFirstLightRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        Ant::Asset::StaticMeshAsset MakeDemoMeshAsset()
        {
            return Ant::Asset::StaticMeshAsset(
                std::vector<Ant::Asset::StaticMeshVertex>{
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(-0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, -0.38, 0.0) },
                },
                std::vector<std::uint32_t>{ 2u, 1u, 0u });
        }

        std::uint32_t ToViewportTextureDimension(float value) noexcept
        {
            return std::max(1u, static_cast<std::uint32_t>(std::lround(std::max(value, 1.0f))));
        }

        Ant::RHI::ClearColor EditorViewportClearColor() noexcept
        {
            return Ant::RHI::ClearColor(0.015f, 0.015f, 0.015f, 1.0f);
        }

        std::string_view GetFrameStageName(FirstLightFrameStage stage) noexcept
        {
            switch (stage)
            {
            case FirstLightFrameStage::SyncWorld:
                return "SyncWorld";
            case FirstLightFrameStage::ViewportAllocation:
                return "viewport allocation";
            case FirstLightFrameStage::GraphExecution:
                return "graph execution";
            case FirstLightFrameStage::Submit:
                return "submit";
            }
            return "unknown";
        }

        Ant::Status MakeFrameStageFailure(
            FirstLightFrameStage stage,
            std::string message)
        {
            return Ant::Status::Failure(
                std::string(GetFrameStageName(stage)) + " failed: " + std::move(message));
        }

        std::uint32_t ToFrameCounter(std::size_t value) noexcept
        {
            return static_cast<std::uint32_t>(std::min<std::size_t>(
                value,
                std::numeric_limits<std::uint32_t>::max()));
        }

    }

    std::optional<FirstLightFrameStage> ParseFirstLightFrameStage(
        std::string_view token) noexcept
    {
        if (token == "sync-world")
        {
            return FirstLightFrameStage::SyncWorld;
        }
        if (token == "viewport-allocation")
        {
            return FirstLightFrameStage::ViewportAllocation;
        }
        if (token == "graph-execution")
        {
            return FirstLightFrameStage::GraphExecution;
        }
        if (token == "submit")
        {
            return FirstLightFrameStage::Submit;
        }
        return std::nullopt;
    }

    std::string_view GetFirstLightFrameStageToken(FirstLightFrameStage stage) noexcept
    {
        switch (stage)
        {
        case FirstLightFrameStage::SyncWorld:
            return "sync-world";
        case FirstLightFrameStage::ViewportAllocation:
            return "viewport-allocation";
        case FirstLightFrameStage::GraphExecution:
            return "graph-execution";
        case FirstLightFrameStage::Submit:
            return "submit";
        }
        return {};
    }

    Ant::Status RenderSmokeTracker::Tick(IRenderFrameSource& renderer, RenderFrameResult* resultOut)
    {
        if (!m_Status)
        {
            return m_Status;
        }

        RenderFrameResult result = renderer.RenderFrame();
        const auto finish = [&]()
        {
            if (resultOut)
                *resultOut = std::move(result);
            return m_Status;
        };
        if (!result.m_Status)
        {
            Fail(result.m_Status);
            return finish();
        }

        if (!result.m_bPresented)
        {
            if (result.m_SubmittedDraws != 0 || result.m_ExecutedPasses != 0 ||
                result.m_DrawCounts != RenderDrawCounts{})
            {
                Fail(Ant::Status::Failure(
                    "non-presented frame reported submitted work"));
            }
            return finish();
        }

        const std::uint64_t expectedFrameNumber = m_Summary.m_Frames + 1;
        if (result.m_FrameNumber != expectedFrameNumber)
        {
            Fail(Ant::Status::Failure(
                "renderer completed frame " + std::to_string(result.m_FrameNumber) +
                " but expected " + std::to_string(expectedFrameNumber)));
            return finish();
        }

        m_Summary.m_Frames = result.m_FrameNumber;
        ++m_Summary.m_Presented;
        m_Summary.m_Draws += result.m_SubmittedDraws;
        m_Summary.m_Passes += result.m_ExecutedPasses;
        m_Summary.m_DrawCounts.m_Surface += result.m_DrawCounts.m_Surface;
        m_Summary.m_DrawCounts.m_Shadow += result.m_DrawCounts.m_Shadow;
        m_Summary.m_DrawCounts.m_Composite += result.m_DrawCounts.m_Composite;
        return finish();
    }

    Ant::Status RenderSmokeTracker::Validate(
        std::uint64_t expectedFrames,
        std::uint64_t expectedPresented,
        std::uint64_t expectedDraws,
        std::uint64_t expectedPasses,
        std::optional<RenderDrawCounts> expectedDrawCounts)
    {
        if (!m_Status)
        {
            return m_Status;
        }
        if (m_Summary.m_Frames == expectedFrames &&
            m_Summary.m_Presented == expectedPresented &&
            m_Summary.m_Draws == expectedDraws &&
            m_Summary.m_Passes == expectedPasses &&
            (!expectedDrawCounts || m_Summary.m_DrawCounts == *expectedDrawCounts) &&
            m_Summary.m_Frames > 0)
        {
            return m_Status;
        }

        Fail(Ant::Status::Failure(
            "render smoke counters did not match: frames=" +
            std::to_string(m_Summary.m_Frames) +
            " presented=" + std::to_string(m_Summary.m_Presented) +
            " draws=" + std::to_string(m_Summary.m_Draws) +
            " passes=" + std::to_string(m_Summary.m_Passes) +
            " surface=" + std::to_string(m_Summary.m_DrawCounts.m_Surface) +
            " shadow=" + std::to_string(m_Summary.m_DrawCounts.m_Shadow) +
            " composite=" + std::to_string(m_Summary.m_DrawCounts.m_Composite)));
        return m_Status;
    }

    void RenderSmokeTracker::Fail(Ant::Status status)
    {
        if (m_Status && !status)
        {
            m_Status = std::move(status);
        }
    }

    const Ant::Status& RenderSmokeTracker::GetStatus() const noexcept
    {
        return m_Status;
    }

    const RenderSmokeSummary& RenderSmokeTracker::GetSummary() const noexcept
    {
        return m_Summary;
    }

    FirstLightRenderer::FirstLightRenderer() = default;

    FirstLightRenderer::~FirstLightRenderer()
    {
        (void)Shutdown();
    }

    void FirstLightRenderSurfaceState::RequestResize(
        std::uint32_t width,
        std::uint32_t height) noexcept
    {
        m_PendingWidth = width;
        m_PendingHeight = height;
        m_bHasPendingResize = true;
        m_bSuspended = width == 0 || height == 0;
    }

    bool FirstLightRenderSurfaceState::PrepareFrame(Ant::RHI::IRHISwapChain& swapChain)
    {
        if (m_bSuspended)
        {
            ++m_SuspendedFrameCount;
            return false;
        }

        if (m_bHasPendingResize)
        {
            swapChain.Resize(m_PendingWidth, m_PendingHeight);
            m_bHasPendingResize = false;
            ++m_AppliedResizeCount;
        }
        return true;
    }

    bool FirstLightRenderSurfaceState::IsSuspended() const noexcept
    {
        return m_bSuspended;
    }

    std::uint64_t FirstLightRenderSurfaceState::GetSuspendedFrameCount() const noexcept
    {
        return m_SuspendedFrameCount;
    }

    std::uint64_t FirstLightRenderSurfaceState::GetAppliedResizeCount() const noexcept
    {
        return m_AppliedResizeCount;
    }

    void FirstLightRenderSurfaceState::Reset() noexcept
    {
        m_PendingWidth = 0;
        m_PendingHeight = 0;
        m_bHasPendingResize = false;
        m_bSuspended = false;
        m_SuspendedFrameCount = 0;
        m_AppliedResizeCount = 0;
    }

    bool FirstLightRenderer::Init(
        Ant::Application::IWindow& window,
        const FirstLightRendererDesc& desc)
    {
        (void)Shutdown();

        m_InitializationError = "could not initialize world renderer";
        if (!window.IsValid() ||
            window.GetNativeHandle() == nullptr ||
            window.GetRenderNativeHandle() == nullptr)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Cannot initialize renderer without a valid native window");
            return false;
        }

        m_Desc = desc;
        m_Desc.m_DebugUI = nullptr;
        m_TransientPool.SetMode(desc.m_RenderSettings.m_TransientMode);

        Ant::RHI::DeviceDesc deviceDesc;
        deviceDesc.m_Backend = desc.m_Backend;
        deviceDesc.m_bEnableDebugLayer = desc.m_bEnableDebugLayer;
        deviceDesc.m_bRequireValidation = desc.m_bRequireRHIValidation;

        bool bDeviceCreated = TryCreateDevice(deviceDesc);
        if (!bDeviceCreated &&
            desc.m_bEnableDebugLayer &&
            !desc.m_bRequireRHIValidation)
        {
            ANT_LOG(
                LogFirstLightRenderer,
                Warning,
                "Retrying RHI device creation without debug layer");
            deviceDesc.m_bEnableDebugLayer = false;
            bDeviceCreated = TryCreateDevice(deviceDesc);
        }

        if (!bDeviceCreated || m_Device == nullptr)
        {
            m_Desc = {};
            return false;
        }
        if (desc.m_bRequireRHIValidation && !m_Device->IsValidationAvailable())
        {
            ANT_LOG(
                LogFirstLightRenderer,
                Error,
                "RHI validation unavailable in required validation mode");
            (void)Shutdown();
            return false;
        }
        if (desc.m_bRequireRHIValidation)
        {
            ANT_LOG(
                LogFirstLightRenderer,
                Display,
                "RHI validation required and available");
        }

        {
            Ant::RHI::SwapChainDesc swapChainDesc;
            swapChainDesc.m_NativeWindowHandle = window.GetRenderNativeHandle();
            swapChainDesc.m_Width = std::max(window.GetWidth(), 1u);
            swapChainDesc.m_Height = std::max(window.GetHeight(), 1u);
            m_WindowWidth = swapChainDesc.m_Width;
            m_WindowHeight = swapChainDesc.m_Height;
            swapChainDesc.m_Format = Ant::RHI::Format::B8G8R8A8Unorm;
            swapChainDesc.m_bEnableVSync = desc.m_bEnableVSync;
            swapChainDesc.m_MaxWindowFrameLatency = desc.m_MaxWindowFrameLatency;
            swapChainDesc.m_bAllowWindowedTearing = desc.m_bAllowWindowedTearing;

            try
            {
                m_SwapChain = m_Device->CreateSwapChain(swapChainDesc);
                m_CommandList = m_Device->CreateCommandList();
                if (const auto shaders = ReloadProjectShaders(); !shaders)
                {
                    if (!desc.m_BuildProjectShaders)
                        throw std::runtime_error(shaders.GetError());
                    ANT_LOG(LogFirstLightRenderer, Warning, "Project shader rebuild failed: {}", shaders.GetError());
                    LoadProjectShaderPipelines(desc.m_ProjectShaderRoot / "Intermediate" / "Shaders");
                }
                if (desc.m_World == nullptr)
                {
                    m_DemoMeshResource = Ant::MakeUnique<Ant::Render::StaticMeshRenderResource>();
                    if (!m_DemoMeshResource->Init(*m_Device, MakeDemoMeshAsset(), "FirstLightDemoMesh"))
                    {
                        ANT_LOG(LogFirstLightRenderer, Error, "Failed to create first-light demo mesh resource");
                        (void)Shutdown();
                        return false;
                    }
                }

                if (desc.m_World != nullptr)
                {
                    m_SceneRenderer = Ant::MakeUnique<Ant::Render::SceneRenderer>();
                    m_SceneRenderer->SetAssetManager(desc.m_AssetManager);
                    m_SceneRenderer->SetLightingOptions(desc.m_RenderSettings.m_Lighting);
                    m_SceneRenderer->SetVirtualRenderingOptions(desc.m_RenderSettings.m_Virtual);
                    if (!m_SceneRenderer->Build(*m_Device, *desc.m_World))
                    {
                        ANT_LOG(LogFirstLightRenderer, Error, "Failed to build scene renderer resources");
                        (void)Shutdown();
                        return false;
                    }

                    ANT_LOG(
                        LogFirstLightRenderer,
                        Display,
                        "Scene renderer built {} static mesh draws",
                        m_SceneRenderer->GetStaticMeshDrawCount());
                }
            }
            catch (const std::exception& exception)
            {
                m_InitializationError = exception.what();
                ANT_LOG(LogFirstLightRenderer, Error, "Failed to initialize scene rendering: {}", m_InitializationError);
                (void)Shutdown();
                return false;
            }
        }

        m_AdapterName = m_Device->GetAdapterName();
        if (desc.m_DebugUI != nullptr &&
            !desc.m_DebugUI->Initialize(
                window,
                *m_Device,
                *m_SwapChain,
                m_Desc.m_DebugUIIniFilename))
        {
            (void)Shutdown();
            return false;
        }

        m_Desc.m_DebugUI = desc.m_DebugUI;
        m_InitializationError.clear();
        m_bInitialized = true;
        if (window.GetWidth() == 0 || window.GetHeight() == 0)
        {
            m_RenderSurface.RequestResize(window.GetWidth(), window.GetHeight());
        }

        ANT_LOG(LogFirstLightRenderer, Display, "RHI adapter: {}", m_AdapterName);
        return true;
    }

    RenderFrameResult FirstLightRenderer::RenderFrame()
    {
        ANT_CHECK(m_bInitialized);
        ANT_CHECK(m_Device != nullptr);
        ANT_CHECK(m_SwapChain != nullptr);
        ANT_CHECK(m_CommandList != nullptr);

        RenderFrameResult result;
        result.m_FrameNumber = m_RenderFrame.GetFrameIndex();
        using Clock = std::chrono::steady_clock;
        const auto frameStart = Clock::now();
        const auto milliseconds = [](Clock::time_point start) {
            return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        };
        if (m_Desc.m_bCaptureFrameTiming)
            result.m_Timing.m_CPUTimeline.emplace().m_RenderStart = frameStart;
        const auto mark = [&](RenderTimingStage stage, Clock::time_point start, double elapsed)
        {
            if (result.m_Timing.m_CPUTimeline)
            {
                auto& span = result.m_Timing.m_CPUTimeline->m_Phases[static_cast<std::size_t>(stage)];
                span = {std::chrono::duration<double, std::milli>(start - frameStart).count(), elapsed};
            }
        };
        try
        {
            const bool ready = m_RenderSurface.PrepareFrame(*m_SwapChain);
            if (result.m_Timing.m_CPUTimeline)
            {
                mark(RenderTimingStage::PrepareSurface, frameStart, milliseconds(frameStart));
                result.m_Timing.m_CPUTimeline->m_RenderWidth = m_WindowWidth;
                result.m_Timing.m_CPUTimeline->m_RenderHeight = m_WindowHeight;
            }
            if (!ready)
            {
                return result;
            }
        }
        catch (const std::exception& exception)
        {
            result.m_Status = Ant::Status::Failure(
                "frame preparation failed: " + std::string(exception.what()));
            return result;
        }
        catch (...)
        {
            result.m_Status = Ant::Status::Failure(
                "frame preparation failed: unknown exception");
            return result;
        }

        FirstLightFrameStage currentStage = FirstLightFrameStage::ViewportAllocation;
        try
        {
#if defined(_WIN32)
            bool bDebugUIFrameActive = false;
            struct DebugUIFrameScopeGuard
            {
                Ant::DebugUI::DebugUISystem* m_System = nullptr;
                bool* m_bActive = nullptr;

                ~DebugUIFrameScopeGuard()
                {
                    if (m_System == nullptr || m_bActive == nullptr || !*m_bActive)
                    {
                        return;
                    }

                    try
                    {
                        m_System->EndFrame();
                    }
                    catch (...)
                    {
                    }
                    *m_bActive = false;
                }

                void Dismiss() noexcept
                {
                    if (m_bActive != nullptr)
                    {
                        *m_bActive = false;
                    }
                }
            };
            DebugUIFrameScopeGuard debugUIFrameGuard{
                .m_System = m_Desc.m_DebugUI,
                .m_bActive = &bDebugUIFrameActive,
            };
            if (m_Desc.m_DebugUI != nullptr)
            {
                m_Desc.m_DebugUI->BeginFrame();
                bDebugUIFrameActive = true;
            }
#endif

            bool bUseEditorViewportTexture = false;
            std::uint32_t viewportWidth = 0;
            std::uint32_t viewportHeight = 0;
#if defined(_WIN32)
            Ant::DebugUI::DebugUIViewportRect debugUIRenderViewport;
            Ant::DebugUI::DebugUIFrameContext debugUIFrameContext;
            if (m_Desc.m_DebugUI != nullptr)
            {
                debugUIFrameContext.m_FrameIndex = m_RenderFrame.GetFrameIndex();
                debugUIFrameContext.m_BackBufferIndex = m_RenderFrame.GetBackBufferIndex();
                debugUIFrameContext.m_AdapterName = m_AdapterName;
                debugUIFrameContext.m_RenderViewport = &debugUIRenderViewport;
                PopulateEditorViewportImage(debugUIFrameContext);
                if (m_SceneRenderer != nullptr)
                {
                    debugUIFrameContext.m_SceneStats = &m_SceneRenderer->GetLastRenderStats();
                }

                m_Desc.m_DebugUI->DrawPanels(debugUIFrameContext);
            }

            bUseEditorViewportTexture =
                m_Desc.m_DebugUI != nullptr && debugUIRenderViewport.m_bValid;
            if (bUseEditorViewportTexture)
            {
                viewportWidth = ToViewportTextureDimension(debugUIRenderViewport.m_Width);
                viewportHeight = ToViewportTextureDimension(debugUIRenderViewport.m_Height);
            }
#endif

            currentStage = FirstLightFrameStage::SyncWorld;
            const auto syncStart = Clock::now();
            result.m_Status = InvokeFrameStageHook(currentStage);
            if (!result.m_Status)
            {
                return result;
            }
            if (m_SceneRenderer != nullptr && m_Desc.m_World != nullptr)
            {
                m_SceneRenderer->SetViewportSize(bUseEditorViewportTexture ? viewportWidth : m_WindowWidth,
                                                bUseEditorViewportTexture ? viewportHeight : m_WindowHeight);
                if (!m_SceneRenderer->SyncWorld(*m_Device, *m_Desc.m_World))
                {
                    result.m_Status = MakeFrameStageFailure(
                        currentStage,
                        "scene renderer resource synchronization returned false");
                    return result;
                }
                // Initial additive regions are published before this sync. Precache their
                // reachable section variants together with the startup scene before presenting.
                if (result.m_FrameNumber == 0 && m_CommandList->SupportsMeshPipelinePrecache())
                {
                    const auto precacheStart = Clock::now();
                    const auto count = m_SceneRenderer->PrecachePipelines(*m_CommandList,
                        Ant::RHI::Format::B8G8R8A8Unorm, Ant::RHI::DepthAttachmentDesc{}.m_Format);
                    ANT_LOG(LogFirstLightRenderer, Display, "Scene PSO precache created={} ms={:.3f}",
                        count, milliseconds(precacheStart));
                }
            }
            result.m_Timing.m_SyncMilliseconds = milliseconds(syncStart);
            mark(RenderTimingStage::SyncWorld, syncStart, result.m_Timing.m_SyncMilliseconds);

            currentStage = FirstLightFrameStage::ViewportAllocation;
            result.m_Status = InvokeFrameStageHook(currentStage);
            if (!result.m_Status)
            {
                return result;
            }
#if defined(_WIN32)
            if (bUseEditorViewportTexture &&
                !EnsureEditorViewportTexture(viewportWidth, viewportHeight))
            {
                result.m_Status = MakeFrameStageFailure(
                    currentStage,
                    "editor viewport texture creation returned false");
                return result;
            }
#endif

            currentStage = FirstLightFrameStage::GraphExecution;
            result.m_Status = InvokeFrameStageHook(currentStage);
            if (!result.m_Status)
            {
                return result;
            }
            struct RecordingGuard
            {
                Ant::RHI::IRHICommandList* m_Commands;
                ~RecordingGuard()
                {
                    if (m_Commands != nullptr)
                    {
                        m_Commands->Abandon();
                    }
                }
            };
            RecordingGuard recordingGuard{m_CommandList.get()};
            const auto acquireStart = m_Desc.m_bCaptureFrameTiming ? Clock::now() : Clock::time_point{};
            m_CommandList->Begin();
            if (m_Desc.m_bCaptureFrameTiming)
                mark(RenderTimingStage::AcquireCommands, acquireStart, milliseconds(acquireStart));
            if (m_Desc.m_bCaptureFrameTiming || m_Desc.m_bCaptureGpuDurations)
                m_CommandList->CaptureGpuTiming(result.m_FrameNumber + 1);
            result.m_Timing.m_WaitMilliseconds = m_CommandList->GetRecordingWaitMilliseconds();
            m_bSceneDrawnThisFrame = false;
            Ant::Render::RenderGraphBuilder graph("FirstLightFrame", &m_TransientPool);
            if (result.m_Timing.m_CPUTimeline && result.m_FrameNumber < 600)
                graph.SetCpuTrace(&result.m_Timing.m_CPUTimeline->m_Events);
            auto buildEvent = graph.Trace("BuildRenderGraph");
            std::size_t projectRasterPassCount = 0;
            const Ant::Render::RenderGraphSwapChainHandle swapChainTarget =
                graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
                    .m_Name = "SwapChainBackBuffer",
                    .m_SwapChain = m_SwapChain.get(),
                });

#if defined(_WIN32)
            Ant::Render::RenderGraphTextureHandle editorViewportTarget;
            if (bUseEditorViewportTexture &&
                m_EditorViewportTexture != nullptr)
            {
                editorViewportTarget =
                    graph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
                        .m_Name = "EditorViewportColor",
                        .m_Texture = m_EditorViewportTexture.get(),
                        .m_InitialAccess = m_EditorViewportTexture->GetCurrentAccess(),
                        .m_FinalAccess = Ant::RHI::ResourceAccess::ShaderResource,
                    });

                if (m_SceneRenderer != nullptr)
                {
                    SceneBasePassGraphDesc scenePassDesc;
                    scenePassDesc.m_ColorTarget = editorViewportTarget;
                    scenePassDesc.m_ClearColor = EditorViewportClearColor();
                    scenePassDesc.m_DepthAttachment.m_bEnabled = true;
                    scenePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
                        static_cast<float>(viewportWidth),
                        static_cast<float>(viewportHeight));
                    scenePassDesc.m_DebugName = "EditorSceneBasePass";
                    scenePassDesc.m_bSpatialAntialiasing =
                        m_Desc.m_RenderSettings.m_ScreenAntialiasing == ScreenAntialiasing::Spatial;
                    scenePassDesc.m_ViewOverride = m_EditorView ? &*m_EditorView : nullptr;
                    scenePassDesc.m_WorldTimeSeconds = m_WorldTimeSeconds;
                    scenePassDesc.m_FrameNumber = result.m_FrameNumber + 1;
                    m_SceneRenderer->AddBasePass(graph, scenePassDesc);
                }
                else
                {
                    Ant::Render::RenderGraphRasterPassDesc scenePassDesc;
                    scenePassDesc.m_Name = "EditorDemoBasePass";
                    scenePassDesc.m_ColorTarget = editorViewportTarget;
                    scenePassDesc.m_ColorClear = EditorViewportClearColor();
                    scenePassDesc.m_DepthAttachment.m_bEnabled = true;
                    scenePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
                        static_cast<float>(viewportWidth),
                        static_cast<float>(viewportHeight));
                    DeclareDemoMeshInputs(graph, scenePassDesc);
                    graph.AddRasterPass(
                        std::move(scenePassDesc),
                        [this](Ant::Render::RenderGraphRasterEncoder& encoder)
                        {
                            DrawSceneContentForCurrentPass(encoder);
                        });
                }
                AddProjectRasterPasses(graph, editorViewportTarget, {});
                projectRasterPassCount = m_ProjectRasterPipelines.size();
            }
#endif

            Ant::Render::RenderGraphRasterPassDesc swapChainPassDesc;
            swapChainPassDesc.m_Name = "SwapChainFramePass";
            swapChainPassDesc.m_SwapChainTarget = swapChainTarget;
            swapChainPassDesc.m_ColorClear = m_Desc.m_ClearColor;
            swapChainPassDesc.m_DepthAttachment.m_bEnabled = true;

            const bool bSceneUsesSwapChain = !bUseEditorViewportTexture;
            Ant::Render::RenderGraphPassExecute draw;
            if (bSceneUsesSwapChain && m_SceneRenderer != nullptr)
            {
                SceneBasePassGraphDesc scenePassDesc;
                scenePassDesc.m_SwapChainTarget = swapChainTarget;
                scenePassDesc.m_ClearColor = m_Desc.m_ClearColor;
                scenePassDesc.m_DepthAttachment.m_bEnabled = true;
                scenePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
                    static_cast<float>(m_WindowWidth), static_cast<float>(m_WindowHeight));
                scenePassDesc.m_DebugName = "SwapChainSceneBasePass";
                scenePassDesc.m_bSpatialAntialiasing =
                    m_Desc.m_RenderSettings.m_ScreenAntialiasing == ScreenAntialiasing::Spatial;
                scenePassDesc.m_WorldTimeSeconds = m_WorldTimeSeconds;
                scenePassDesc.m_FrameNumber = result.m_FrameNumber + 1;
                m_SceneRenderer->AddBasePass(graph, scenePassDesc);
                AddProjectRasterPasses(graph, {}, swapChainTarget);
                projectRasterPassCount = m_ProjectRasterPipelines.size();
                swapChainPassDesc.m_ColorLoad = Ant::RHI::AttachmentLoadOp::Load;
                swapChainPassDesc.m_DepthAttachment.m_bEnabled = false;
            }
            else if (bSceneUsesSwapChain)
            {
                DeclareDemoMeshInputs(graph, swapChainPassDesc);
                draw = [this](Ant::Render::RenderGraphRasterEncoder& encoder)
                {
                    DrawSceneContentForCurrentPass(encoder);
                };
            }
#if defined(_WIN32)
            if (bUseEditorViewportTexture)
            {
                swapChainPassDesc.m_DepthAttachment.m_bEnabled = false;
                if (editorViewportTarget.IsValid())
                {
                    swapChainPassDesc.m_ReadTextures.push_back(editorViewportTarget);
                }
            }
            if (m_Desc.m_DebugUI != nullptr)
            {
                graph.AddExternalRasterPass(
                    std::move(swapChainPassDesc),
                    std::move(draw),
                    [this, &debugUIFrameGuard](Ant::RHI::IRHICommandList& commands)
                    {
                        m_Desc.m_DebugUI->Render(commands);
                        debugUIFrameGuard.Dismiss();
                    });
            }
            else
#endif
            if (draw)
            {
                graph.AddRasterPass(std::move(swapChainPassDesc), std::move(draw));
            }
            buildEvent.End();
            const auto recordStart = Clock::now();
            graph.Execute(*m_Device, *m_CommandList);
            result.m_Timing.m_RecordingResources = m_CommandList->GetRecordingResourceUsage();
            result.m_Timing.m_TransientResources = m_TransientPool.GetUsage();
            m_CommandList->End();
            result.m_Timing.m_GraphCompileMilliseconds = graph.GetCompileMilliseconds();
            const auto graphElapsed = milliseconds(recordStart);
            result.m_Timing.m_RecordMilliseconds = graphElapsed - graph.GetCompileMilliseconds();
            mark(RenderTimingStage::ExecuteGraph, recordStart, graphElapsed);
            if (m_Desc.m_bCaptureFrameTiming)
            {
                const auto memoryStart = Clock::now();
                result.m_Timing.m_RecordedVideoMemory = m_Device->QueryVideoMemoryUsage();
                result.m_Timing.m_VideoMemoryQueryMilliseconds = milliseconds(memoryStart);
                mark(RenderTimingStage::QueryVideoMemory, memoryStart,
                     result.m_Timing.m_VideoMemoryQueryMilliseconds);
            }
            if (m_SceneRenderer)
            {
                const auto& stats = m_SceneRenderer->GetLastRenderStats();
                result.m_Timing.m_CullMilliseconds = stats.m_CullMilliseconds;
                result.m_Timing.m_PacketMilliseconds = stats.m_PacketMilliseconds;
            }

            const std::uint32_t executedPasses = ToFrameCounter(graph.GetPassCount());
            RenderDrawCounts draws;
            if (m_SceneRenderer)
            {
                const auto& stats = m_SceneRenderer->GetLastRenderStats();
                draws = {stats.m_DrawCount, stats.m_ShadowDrawCount, stats.m_PostProcessDrawCount};
            }
            else if (m_bSceneDrawnThisFrame)
                draws.m_Surface = 1;
            draws.m_Composite += projectRasterPassCount;
            const auto submittedDraws = ToFrameCounter(draws.m_Surface + draws.m_Shadow + draws.m_Composite);

            currentStage = FirstLightFrameStage::Submit;
            result.m_Status = InvokeFrameStageHook(currentStage);
            if (!result.m_Status)
            {
                return result;
            }
            Ant::RHI::IRHICommandQueue& graphicsQueue = m_Device->GetGraphicsQueue();
            const auto submitStart = Clock::now();
            const std::uint64_t submittedFenceValue = graphicsQueue.Execute(*m_CommandList);
            result.m_Timing.m_SubmitMilliseconds = milliseconds(submitStart);
            mark(RenderTimingStage::Submit, submitStart, result.m_Timing.m_SubmitMilliseconds);
            result.m_Timing.m_RenderToSubmitMilliseconds = milliseconds(frameStart);
            result.m_Timing.m_SubmittedFenceValue = submittedFenceValue;
            recordingGuard.m_Commands = nullptr;
            result.m_Timing.m_ResourceReleases = graphicsQueue.GetResourceReleaseStats();

            if (m_Desc.m_bRequireRHIValidation)
            {
                result.m_Status = m_Device->CheckValidationErrors();
                if (!result.m_Status)
                {
                    result.m_Status = MakeFrameStageFailure(
                        currentStage,
                        result.m_Status.GetError());
                    return result;
                }
            }

            if (m_Desc.m_BeforePresent) m_Desc.m_BeforePresent(result.m_FrameNumber + 1, *m_SwapChain);
            const auto presentStart = Clock::now();
            m_SwapChain->Present(m_Desc.m_bEnableVSync);
            const auto presentReturn = Clock::now();
            result.m_Timing.m_PresentMilliseconds =
                std::chrono::duration<double, std::milli>(presentReturn - presentStart).count();
            mark(RenderTimingStage::Present, presentStart, result.m_Timing.m_PresentMilliseconds);
            if (result.m_Timing.m_CPUTimeline)
                result.m_Timing.m_CPUTimeline->m_PresentReturn = presentReturn;
            if (m_Desc.m_bCaptureFrameTiming || m_Desc.m_bCaptureGpuDurations)
                result.m_Timing.m_GPU = m_CommandList->TakeCompletedGpuTimings();

            if (m_Desc.m_bRequireRHIValidation)
            {
                result.m_Status = m_Device->CheckValidationErrors();
                if (!result.m_Status)
                {
                    result.m_Status = MakeFrameStageFailure(
                        currentStage,
                        result.m_Status.GetError());
                    return result;
                }
            }

            m_RenderFrame.Advance(m_SwapChain->GetCurrentBackBufferIndex());
            result.m_FrameNumber = m_RenderFrame.GetFrameIndex();
            if (m_SwapChain->WasLastPresentAccepted())
                result.m_PresentReturn = presentReturn;
            result.m_SubmittedDraws = submittedDraws;
            result.m_ExecutedPasses = executedPasses;
            result.m_bPresented = true;
            result.m_DrawCounts = draws;
            if (m_Desc.m_bCaptureFrameReport)
            {
                using Ant::Json::Value;
                auto compiled = Ant::Json::Parse(graph.DumpJson());
                if (!compiled) throw std::runtime_error("could not encode compiled render graph diagnostic");
                const auto stats = m_SceneRenderer ? m_SceneRenderer->GetLastRenderStats() : SceneRenderStats{};
                const auto sync = m_SceneRenderer ? m_SceneRenderer->GetLastSyncStats() : SceneSyncStats{};
                const auto paging = GetVirtualRenderingStats();
                const auto recording = result.m_Timing.m_RecordingResources;
                const auto transient = result.m_Timing.m_TransientResources;
                const auto uploadArena = [](const RHI::RecordingUploadArenaUsage& arena)
                {
                    Value::Object kinds;
                    for (std::size_t index = 0; index < arena.m_Kinds.size(); ++index)
                    {
                        const auto& kind = arena.m_Kinds[index];
                        if (kind.m_Requests == 0) continue;
                        kinds.emplace(RHI::GetRecordingUploadKindName(static_cast<RHI::RecordingUploadKind>(index)),
                            Value::FromObject({
                                {"requests", Value::FromUInt64(kind.m_Requests)},
                                {"allocations", Value::FromUInt64(kind.m_Allocations)},
                                {"reuses", Value::FromUInt64(kind.m_Reuses)},
                                {"requestedBytes", Value::FromUInt64(kind.m_RequestedBytes)},
                                {"copiedBytes", Value::FromUInt64(kind.m_CopiedBytes)},
                            }));
                    }
                    return Value::FromObject({
                        {"usedBytes", Value::FromUInt64(arena.m_UsedBytes)},
                        {"contextPeakUsedBytes", Value::FromUInt64(arena.m_ContextPeakUsedBytes)},
                        {"copiedBytes", Value::FromUInt64(arena.m_CopiedBytes)},
                        {"reservedBytes", Value::FromUInt64(arena.m_ReservedBytes)},
                        {"limitBytes", Value::FromUInt64(arena.m_LimitBytes)},
                        {"kinds", Value::FromObject(std::move(kinds))},
                    });
                };
                m_LastFrameReport = Ant::Json::Write(Value::FromObject({
                    {"version",Value::FromUInt64(1)}, {"frame",Value::FromUInt64(result.m_FrameNumber)},
                    {"screenAntialiasing", Value::FromString(stats.m_bTemporalAA ? "temporal" : stats.m_bSpatialAntialiasingApplied ? "spatial" : "off")},
                    {"view", Value::FromObject({
                        {"target", Value::FromString(bUseEditorViewportTexture ? "editorViewport" : "swapChain")},
                        {"width", Value::FromUInt64(bUseEditorViewportTexture ? viewportWidth : m_WindowWidth)},
                        {"height", Value::FromUInt64(bUseEditorViewportTexture ? viewportHeight : m_WindowHeight)},
                        {"hasSceneCamera", Value::FromBool((bUseEditorViewportTexture && m_EditorView.has_value()) ||
                            (m_SceneRenderer && m_SceneRenderer->HasCamera()))},
                    })},
                    {"adapter",Value::FromString(m_AdapterName)}, {"primitives",Value::FromUInt64(stats.m_PrimitiveCount)},
                    {"visible",Value::FromUInt64(stats.m_VisiblePrimitiveCount)}, {"culled",Value::FromUInt64(stats.m_CulledPrimitiveCount)},
                    {"surfaceDraws",Value::FromUInt64(stats.m_DrawCount)}, {"shadowDraws",Value::FromUInt64(stats.m_ShadowDrawCount)},
                    {"postProcessDraws",Value::FromUInt64(stats.m_PostProcessDrawCount)},
                    {"skyDraws", Value::FromUInt64(stats.m_SkyDrawCount)},
                    {"skySource", Value::FromString(stats.m_bPhotographedSky ? "environment" : stats.m_SkyDrawCount ? "analytic" : "none")},
                    {"thinGlassDraws", Value::FromUInt64(stats.m_ThinGlassDrawCount)},
                    {"refractivePackets", Value::FromUInt64(stats.m_RefractivePackets)},
                    {"opaqueRadianceCopies", Value::FromUInt64(stats.m_bOpaqueRadianceCaptured ? 1 : 0)},
                    {"vaporPackets", Value::FromUInt64(stats.m_VaporPackets)},
                    {"ripplePackets", Value::FromUInt64(stats.m_RipplePackets)},
                    {"surfaceTriangles", Value::FromUInt64(stats.m_SurfaceTriangles)},
                    {"projectRasterPasses",Value::FromUInt64(projectRasterPassCount)},
                    {"virtualRendering", Value::FromObject({
                        {"textureEnabled", Value::FromBool(m_Desc.m_RenderSettings.m_Virtual.m_bEnableVirtualTexture)},
                        {"geometryEnabled", Value::FromBool(m_Desc.m_RenderSettings.m_Virtual.m_bEnableVirtualGeometry)},
                        {"textureResidentPages", Value::FromUInt64(paging.m_TextureResidentPages)},
                        {"textureFeedbackPages", Value::FromUInt64(paging.m_TextureFeedbackPages)},
                        {"textureMissingPages", Value::FromUInt64(paging.m_TextureMissingPages)},
                        {"geometryResidentPages", Value::FromUInt64(paging.m_GeometryResidentPages)},
                        {"geometrySelectedClusters", Value::FromUInt64(paging.m_GeometrySelectedClusters)},
                        {"geometryFallbackClusters", Value::FromUInt64(paging.m_GeometryFallbackClusters)},
                        {"streamFailedPages", Value::FromUInt64(paging.m_StreamFailedPages)},
                        {"feedbackFrame", Value::FromUInt64(paging.m_FeedbackFrame)},
                    })},
                    {"lighting", Value::FromObject({
                        {"giProbeCount", Value::FromUInt64(stats.m_DiffuseGI.m_ProbeCount)},
                        {"giUpdatedProbes", Value::FromUInt64(stats.m_DiffuseGI.m_UpdatedProbes)},
                        {"vsmResidentPages", Value::FromUInt64(stats.m_VirtualShadow.m_ResidentPages)},
                        {"vsmRenderedPages", Value::FromUInt64(stats.m_VirtualShadow.m_RenderedPages)},
                        {"vsmReusedPages", Value::FromUInt64(stats.m_VirtualShadow.m_ReusedPages)},
                    })},
                    {"recordingResources", Value::FromObject({
                        {"uploadBytes", Value::FromUInt64(recording.m_UploadBytes)},
                        {"uploadReservedBytes", Value::FromUInt64(recording.m_UploadReservedBytes)},
                        {"constantUploads", uploadArena(recording.m_ConstantUploads)},
                        {"transferUploads", uploadArena(recording.m_TransferUploads)},
                        {"resourceDescriptors", Value::FromUInt64(recording.m_ResourceDescriptors)},
                        {"resourceDescriptorCapacity", Value::FromUInt64(recording.m_ResourceDescriptorCapacity)},
                        {"samplerDescriptors", Value::FromUInt64(recording.m_SamplerDescriptors)},
                        {"samplerDescriptorCapacity", Value::FromUInt64(recording.m_SamplerDescriptorCapacity)},
                        {"surfacePipelineBinds", Value::FromUInt64(recording.m_SurfacePipelineBinds)},
                    })},
                    {"transientResources", Value::FromObject({
                        {"reservedBytes", Value::FromUInt64(transient.m_ReservedBytes)},
                        {"peakReservedBytes", Value::FromUInt64(transient.m_PeakReservedBytes)},
                        {"budgetBytes", Value::FromUInt64(transient.m_BudgetBytes)},
                        {"allocations", Value::FromUInt64(transient.m_Allocations)},
                        {"reuses", Value::FromUInt64(transient.m_Reuses)},
                        {"evictions", Value::FromUInt64(transient.m_Evictions)},
                        {"budgetRejections", Value::FromUInt64(transient.m_BudgetRejections)},
                        {"budgetWaits", Value::FromUInt64(transient.m_BudgetWaits)},
                        {"orderedReuses", Value::FromUInt64(transient.m_OrderedReuses)},
                        {"heapTier", Value::FromUInt64(transient.m_HeapTier)},
                        {"heapAllocations", Value::FromUInt64(transient.m_HeapAllocations)},
                        {"heapReuses", Value::FromUInt64(transient.m_HeapReuses)},
                        {"placedResources", Value::FromUInt64(transient.m_PlacedResources)},
                        {"aliasBarriers", Value::FromUInt64(transient.m_AliasBarriers)},
                    })},
                    {"lights",Value::FromUInt64(sync.m_LightCount)}, {"changedActors",Value::FromUInt64(sync.m_ActorsVisited)},
                    {"proxyBytes",Value::FromUInt64(sync.m_ProxyPayloadBytes)}, {"graph",std::move(compiled.GetValue())}
                }), false);
                if (bUseEditorViewportTexture)
                    m_LastEditorViewportFrameReport = m_LastFrameReport;
            }
            if (bUseEditorViewportTexture)
                m_LastEditorViewportFrame = result.m_FrameNumber;
            return result;
        }
        catch (const std::exception& exception)
        {
            result.m_Status = MakeFrameStageFailure(currentStage, exception.what());
            return result;
        }
        catch (...)
        {
            result.m_Status = MakeFrameStageFailure(currentStage, "unknown exception");
            return result;
        }
    }

    void FirstLightRenderer::PopulateEditorViewportImage(
        Ant::DebugUI::DebugUIFrameContext& context) const
    {
        if (m_EditorViewportTexture == nullptr)
        {
            return;
        }

        const Ant::RHI::TextureDesc& textureDesc = m_EditorViewportTexture->GetDesc();
        context.m_RenderViewportImage.m_TextureView =
            m_EditorViewportTexture->GetDefaultShaderResourceView();
        context.m_RenderViewportImage.m_Width =
            static_cast<float>(textureDesc.m_Width);
        context.m_RenderViewportImage.m_Height =
            static_cast<float>(textureDesc.m_Height);
    }

    bool FirstLightRenderer::EnsureEditorViewportTexture(
        std::uint32_t width,
        std::uint32_t height)
    {
        ANT_CHECK(m_Device != nullptr);

        width = std::max(width, 1u);
        height = std::max(height, 1u);
        if (m_EditorViewportTexture != nullptr &&
            m_EditorViewportTextureWidth == width &&
            m_EditorViewportTextureHeight == height)
        {
            return true;
        }

        if (m_EditorViewportTexture != nullptr)
        {
            ResetEditorViewportTexture();
        }

        Ant::RHI::TextureDesc textureDesc;
        textureDesc.m_Width = width;
        textureDesc.m_Height = height;
        textureDesc.m_Format = Ant::RHI::Format::B8G8R8A8Unorm;
        textureDesc.m_Usage =
            Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource;
        textureDesc.m_ClearColor = EditorViewportClearColor();
        textureDesc.m_DebugName = "AntEditorViewportColor";

        try
        {
            m_EditorViewportTexture = m_Device->CreateTexture(textureDesc);
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to create editor viewport texture: {}", exception.what());
            ResetEditorViewportTexture();
            return false;
        }

        m_EditorViewportTextureWidth = width;
        m_EditorViewportTextureHeight = height;
        return true;
    }

    void FirstLightRenderer::ResetEditorViewportTexture()
    {
        m_EditorViewportTexture.reset();
        m_LastEditorViewportFrame = 0;
        m_LastEditorViewportFrameReport.clear();
        m_EditorViewportTextureWidth = 0;
        m_EditorViewportTextureHeight = 0;
    }

    EditorViewportCaptureSource FirstLightRenderer::GetLastEditorViewportCaptureSource() const noexcept
    {
        if (m_LastEditorViewportFrame == 0) return {};
        return {m_EditorViewportTexture.get(), m_LastEditorViewportFrame, m_LastEditorViewportFrameReport};
    }

    void FirstLightRenderer::DeclareDemoMeshInputs(
        Ant::Render::RenderGraphBuilder& graph, Ant::Render::RenderGraphRasterPassDesc& pass) const
    {
        ANT_CHECK(m_DemoMeshResource != nullptr);
        ANT_CHECK(m_DemoMeshResource->IsValid());
        const auto mesh = m_DemoMeshResource->GetRenderMesh().ToDrawMeshDesc();
        for (Ant::RHI::IRHIBuffer* buffer : {mesh.m_VertexBuffer, mesh.m_IndexBuffer})
        {
            pass.m_ReadBuffers.push_back(graph.ImportBuffer({
                .m_Buffer = buffer,
                .m_InitialAccess = buffer->GetCurrentAccess(),
                .m_FinalAccess = buffer->GetCurrentAccess(),
                .m_UploadDependency = buffer->GetUploadDependency(),
            }));
        }
    }

    void FirstLightRenderer::DrawSceneContentForCurrentPass(Ant::RHI::IRHIGraphicsEncoder& encoder)
    {
        ANT_CHECK(m_DemoMeshResource != nullptr);
        ANT_CHECK(m_DemoMeshResource->IsValid());
        const Ant::Render::RenderMesh mesh = m_DemoMeshResource->GetRenderMesh();
        const Ant::Render::RenderCamera camera;
        encoder.SetMeshTransformConstants(mesh.ToMeshTransformConstants(camera));
        encoder.DrawMesh(mesh.ToDrawMeshDesc());
        m_bSceneDrawnThisFrame = true;
    }

    void FirstLightRenderer::SetScenePreview(LightingDebugView view, Ant::Scene::ActorHandle selected) noexcept
    {
        if (!m_SceneRenderer) return;
        m_SceneRenderer->SetLightingDebugView(view);
        m_SceneRenderer->SetSelectedActor(selected);
    }

    void FirstLightRenderer::SetEditorView(const RenderCamera* camera) noexcept
    {
        m_EditorView = camera ? std::optional<RenderCamera>(*camera) : std::nullopt;
    }

    void FirstLightRenderer::SetSceneWorld(const Ant::Scene::World* world) noexcept
    {
        m_Desc.m_World = world;
    }

    void FirstLightRenderer::BeginStreamedTextureWarmup()
    {
        if (m_SceneRenderer && m_Device && m_Desc.m_World)
            m_SceneRenderer->BeginStreamedTextureWarmup(*m_Device, *m_Desc.m_World);
        if (SupportsAsyncRegionPipelinePrecache())
            m_CommandList->BeginAsyncMeshPipelinePrecache();
    }

    bool FirstLightRenderer::WarmStreamedTextures(
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures)
    {
        if (!m_SceneRenderer || !m_Device || !m_Desc.m_World || textures.empty())
            return true;
        // While the surface is suspended, keep live ticket leases but defer publication
        // until SyncWorld can adopt them and retire the warm-up ownership normally.
        const bool suspended = m_RenderSurface.IsSuspended();
        return m_SceneRenderer->WarmStreamedTextures(*m_Device, textures, !suspended) && !suspended;
    }

    void FirstLightRenderer::MarkStreamedTexturesPublished(
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures) noexcept
    {
        if (m_SceneRenderer)
            m_SceneRenderer->MarkStreamedTexturesPublished(textures);
    }

    bool FirstLightRenderer::WarmStreamedMeshes(
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes)
    {
        if (!m_SceneRenderer || !m_Device || !m_Desc.m_World || meshes.empty())
            return true;
        const bool suspended = m_RenderSurface.IsSuspended();
        return m_SceneRenderer->WarmStreamedMeshes(*m_Device, meshes, !suspended) && !suspended;
    }

    void FirstLightRenderer::MarkStreamedMeshesPublished(
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes) noexcept
    {
        if (m_SceneRenderer)
            m_SceneRenderer->MarkStreamedMeshesPublished(meshes);
    }

    void FirstLightRenderer::EndStreamedMeshWarmup() noexcept
    {
        if (m_SceneRenderer)
            m_SceneRenderer->EndStreamedMeshWarmup();
        if (SupportsAsyncRegionPipelinePrecache())
            m_CommandList->EndAsyncMeshPipelinePrecache();
    }

    bool FirstLightRenderer::SupportsAsyncRegionPipelinePrecache() const noexcept
    {
        return m_CommandList && m_SceneRenderer && m_CommandList->SupportsAsyncMeshPipelinePrecache();
    }

    bool FirstLightRenderer::WarmStreamedPipelines(std::uint64_t ticket, const Ant::Asset::ScenePipelineInputs& inputs)
    {
        // Startup already precaches the live world through this command list. Begin region
        // compilation afterwards so that startup does not encounter in-flight worker keys.
        if (m_RenderFrame.GetFrameIndex() == 0)
            return false;
        return m_SceneRenderer->WarmStreamedPipelines(*m_CommandList, ticket, inputs,
            Ant::RHI::Format::B8G8R8A8Unorm, Ant::RHI::DepthAttachmentDesc{}.m_Format);
    }

    Ant::Status FirstLightRenderer::ReloadProjectShaders()
    {
        if (m_Desc.m_ProjectShaderRoot.empty() || !m_Device) return Ant::Status::Success();
        try
        {
            auto directory = m_Desc.m_ProjectShaderRoot / ProjectShaderDirectory;
            if (m_Desc.m_BuildProjectShaders)
            {
                if (!std::filesystem::exists(directory / ProjectShaderManifest))
                {
                    m_ProjectRasterPipelines.clear();
                    m_ProjectShaderManifestHash = 0;
                    return Ant::Status::Success();
                }
                directory = m_Desc.m_ProjectShaderRoot / "Intermediate" / "Shaders";
                if (auto status = m_Desc.m_BuildProjectShaders(m_Desc.m_ProjectShaderRoot, directory); !status)
                    return status;
            }
            LoadProjectShaderPipelines(directory);
            return Ant::Status::Success();
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(error.what());
        }
    }

    void FirstLightRenderer::LoadProjectShaderPipelines(const std::filesystem::path& shaderDirectory)
    {
        const auto shaders = LoadProjectShaderPack(shaderDirectory);
        if (shaders.m_ManifestHash == m_ProjectShaderManifestHash) return;
        std::vector<ProjectRasterPipeline> candidate;
        for (const auto& pass : shaders.m_RasterPasses)
        {
            const auto& vertex = shaders.FindStage(pass.m_VertexStage);
            const auto& pixel = shaders.FindStage(pass.m_PixelStage);
            auto pipeline = m_Device->CreateGraphicsPipeline({
                .m_VertexShader = {vertex.m_Bytecode},
                .m_PixelShader = {pixel.m_Bytecode},
                .m_ColorFormat = RHI::Format::B8G8R8A8Unorm,
                .m_bDepthWrite = false,
                .m_CullMode = RHI::CullMode::None,
                .m_DebugName = pass.m_Name,
            });
            if (!pipeline->GetBindings().empty())
                throw std::invalid_argument("Project fullscreen pass requires unbound vertex and pixel shaders: " + pass.m_Name);
            candidate.push_back({pass.m_Name, std::move(pipeline)});
        }
        m_ProjectRasterPipelines = std::move(candidate);
        m_ProjectShaderManifestHash = shaders.m_ManifestHash;
    }

    void FirstLightRenderer::UpdateOverlay(std::uint32_t width, std::uint32_t height,
                                           std::uint64_t revision, std::span<const std::byte> bgra)
    {
        if (!m_Desc.m_bDrawProjectOverlays || !m_Device || m_Desc.m_Backend != RHI::RHIBackendType::D3D12)
            return;
        if (!width || !height || bgra.empty())
        {
            m_OverlayTexture.Reset();
            m_OverlayRevision=0;
            return;
        }
        if (m_OverlayTexture && revision==m_OverlayRevision &&
            width==m_OverlayTexture->GetDesc().m_Width && height==m_OverlayTexture->GetDesc().m_Height)
            return;
        if (width>16384 || height>16384 || bgra.size()!=std::size_t(width)*height*4)
            throw std::invalid_argument("overlay dimensions do not match BGRA pixels");
        if (!m_OverlayPipeline)
        {
            const auto vertex=LoadBuiltinShaderBytecode(BuiltinShader::TonemapVertex);
            const auto pixel=LoadBuiltinShaderBytecode(BuiltinShader::GameOverlayPixel);
            m_OverlayPipeline=m_Device->CreateGraphicsPipeline({
                .m_VertexShader={std::as_bytes(std::span(vertex))},
                .m_PixelShader={std::as_bytes(std::span(pixel))},
                .m_ColorFormat=RHI::Format::B8G8R8A8Unorm,
                .m_bDepthWrite=false,.m_CullMode=RHI::CullMode::None,
                .m_DebugName="Game.UI",.m_bPremultipliedAlpha=true});
            if (!m_OverlayPipeline) throw std::runtime_error("game overlay pipeline unavailable");
        }
        const RHI::TextureInitialData initial{bgra.data(),bgra.size(),width*4};
        auto image=m_Device->CreateTexture({.m_Width=width,.m_Height=height,.m_Format=RHI::Format::B8G8R8A8Unorm,
            .m_Usage=RHI::TextureUsage::ShaderResource,.m_DebugName="Game.UI.Pixels"}, &initial);
        if (!image) throw std::runtime_error("game overlay upload failed");
        m_OverlayTexture=std::move(image);
        m_OverlayRevision=revision;
    }

    void FirstLightRenderer::AddProjectRasterPasses(RenderGraphBuilder& graph, RenderGraphTextureHandle color,
        RenderGraphSwapChainHandle swapChain) const
    {
        if (!m_Desc.m_bDrawProjectOverlays) return;
        for (const auto& pass : m_ProjectRasterPipelines)
            graph.AddRasterPass({.m_Name = pass.m_Name, .m_ColorTarget = color, .m_SwapChainTarget = swapChain,
                .m_ColorLoad = RHI::AttachmentLoadOp::Load}, [pipeline = pass.m_Pipeline.get()](RenderGraphRasterEncoder& commands)
            {
                commands.DrawProgrammable({.m_Pipeline = pipeline, .m_VertexCount = 3});
            });
        if (m_OverlayTexture && m_OverlayPipeline && swapChain.IsValid())
        {
            auto* pixels=m_OverlayTexture.Get();
            const auto image=graph.ImportTexture({"Game.UI.Pixels",pixels,pixels->GetCurrentAccess(),
                RHI::ResourceAccess::ShaderResource,pixels->GetUploadDependency()});
            graph.AddRasterPass({.m_Name="Game.UI",.m_SwapChainTarget=swapChain,
                .m_ReadTextures={image},.m_ColorLoad=RHI::AttachmentLoadOp::Load},
                [image,pipeline=m_OverlayPipeline.Get()](RenderGraphRasterEncoder& encoder) {
                    const std::array bindings{RenderGraphShaderBinding{.m_Name="OverlayPixels",.m_Texture=image}};
                    encoder.DrawProgrammable({.m_Pipeline=pipeline,.m_Bindings=bindings,.m_VertexCount=3});
                });
        }
    }

    VirtualRenderingStats FirstLightRenderer::GetVirtualRenderingStats() const
    {
        return m_SceneRenderer ? m_SceneRenderer->GetVirtualRenderingStats() : VirtualRenderingStats{};
    }

    void FirstLightRenderer::SetSceneLighting(const SceneLightingOptions& options)
    {
        if (m_SceneRenderer)
            m_SceneRenderer->SetLightingOptions(options);
    }

    std::vector<Ant::RHI::GpuFrameTiming> FirstLightRenderer::FlushGpuTimings()
    {
        if (!m_Device || !m_CommandList || !m_Desc.m_bCaptureFrameTiming)
            return {};
        m_Device->GetGraphicsQueue().WaitForIdle();
        return m_CommandList->TakeCompletedGpuTimings();
    }

    const SceneRenderStats* FirstLightRenderer::GetLastSceneRenderStats() const noexcept
    {
        return m_SceneRenderer ? &m_SceneRenderer->GetLastRenderStats() : nullptr;
    }

    const SceneSyncStats* FirstLightRenderer::GetLastSceneSyncStats() const noexcept
    {
        return m_SceneRenderer ? &m_SceneRenderer->GetLastSyncStats() : nullptr;
    }

    Ant::RHI::VideoMemoryUsage FirstLightRenderer::QueryVideoMemoryUsage() const noexcept
    {
        return m_Device ? m_Device->QueryVideoMemoryUsage() : Ant::RHI::VideoMemoryUsage{};
    }

    bool FirstLightRenderer::SupportsShaderModel6() const noexcept
    {
        return m_Device && m_Device->SupportsShaderModel6();
    }

    bool FirstLightRenderer::SupportsHdrPostProcess() const noexcept
    {
        return m_Device && m_Device->SupportsHdrPostProcess();
    }

    std::string FirstLightRenderer::GetDriverVersion() const
    {
        return m_Device ? m_Device->GetDriverVersion() : std::string{};
    }

    std::uint32_t FirstLightRenderer::GetActiveWindowFrameLatency() const noexcept
    {
        return m_SwapChain ? m_SwapChain->GetActiveWindowFrameLatency() : 0;
    }

    RHI::PresentTearingStatus FirstLightRenderer::GetPresentTearingStatus() const noexcept
    {
        return m_SwapChain ? m_SwapChain->GetPresentTearingStatus() : RHI::PresentTearingStatus{};
    }

    RHI::FrameOpportunity FirstLightRenderer::WaitForFrameOpportunity(std::uint32_t timeoutMilliseconds) noexcept
    {
        if (!m_SwapChain)
            return RHI::FrameOpportunity::Unavailable;
        // Apply window changes through PrepareFrame before waiting on the resized surface.
        if (m_RenderSurface.IsSuspended() || m_RenderSurface.HasPendingResize())
            return RHI::FrameOpportunity::SurfaceUnavailable;
        return m_SwapChain->WaitForFrameOpportunity(timeoutMilliseconds);
    }

    void FirstLightRenderer::Resize(std::uint32_t width, std::uint32_t height)
    {
        if (!m_bInitialized || m_SwapChain == nullptr)
        {
            return;
        }

        m_RenderSurface.RequestResize(width, height);
        if (width && height)
        {
            m_WindowWidth = width;
            m_WindowHeight = height;
        }
    }

    bool FirstLightRenderer::HandleRawWindowMessage(
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam,
        std::intptr_t& outResult)
    {
        outResult = 0;
        if (m_Desc.m_DebugUI == nullptr)
        {
            return false;
        }

        return m_Desc.m_DebugUI->HandleRawWindowMessage(
            nativeWindowHandle,
            message,
            wParam,
            lParam,
            outResult);
    }

    Ant::Status FirstLightRenderer::Shutdown()
    {
        Ant::Status shutdownStatus = Ant::Status::Success();
        if (m_Device != nullptr)
        {
            try
            {
                m_Device->GetGraphicsQueue().WaitForIdle();
            }
            catch (const std::exception& exception)
            {
                shutdownStatus = Ant::Status::Failure(
                    "renderer shutdown wait failed: " + std::string(exception.what()));
            }
            catch (...)
            {
                shutdownStatus = Ant::Status::Failure(
                    "renderer shutdown wait failed: unknown exception");
            }
        }

        ResetEditorViewportTexture();
        if (m_Desc.m_DebugUI != nullptr)
        {
            m_Desc.m_DebugUI->Shutdown();
        }
        if (m_SceneRenderer != nullptr)
        {
            m_SceneRenderer->Reset();
        }
        m_SceneRenderer.reset();
        if (m_DemoMeshResource != nullptr)
        {
            m_DemoMeshResource->Reset();
        }
        m_DemoMeshResource.reset();
        m_CommandList.reset();
        m_TransientPool.Reset();
        m_OverlayTexture.Reset();
        m_OverlayPipeline.Reset();
        m_OverlayRevision=0;
        m_ProjectRasterPipelines.clear();
        m_ProjectShaderManifestHash = 0;
        m_SwapChain.reset();
        if (m_Device != nullptr && m_Desc.m_bRequireRHIValidation)
        {
            try
            {
                const Ant::Status validationStatus = m_Device->CheckValidationErrors();
                if (shutdownStatus && !validationStatus)
                {
                    shutdownStatus = validationStatus;
                }
            }
            catch (const std::exception& exception)
            {
                if (shutdownStatus)
                {
                    shutdownStatus = Ant::Status::Failure(
                        "renderer shutdown validation failed: " +
                        std::string(exception.what()));
                }
            }
            catch (...)
            {
                if (shutdownStatus)
                {
                    shutdownStatus = Ant::Status::Failure(
                        "renderer shutdown validation failed: unknown exception");
                }
            }
        }
        m_Device.reset();
        m_AdapterName.clear();
        m_LastFrameReport.clear();
        m_Desc = {};
        m_RenderFrame = {};
        m_RenderSurface.Reset();
        m_bInitialized = false;
        m_bSceneDrawnThisFrame = false;
        return shutdownStatus;
    }

    const std::string& FirstLightRenderer::GetAdapterName() const noexcept
    {
        return m_AdapterName;
    }

    std::uint64_t FirstLightRenderer::GetCompletedFrameCount() const noexcept
    {
        return m_RenderFrame.GetFrameIndex();
    }

    std::uint64_t FirstLightRenderer::GetSuspendedFrameCount() const noexcept
    {
        return m_RenderSurface.GetSuspendedFrameCount();
    }

    std::uint64_t FirstLightRenderer::GetAppliedResizeCount() const noexcept
    {
        return m_RenderSurface.GetAppliedResizeCount();
    }

    bool FirstLightRenderer::TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc)
    {
        try
        {
            m_Device = Ant::RHI::CreateDevice(deviceDesc);
            return true;
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to create RHI device: {}", exception.what());
            m_Device.reset();
            return false;
        }
    }

    Ant::Status FirstLightRenderer::InvokeFrameStageHook(
        FirstLightFrameStage stage) const
    {
        if (!m_Desc.m_FrameStageHook)
        {
            return Ant::Status::Success();
        }

        try
        {
            const Ant::Status status = m_Desc.m_FrameStageHook(stage);
            return status
                ? status
                : MakeFrameStageFailure(stage, status.GetError());
        }
        catch (const std::exception& exception)
        {
            return MakeFrameStageFailure(stage, exception.what());
        }
        catch (...)
        {
            return MakeFrameStageFailure(stage, "frame-stage hook threw an unknown exception");
        }
    }
}
