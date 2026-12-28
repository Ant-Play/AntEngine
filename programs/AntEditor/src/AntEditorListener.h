#pragma once

#include "AntEditorDemoScene.h"
#include "AntEditorRunMode.h"
#include "AntEditorScenePlayback.h"
#include "DebugUISystem.h"
#include "EditorContext.h"
#include "EditorPanelRegistry.h"
#include "EditorProjectBrowser.h"
#include "EditorSceneDocument.h"
#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "ProjectShaderCompiler.h"
#include "Logging/Log.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Serialization/Json.h"
#include "Templates/UniquePtr.h"

#if defined(_WIN32)
#include "../../Common/BgraPpmCapture.h"
#endif

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogAntEditor, Log, VeryVerbose);

namespace Ant::Editor
{
    namespace DiagnosticsReportBridge
    {
        inline std::mutex g_Mutex;
        inline EditorDiagnosticsModel* g_ActiveModel = nullptr;
        inline Ant::Core::Debug::DiagnosticsReportHandler g_PreviousHandler = nullptr;

        inline void HandleAntEditorDiagnosticsReport(const Ant::Core::DiagnosticsReport& report)
        {
            EditorDiagnosticsModel* model = nullptr;
            Ant::Core::Debug::DiagnosticsReportHandler previousHandler = nullptr;
            {
                std::scoped_lock lock(g_Mutex);
                model = g_ActiveModel;
                previousHandler = g_PreviousHandler;
            }

            if (model != nullptr)
            {
                model->AddReport(report);
            }
            if (previousHandler != nullptr)
            {
                previousHandler(report);
            }
        }
    }

