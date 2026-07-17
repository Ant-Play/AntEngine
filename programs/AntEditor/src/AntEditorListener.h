#pragma once

#include "AntEditorDemoScene.h"
#include "AntEditorRunMode.h"
#include "DebugUISystem.h"
#include "EditorContext.h"
#include "EditorPanelRegistry.h"
#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "Logging/Log.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <filesystem>
#include <mutex>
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
            EmitLogColorDemo();

            EditorProjectOpenResult projectOpenResult =
                m_Context.OpenProject(m_RunMode.m_ProjectFile);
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
            std::vector<Ant::Asset::AssetHandle> demoSceneAcquisitions;
            const Ant::Status buildDemoSceneStatus = BuildAntEditorDemoScene(
                m_Context.GetWorld(),
                m_Context.GetAssetManager(),
                demoSceneAcquisitions);
            if (!buildDemoSceneStatus)
            {
                ANT_LOG(LogAntEditor, Error, "{}", buildDemoSceneStatus.GetError());
                return buildDemoSceneStatus;
            }
            m_Context.AdoptWorldAssetAcquisitions(std::move(demoSceneAcquisitions));
            m_Context.GetAssetBrowserModel().Refresh();

            if (m_RunMode.m_bEnableDebugUI)
            {
                m_PanelRegistry = Ant::MakeUnique<EditorPanelRegistry>(m_Context);
                m_PanelRegistry->Register(m_DebugUI);
                ANT_LOG(LogAntEditor, Display, "AntEditor panels registered");
            }

            if (m_RunMode.m_bEnableRenderer)
            {
                return InitRenderer(loop);
            }

            return Ant::Status::Success();
        }

        Ant::Status Tick(Ant::Application::EngineLoop&, double) override
        {
            if (m_Renderer != nullptr)
            {
                const bool bSelectionCleared =
                    m_Context.GetSelection().ClearInvalidSelection(m_Context.GetWorld());
                (void)bSelectionCleared;
                if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame < 2)
                {
                    m_Renderer->Resize(0, 0);
                }
                else if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame == 2)
                {
                    m_Renderer->Resize(1280, 720);
                }
                m_Renderer->RenderFrame();
                if (m_RunMode.m_bSmokeResize)
                {
                    ++m_ResizeSmokeFrame;
                    if (m_ResizeSmokeFrame == 5)
                    {
                        return ValidateResizeSmoke();
                    }
                }
            }

            return Ant::Status::Success();
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            if (m_Renderer != nullptr)
            {
                m_Renderer->Shutdown();
                m_Renderer.reset();
            }

            if (m_PanelRegistry != nullptr)
            {
                m_PanelRegistry->Unregister(m_DebugUI);
                m_PanelRegistry.reset();
            }

            ANT_LOG(LogAntEditor, Display, "AntEditor shutdown complete");
            UninstallDiagnosticsReportHandler();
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
        Ant::Status ValidateResizeSmoke() const
        {
            ANT_CHECK(m_Renderer != nullptr);
            const std::uint64_t suspendedFrames = m_Renderer->GetSuspendedFrameCount();
            const std::uint64_t appliedResizes = m_Renderer->GetAppliedResizeCount();
            const std::uint64_t presentedFrames = m_Renderer->GetCompletedFrameCount();
            const bool bSuccess =
                suspendedFrames == 2 && appliedResizes == 1 && presentedFrames == 3;
            if (!bSuccess)
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "ResizeSmokeResult program=AntEditor success=false suspended={} resizes={} presented={}",
                    suspendedFrames,
                    appliedResizes,
                    presentedFrames);
                return Ant::Status::Failure("AntEditor resize smoke counters did not match");
            }

            ANT_LOG(
                LogAntEditor,
                Display,
                "ResizeSmokeResult program=AntEditor success=true suspended={} resizes={} presented={}",
                suspendedFrames,
                appliedResizes,
                presentedFrames);
            return Ant::Status::Success();
        }

        void EmitLogColorDemo()
        {
            const bool bForceDemoVerbosity = !HasLogAntEditorRuntimeOverride();
            if (bForceDemoVerbosity)
            {
                Ant::Core::LogRegistry::Get().SetVerbosityOverride(
                    "LogAntEditor",
                    Ant::Core::LogVerbosity::VeryVerbose);
            }

            ANT_LOG(LogAntEditor, Display, "Log color demo: Display uses the default foreground");
            ANT_LOG(LogAntEditor, Warning, "Log color demo: Warning should be yellow");
            ANT_LOG(LogAntEditor, Error, "Log color demo: Error should be red");
            ANT_LOG(LogAntEditor, Verbose, "Log color demo: Verbose should be muted gray");
            ANT_LOG(LogAntEditor, VeryVerbose, "Log color demo: VeryVerbose should be muted gray");

            if (bForceDemoVerbosity)
            {
                Ant::Core::LogRegistry::Get().ClearVerbosityOverride("LogAntEditor");
            }
        }

        bool HasLogAntEditorRuntimeOverride() const
        {
            const std::vector<Ant::Core::LogCategorySnapshot> snapshots =
                Ant::Core::LogRegistry::Get().GetCategorySnapshots();
            for (const Ant::Core::LogCategorySnapshot& snapshot : snapshots)
            {
                if (snapshot.m_Name == "LogAntEditor")
                {
                    return snapshot.m_bHasRuntimeOverride;
                }
            }

            return false;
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
            rendererDesc.m_bEnableDebugLayer = false;
            rendererDesc.m_Backend = m_RunMode.m_RHIBackend;
            rendererDesc.m_World = &m_Context.GetWorld();
            rendererDesc.m_AssetManager = &m_Context.GetAssetManager();
            rendererDesc.m_DebugUIIniFilename = "AntEditorDebugUI.ini";
            if (m_RunMode.m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
            }
            rendererDesc.m_ClearColor = Ant::RHI::ClearColor(0.01f, 0.01f, 0.01f, 1.0f);
            if (!m_Renderer->Init(*mainWindow, rendererDesc))
            {
                ANT_LOG(LogAntEditor, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                return Ant::Status::Failure("Failed to initialize first-light renderer");
            }
            return Ant::Status::Success();
        }

        AntEditorRunMode m_RunMode;
        EditorContext m_Context;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        Ant::UniquePtr<EditorPanelRegistry> m_PanelRegistry;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        std::uint32_t m_ResizeSmokeFrame = 0;
        Ant::Core::Debug::DiagnosticsReportHandler m_PreviousDiagnosticsReportHandler = nullptr;
        bool m_bDiagnosticsReportHandlerInstalled = false;
    };
}