    class AntEditorListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit AntEditorListener(AntEditorRunMode runMode)
            : m_RunMode(runMode)
        {
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            InstallDiagnosticsReportHandler();
            Ant::Core::Logger::Get().AddSink(
                m_Context.GetLogBufferSink(),
                Ant::Core::LogBacklogReplay::Replay);
            ANT_LOG(LogAntEditor, Display, "AntEditor context created");

            if (m_RunMode.m_bShowProjectBrowser)
            {
                if (auto* window = loop.GetMainWindow())
                    m_ProjectBrowser.SetWindow(window->GetNativeHandle());
                m_BrowserHandle = m_DebugUI.RegisterPanel(m_ProjectBrowser, 0);
                ANT_LOG(LogAntEditor, Display, "AntEditor project browser ready");
                return InitRenderer(loop);
            }

            EditorProjectOpenResult projectOpenResult =
                m_Context.OpenProject(PathFromUtf8(m_RunMode.m_ProjectFile));
            if (!projectOpenResult.IsValid())
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "Failed to open project {}: {}",
                    m_RunMode.m_ProjectFile,
                    projectOpenResult.GetErrorMessage());
                return Ant::Status::Failure("Failed to open project: " +
                    projectOpenResult.GetErrorMessage());
            }
            ANT_LOG(
                LogAntEditor,
                Display,
                "Project opened: {}",
                m_Context.GetProjectContext().GetProjectName());
            ANT_LOG(
                LogAntEditor,
                Display,
                "Asset Browser registry entries: {} diagnostics={}",
                m_Context.GetAssetBrowserModel().GetEntries().size(),
                m_Context.GetAssetBrowserModel().GetDiagnosticsCount());
            if (IsRenderSmoke())
            {
                std::vector<Ant::Asset::AssetHandle> acquisitions;
                const auto demo = BuildAntEditorDemoScene(m_Context.GetWorld(), m_Context.GetAssetManager(), acquisitions);
                if (!demo) return demo;
                m_Context.AdoptWorldAssetAcquisitions(std::move(acquisitions));
                m_Context.GetAssetBrowserModel().Refresh();
            }
            else
            {
                const auto startup = m_Context.GetDocument().OpenStartup();
                if (!startup)
                {
                    ANT_LOG(LogAntEditor, Error, "Failed to open startup scene: {}", startup.GetError());
                    return startup;
                }
                const auto& path = m_Context.GetDocument().GetPath();
                ANT_LOG(LogAntEditor, Display, "Scene document opened: {} actors={}",
                    path.empty() ? "Untitled" : path.filename().string(), m_Context.GetWorld().GetActorCount());
            }

            if (m_RunMode.m_PlaySmokeScene)
            {
                const auto open = m_Context.GetDocument().Open(*m_RunMode.m_PlaySmokeScene);
                if (!open)
                {
                    return open;
                }
            }

            if (m_RunMode.m_bEnableDebugUI || m_RunMode.m_PlaySmokeScene)
            {
                m_PanelRegistry = Ant::MakeUnique<EditorPanelRegistry>(m_Context);
            }
            if (m_RunMode.m_bEnableDebugUI)
            {
                m_PanelRegistry->Register(m_DebugUI);
                ANT_LOG(LogAntEditor, Display, "AntEditor panels registered");
            }
            if (m_RunMode.m_PlaySmokeScene)
            {
                if (!m_PanelRegistry->RequestScenePlay(EditorScenePlayAction::PlaySaved))
                {
                    return Ant::Status::Failure("Could not request playback of the active scene");
                }
                m_PlaySmokeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(25);
            }

            if (m_RunMode.m_bEnableRenderer)
            {
                return InitRenderer(loop);
            }

            return Ant::Status::Success();
        }

        Ant::Status Tick(Ant::Application::EngineLoop& loop, double seconds) override
        {
            if (m_RunMode.m_bShowProjectBrowser)
            {
                auto request = m_ProjectBrowser.TakeRequest();
                if (m_RunMode.m_StartupSmokeProject && m_BrowserFrames > 0)
                    request = EditorProjectBrowser::Request{PathFromUtf8(*m_RunMode.m_StartupSmokeProject)};
                if (request)
                {
                    const auto status = EditorProjectBrowser::Activate(m_Context, *request);
                    if (!status)
                    {
                        if (m_RunMode.m_StartupSmokeProject) return status;
                        m_ProjectBrowser.ReportError(status.GetError());
                    }
                    else
                    {
                        // Renderer initialization depends on the chosen project's lighting,
                        // shader directory and content roots. Keep the same editor window.
                        if (auto shutdown = m_Renderer->Shutdown(); !shutdown) return shutdown;
                        m_Renderer.reset();
                        // The new renderer owns a fresh frame sequence starting at one.
                        m_RenderSmokeTracker = {};
                        (void)m_DebugUI.UnregisterPanel(m_BrowserHandle);
                        m_RunMode.m_bShowProjectBrowser = false;
                        m_PanelRegistry = Ant::MakeUnique<EditorPanelRegistry>(m_Context);
                        m_PanelRegistry->Register(m_DebugUI);
                        ANT_LOG(LogAntEditor, Display, "Project opened: {}",
                            m_Context.GetProjectContext().GetProjectName());
                        ANT_LOG(LogAntEditor, Display, "AntEditor panels registered");
                        if (auto init = InitRenderer(loop); !init) return init;
                    }
                }
                ++m_BrowserFrames;
            }

            if (const auto play = m_Context.TickPlay(seconds); !play)
            {
                if (m_PanelRegistry) m_PanelRegistry->SetScenePlayStatus({EditorScenePlayPhase::Failed, play.GetError()});
                ANT_LOG(LogAntEditor, Warning, "Viewport Play stopped: {}", play.GetError());
            }
            if (m_Renderer != nullptr)
            {
                const auto now = std::chrono::steady_clock::now();
                if (now >= m_NextShaderRefresh)
                {
                    m_NextShaderRefresh = now + std::chrono::seconds(1);
                    const auto status = m_Renderer->ReloadProjectShaders();
                    const auto message = status ? std::string{} : status.GetError();
                    if (!message.empty() && message != m_LastShaderLoadError)
                        ANT_LOG(LogAntEditor, Warning, "Project shader rebuild failed: {}", message);
                    m_LastShaderLoadError = message;
                }
                const bool bSelectionCleared =
                    m_Context.GetSelection().ClearInvalidSelection(m_Context.GetWorld());
                (void)bSelectionCleared;
                m_Renderer->SetSceneWorld(&m_Context.GetViewportWorld());
                m_Renderer->SetEditorView(m_Context.GetEditorView());
                m_Renderer->SetScenePreview(m_Context.GetLightingView(), m_Context.IsPlaying()
                    ? Ant::Scene::ActorHandle{} : m_Context.GetSelection().GetSelectedActor());
                if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame == 0)
                {
                    m_Renderer->Resize(960, 540);
                }
                else if (m_RunMode.m_bSmokeResize &&
                    (m_ResizeSmokeFrame == 1 || m_ResizeSmokeFrame == 2))
                {
                    m_Renderer->Resize(0, 0);
                }
                else if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame == 3)
                {
                    m_Renderer->Resize(1280, 720);
                }
                const Ant::Status frameStatus = m_RenderSmokeTracker.Tick(*m_Renderer);
                if (!frameStatus)
                {
                    return frameStatus;
                }
                if (m_RunMode.m_bSmokeResize)
                {
                    ++m_ResizeSmokeFrame;
                    if (m_ResizeSmokeFrame == 6)
                    {
                        const Ant::Status resizeStatus = ValidateResizeSmoke();
                        if (!resizeStatus)
                        {
                            m_RenderSmokeTracker.Fail(resizeStatus);
                        }
                        return resizeStatus;
                    }
                }
            }

            if (m_PendingClose.IsValid() && m_PanelRegistry)
            {
                if (auto decision = m_PanelRegistry->TakeCloseDecision())
                {
                    auto& scenes=m_Context.GetDocument();
                    if (*decision && scenes.HasDirtyBackgroundTab())
                    {
                        // The prompt approved only the front document. Visit every other dirty
                        // document before letting the platform close the window.
                        const auto closed=scenes.CloseTab(scenes.GetSceneId(),true);
                        if (closed && !scenes.IsDirty())
                            for (const auto& tab:scenes.Tabs())
                                if (tab.m_bDirty && !tab.m_bActive)
                                {
                                    (void)scenes.SwitchTab(tab.m_Scene);
                                    break;
                                }
                        if (closed && scenes.IsDirty() && m_PanelRegistry->BeginClosePrompt())
                            return Ant::Status::Success();
                        *decision=false;
                    }
                    const auto resolved = loop.ResolveDeferredClose(std::exchange(m_PendingClose, {}),
                        *decision ? Ant::Application::CloseResolution::Allow : Ant::Application::CloseResolution::Cancel);
                    if (resolved == Ant::Application::CloseResolutionStatus::AppliedAllow)
                        return Ant::Status::Success();
                    if (resolved != Ant::Application::CloseResolutionStatus::AppliedCancel)
                        return Ant::Status::Failure("Could not resolve the pending editor close request");
                }
            }
            TickScenePlayback(loop);
            UpdateRecoverySnapshot();
            return Ant::Status::Success();
        }

        Ant::Application::CloseDecision OnCloseRequested(Ant::Application::EngineLoop&,
            Ant::Application::IWindow&, Ant::Application::CloseRequestId request, Ant::Application::CloseReason reason) override
        {
            using Ant::Application::CloseDecision;
            if (reason == Ant::Application::CloseReason::MaxFrames && m_RunMode.m_ViewportCapture && !m_bViewportCaptureAttempted)
            {
                m_bViewportCaptureAttempted = true;
                const auto capture = CaptureEditorViewport();
                if (!capture)
                {
                    ANT_LOG(LogAntEditor, Error, "Editor viewport capture failed: {}", capture.GetError());
                    m_RenderSmokeTracker.Fail(capture);
                }
            }
            m_Context.StopPlay();
            auto& scenes=m_Context.GetDocument();
            if (!scenes.IsDirty() && scenes.HasDirtyBackgroundTab())
            {
                for (const auto& tab:scenes.Tabs())
                    if (tab.m_bDirty && !tab.m_bActive)
                    {
                        if (!scenes.SwitchTab(tab.m_Scene)) return CloseDecision::Cancel;
                        break;
                    }
            }
            if (!scenes.IsDirty()) return CloseDecision::Allow;
            if (reason == Ant::Application::CloseReason::FatalShutdown)
            {
                const auto recovery = m_Context.GetDocument().WriteRecovery();
                if (!recovery) ANT_LOG(LogAntEditor, Error, "Recovery snapshot failed: {}", recovery.GetError());
                return CloseDecision::Allow;
            }
            if (!m_Renderer || !m_PanelRegistry || !m_PanelRegistry->BeginClosePrompt()) return CloseDecision::Cancel;
            m_PendingClose = request;
            return CloseDecision::Defer;
        }

        bool OnInput(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
                     const Ant::Application::InputEvent& event) override
        {
            if (m_Renderer && !m_RenderSettings.m_Presets.empty() &&
                event.m_Type == Ant::Application::InputEventType::KeyDown && event.m_Key.m_KeyCode == 0x75 &&
                !event.m_Key.m_bIsRepeat)
            {
                m_RenderSettings.NextPreset();
                m_Renderer->SetSceneLighting(m_RenderSettings.m_Lighting);
                return true;
            }
            return m_Context.HandlePlayInput(event);
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            const bool bRendererWasInitialized = m_bRendererInitialized;
            const bool bTonemapSupported = m_Renderer && m_Renderer->SupportsHdrPostProcess();
            if (m_RunMode.m_ViewportCapture && !m_bViewportCaptureAttempted && m_RenderSmokeTracker.GetStatus())
            {
                auto missing = Ant::Status::Failure("Editor exited before the --max-frames viewport capture point");
                ANT_LOG(LogAntEditor, Error, "{}", missing.GetError());
                m_RenderSmokeTracker.Fail(std::move(missing));
            }
            if (m_Renderer != nullptr)
            {
                if (m_RunMode.m_bCaptureFrameReport && !m_bViewportFrameReportEmitted && !m_Renderer->GetLastFrameReport().empty())
                    ANT_LOG(LogAntEditor, Display, "AntRenderFrameReport {}", m_Renderer->GetLastFrameReport());
                const Ant::Status shutdownStatus = m_Renderer->Shutdown();
                if (!shutdownStatus)
                {
                    m_RenderSmokeTracker.Fail(shutdownStatus);
                }
                m_Renderer.reset();
            }

            if (m_RunMode.m_bShowProjectBrowser)
                (void)m_DebugUI.UnregisterPanel(m_BrowserHandle);
            if (m_PanelRegistry != nullptr)
            {
                m_PanelRegistry->Unregister(m_DebugUI);
                m_PanelRegistry.reset();
            }

            ANT_LOG(LogAntEditor, Display, "AntEditor shutdown complete");
            if (!m_RunMode.m_PlaySmokeScene)
            {
                FinalizeRenderSmoke(bRendererWasInitialized, bTonemapSupported);
            }
            UninstallDiagnosticsReportHandler();
        }

        [[nodiscard]] const Ant::Status& GetFinalStatus() const noexcept
        {
            return m_FinalStatus;
        }

        Ant::Application::NativeWindowMessageResult OnRawWindowMessage(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam) override
        {
            if (m_Renderer == nullptr)
            {
                return Ant::Application::NativeWindowMessageResult::Unhandled();
            }

            std::intptr_t result = 0;
            if (!m_Renderer->HandleRawWindowMessage(
                    nativeWindowHandle,
                    message,
                    wParam,
                    lParam,
                    result))
            {
                return Ant::Application::NativeWindowMessageResult::Unhandled();
            }

            return Ant::Application::NativeWindowMessageResult::Handled(result);
        }

        void OnWindowResize(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            std::uint32_t width,
            std::uint32_t height) override
        {
            if (m_Renderer != nullptr && !m_RunMode.m_bSmokeResize)
            {
                m_Renderer->Resize(width, height);
            }
        }

    private:
        static std::filesystem::path PathFromUtf8(std::string_view text)
        {
            return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
        }

        void UpdateRecoverySnapshot()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now < m_NextRecoveryCheck) return;
            m_NextRecoveryCheck = now + std::chrono::minutes(2);
            const auto& doc = m_Context.GetDocument();
            const auto revision = m_Context.GetWorld().GetMutationRevision();
            if (!doc.IsDirty() || (doc.GetSceneId() == m_RecoveryScene && revision == m_RecoveryRevision)) return;
            const auto saved = m_Context.GetDocument().WriteRecovery();
            if (saved)
            {
                m_RecoveryScene = doc.GetSceneId();
                m_RecoveryRevision = revision;
            }
            else ANT_LOG(LogAntEditor, Error, "Recovery snapshot failed: {}", saved.GetError());
        }

        Ant::Status ValidateResizeSmoke() const
        {
            ANT_CHECK(m_Renderer != nullptr);
            const std::uint64_t suspendedFrames = m_Renderer->GetSuspendedFrameCount();
            const std::uint64_t appliedResizes = m_Renderer->GetAppliedResizeCount();
            const std::uint64_t presentedFrames = m_Renderer->GetCompletedFrameCount();
            const bool bSuccess =
                suspendedFrames == 2 && appliedResizes == 2 && presentedFrames == 4;
            if (!bSuccess)
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "ResizeRecoveryResult program=AntEditor success=false suspended={} applied={} presented={}",
                    suspendedFrames,
                    appliedResizes,
                    presentedFrames);
                return Ant::Status::Failure("AntEditor resize smoke counters did not match");
            }
            ANT_LOG(
                LogAntEditor,
                Display,
                "ResizeRecoveryResult program=AntEditor success=true suspended={} applied={} presented={}",
                suspendedFrames,
                appliedResizes,
                presentedFrames);
            return Ant::Status::Success();
        }

        void TickScenePlayback(Ant::Application::EngineLoop& loop)
        {
            if (!m_PanelRegistry)
            {
                return;
            }

            const auto report = [this]
            {
                const auto& status = m_PanelRegistry->GetScenePlayStatus();
                if (m_LastPlayPhase == status.m_Phase)
                {
                    return;
                }
                m_LastPlayPhase = status.m_Phase;
                if (status.m_Phase == EditorScenePlayPhase::Failed)
                {
                    ANT_LOG(LogAntEditor, Error, "Scene play phase={}: {}",
                        ScenePlayPhaseName(status.m_Phase), status.m_Message);
                }
                else
                {
                    ANT_LOG(LogAntEditor, Display, "Scene play phase={}: {}",
                        ScenePlayPhaseName(status.m_Phase), status.m_Message);
                }
                if (!m_RunMode.m_PlaySmokeScene && !status.m_TaskId.IsZero() &&
                    (status.m_Phase == EditorScenePlayPhase::Completed || status.m_Phase == EditorScenePlayPhase::Failed ||
                     status.m_Phase == EditorScenePlayPhase::Canceled))
                    std::cout << "AntEditorPlayResult " << m_ScenePlayback.DescribeResult(status) << '\n';
            };

            report();
            if (m_PanelRegistry->TakeScenePlayCancel())
            {
                m_ScenePlayback.Cancel();
                m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                report();
            }
            if (const auto request = m_PanelRegistry->TakeScenePlayRequest())
            {
                const bool smoke = m_RunMode.m_PlaySmokeScene.has_value();
                m_ScenePlayback.Start(*request,
                    smoke ? Ant::RHI::RHIBackendType::Null : m_RunMode.m_RHIBackend,
                    smoke ? 2u : 0u, !smoke && m_RunMode.m_bRequireRHIValidation);
                m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                report();
            }
            m_ScenePlayback.Poll();
            if (m_PanelRegistry->GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Cooking ||
                m_PanelRegistry->GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Running)
            {
                const auto phase = m_ScenePlayback.GetStatus().m_Phase;
                if (m_RunMode.m_PlaySmokeScene && std::chrono::steady_clock::now() >= m_PlaySmokeDeadline &&
                    (phase == EditorScenePlayPhase::Cooking || phase == EditorScenePlayPhase::Running))
                {
                    m_ScenePlayback.AbortSmoke();
                }
                if (m_PanelRegistry->GetScenePlayStatus().m_Phase != m_ScenePlayback.GetStatus().m_Phase)
                {
                    m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                    report();
                }
            }

            if (m_RunMode.m_PlaySmokeScene)
            {
                const auto& status = m_PanelRegistry->GetScenePlayStatus();
                if (status.m_Phase == EditorScenePlayPhase::Completed || status.m_Phase == EditorScenePlayPhase::Failed)
                {
                    std::cout << "AntEditorPlayResult " << m_ScenePlayback.DescribeResult(status) << '\n';
                    if (status.m_Phase == EditorScenePlayPhase::Failed)
                    {
                        m_FinalStatus = Ant::Status::Failure(status.m_Message);
                    }
                    loop.RequestExit();
                }
                else
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            }
        }

        [[nodiscard]] bool IsRenderSmoke() const noexcept
        {
            return m_RunMode.m_bSmokeRender || m_RunMode.m_bSmokeResize;
        }

        Ant::Status CaptureEditorViewport()
        {
#if defined(_WIN32)
            if (!m_Renderer)
                return Ant::Status::Failure("The editor viewport renderer is unavailable");
            const auto source = m_Renderer->GetLastEditorViewportCaptureSource();
            if (!source.m_Texture || source.m_Texture->GetDesc().m_Format != Ant::RHI::Format::B8G8R8A8Unorm)
                return Ant::Status::Failure("No completed BGRA8 editor viewport is available");

            try
            {
                const auto image = Ant::D3D12::ReadbackTexturePixels(*source.m_Texture);
                const auto stats = Ant::Program::WriteBgra8Ppm(PathFromUtf8(*m_RunMode.m_ViewportCapture), image);
                const auto projectFile = m_Context.GetProjectContext().GetProjectFile().u8string();
                using Ant::Json::Value;
                const auto capture = Ant::Json::Write(Value::FromObject({
                    {"target", Value::FromString("editorViewport")},
                    {"frame", Value::FromUInt64(source.m_Frame)},
                    {"projectFile", Value::FromString(std::string(projectFile.begin(), projectFile.end()))},
                    {"file", Value::FromString(*m_RunMode.m_ViewportCapture)},
                    {"width", Value::FromUInt64(image.m_Width)}, {"height", Value::FromUInt64(image.m_Height)},
                    {"pixelsDifferentFromFirst", Value::FromUInt64(stats.m_PixelsDifferentFromFirst)},
                }), false);
                ANT_LOG(LogAntEditor, Display, "AntEditorViewportCapture {}", capture);
                if (m_RunMode.m_bCaptureFrameReport && !source.m_FrameReport.empty())
                {
                    ANT_LOG(LogAntEditor, Display, "AntRenderFrameReport {}", source.m_FrameReport);
                    m_bViewportFrameReportEmitted = true;
                }
                return Ant::Status::Success();
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(error.what());
            }
#else
            return Ant::Status::Failure("Editor viewport capture requires Windows and D3D12");
#endif
        }

        void FinalizeRenderSmoke(bool bRendererWasInitialized, bool bTonemapSupported)
        {
            if (!IsRenderSmoke() && bRendererWasInitialized && m_RunMode.m_MaxFrames > 0)
            {
                const auto& summary = m_RenderSmokeTracker.GetSummary();
                ANT_LOG(LogAntEditor, Display, "Project scene rendered frames={} presented={} draws={} passes={}",
                    summary.m_Frames, summary.m_Presented, summary.m_Draws, summary.m_Passes);
            }
            if (!IsRenderSmoke() || m_bSmokeResultEmitted)
            {
                m_FinalStatus = m_RenderSmokeTracker.GetStatus();
                return;
            }
            m_bSmokeResultEmitted = true;

            if (!bRendererWasInitialized)
            {
                m_RenderSmokeTracker.Fail(Ant::Status::Failure(
                    "render smoke renderer did not initialize"));
            }

            const std::uint64_t expectedFrames = m_RunMode.m_bSmokeResize
                ? (m_RunMode.m_MaxFrames >= 2 ? m_RunMode.m_MaxFrames - 2 : 0)
                : m_RunMode.m_MaxFrames;
            const Ant::Render::RenderDrawCounts expectedDrawCounts{
                .m_Surface = expectedFrames * 2,
                .m_Shadow = 0,
                .m_Composite = bTonemapSupported ? expectedFrames : 0,
            };
            const std::uint64_t expectedPasses = expectedFrames *
                (1u + (m_RunMode.m_bEnableDebugUI ? 1u : 0u) + (bTonemapSupported ? 1u : 0u));
            (void)m_RenderSmokeTracker.Validate(
                expectedFrames,
                expectedFrames,
                expectedDrawCounts.m_Surface + expectedDrawCounts.m_Composite,
                expectedPasses,
                expectedDrawCounts);

            m_FinalStatus = m_RenderSmokeTracker.GetStatus();
            const Ant::Render::RenderSmokeSummary& summary =
                m_RenderSmokeTracker.GetSummary();
            if (m_FinalStatus)
            {
                ANT_LOG(
                    LogAntEditor,
                    Display,
                    "SmokeResult program=AntEditor success=true frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
            else
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "SmokeResult program=AntEditor success=false frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
        }

        void InstallDiagnosticsReportHandler()
        {
            if (m_bDiagnosticsReportHandlerInstalled)
            {
                return;
            }

            m_PreviousDiagnosticsReportHandler =
                Ant::Core::Debug::GetDiagnosticsReportHandler();
            {
                std::scoped_lock lock(DiagnosticsReportBridge::g_Mutex);
                DiagnosticsReportBridge::g_ActiveModel = &m_Context.GetDiagnosticsModel();
                DiagnosticsReportBridge::g_PreviousHandler = m_PreviousDiagnosticsReportHandler;
            }
            Ant::Core::Debug::SetDiagnosticsReportHandler(
                &DiagnosticsReportBridge::HandleAntEditorDiagnosticsReport);
            m_bDiagnosticsReportHandlerInstalled = true;
        }

        void UninstallDiagnosticsReportHandler()
        {
            if (!m_bDiagnosticsReportHandlerInstalled)
            {
                return;
            }

            Ant::Core::Debug::SetDiagnosticsReportHandler(m_PreviousDiagnosticsReportHandler);
            {
                std::scoped_lock lock(DiagnosticsReportBridge::g_Mutex);
                if (DiagnosticsReportBridge::g_ActiveModel == &m_Context.GetDiagnosticsModel())
                {
                    DiagnosticsReportBridge::g_ActiveModel = nullptr;
                    DiagnosticsReportBridge::g_PreviousHandler = nullptr;
                }
            }
            m_PreviousDiagnosticsReportHandler = nullptr;
            m_bDiagnosticsReportHandlerInstalled = false;
        }

        Ant::Status InitRenderer(Ant::Application::EngineLoop& loop)
        {
            Ant::Application::IWindow* mainWindow = loop.GetMainWindow();
            if (mainWindow == nullptr)
            {
                ANT_LOG(LogAntEditor, Error, "Cannot initialize renderer without a main window");
                return Ant::Status::Failure("Cannot initialize renderer without a main window");
            }

            m_Renderer = Ant::MakeUnique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            try
            {
                if (!m_RunMode.m_bShowProjectBrowser)
                    m_RenderSettings = Ant::Render::ReadProjectRenderSettings(
                        m_Context.GetProjectContext().GetProjectRoot());
                if (m_RunMode.m_ScreenAntialiasing)
                    m_RenderSettings.m_ScreenAntialiasing = *m_RunMode.m_ScreenAntialiasing;
                rendererDesc.m_RenderSettings = m_RenderSettings;
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(error.what());
            }
            rendererDesc.m_bEnableDebugLayer = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_bRequireRHIValidation = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_Backend = m_RunMode.m_RHIBackend;
            rendererDesc.m_World = &m_Context.GetWorld();
            rendererDesc.m_ProjectShaderRoot = m_Context.GetProjectContext().GetProjectRoot();
            rendererDesc.m_BuildProjectShaders = [](const auto& projectRoot, const auto& shaderDirectory)
            {
                return Ant::Render::BuildProjectShaderPack(projectRoot, shaderDirectory, shaderDirectory);
            };
            rendererDesc.m_bCaptureFrameReport = m_RunMode.m_bCaptureFrameReport;
#if defined(_WIN32)
            if (m_RunMode.m_WindowCapture)
            {
                rendererDesc.m_BeforePresent = [this](std::uint64_t, Ant::RHI::IRHISwapChain& swapChain)
                {
                    if (++m_WindowFrames != m_RunMode.m_MaxFrames) return;
                    const auto image = Ant::D3D12::ReadbackBackBufferPixels(swapChain);
                    (void)Ant::Program::WriteBgra8Ppm(PathFromUtf8(*m_RunMode.m_WindowCapture), image);
                };
            }
#endif
            rendererDesc.m_AssetManager = &m_Context.GetViewportAssetResolver();
            rendererDesc.m_DebugUIIniFilename = "AntEditorDebugUI.ini";
            if (m_RunMode.m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
            }
            rendererDesc.m_ClearColor = Ant::RHI::ClearColor(0.01f, 0.01f, 0.01f, 1.0f);
            if (m_RunMode.m_SmokeFailureStage.has_value())
            {
                const Ant::Render::FirstLightFrameStage failureStage =
                    *m_RunMode.m_SmokeFailureStage;
                rendererDesc.m_FrameStageHook =
                    [failureStage](Ant::Render::FirstLightFrameStage stage)
                    {
                        if (stage != failureStage)
                        {
                            return Ant::Status::Success();
                        }
                        return Ant::Status::Failure(
                            "injected smoke failure stage=" +
                            std::string(Ant::Render::GetFirstLightFrameStageToken(stage)));
                    };
            }
            if (!m_Renderer->Init(*mainWindow, rendererDesc))
            {
                ANT_LOG(LogAntEditor, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                return Ant::Status::Failure("Failed to initialize first-light renderer");
            }
            if (m_RunMode.m_bShowProjectBrowser) m_ProjectBrowser.ConfigureFonts();
            m_bRendererInitialized = true;
            return Ant::Status::Success();
        }

        AntEditorRunMode m_RunMode;
        bool m_bViewportCaptureAttempted = false;
        bool m_bViewportFrameReportEmitted = false;
        Ant::Render::ProjectRenderSettings m_RenderSettings;
        EditorScenePlayback m_ScenePlayback;
        EditorScenePlayPhase m_LastPlayPhase = EditorScenePlayPhase::Idle;
        std::chrono::steady_clock::time_point m_PlaySmokeDeadline;
        Ant::Application::CloseRequestId m_PendingClose;
        std::chrono::steady_clock::time_point m_NextRecoveryCheck = std::chrono::steady_clock::now() + std::chrono::minutes(2);
        std::chrono::steady_clock::time_point m_NextShaderRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        std::string m_LastShaderLoadError;
        Ant::Guid m_RecoveryScene;
        std::uint64_t m_RecoveryRevision = 0;
        EditorContext m_Context;
        EditorProjectBrowser m_ProjectBrowser;
        Ant::DebugUI::DebugUIPanelHandle m_BrowserHandle = 0;
        std::uint32_t m_BrowserFrames = 0;
        std::uint32_t m_WindowFrames = 0;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        Ant::UniquePtr<EditorPanelRegistry> m_PanelRegistry;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        Ant::Render::RenderSmokeTracker m_RenderSmokeTracker;
        Ant::Status m_FinalStatus = Ant::Status::Success();
        std::uint32_t m_ResizeSmokeFrame = 0;
        Ant::Core::Debug::DiagnosticsReportHandler m_PreviousDiagnosticsReportHandler = nullptr;
        bool m_bDiagnosticsReportHandlerInstalled = false;
        bool m_bRendererInitialized = false;
        bool m_bSmokeResultEmitted = false;
    };
}
