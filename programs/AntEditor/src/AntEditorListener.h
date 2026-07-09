#pragma once

#include "AntEditorDemoScene.h"
#include "AntEditorRunMode.h"
#include "DebugUISystem.h"
#include "EditorContext.h"
#include "EditorPanelRegistry.h"
#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "Logging/Log.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <filesystem>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogAntEditor, Log, VeryVerbose);

namespace Ant::Editor
{
    class AntEditorListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit AntEditorListener(AntEditorRunMode runMode)
            : m_RunMode(runMode)
        {
        }

        void OnInit(Ant::Application::EngineLoop& loop) override
        {
            Ant::Core::Logger::Get().AddSink(
                m_Context.GetLogBufferSink(),
                Ant::Core::LogBacklogReplay::Replay);
            ANT_LOG(LogAntEditor, Display, "AntEditor context created");
            EmitLogColorDemo();

            m_Context.GetAssetBrowserModel().SetRoots({ std::filesystem::path(ANT_EDITOR_ASSET_ROOT) });
            m_Context.GetAssetBrowserModel().Refresh();
            BuildAntEditorDemoScene(m_Context.GetWorld());

            if (m_RunMode.m_bEnableDebugUI)
            {
                m_PanelRegistry = Ant::MakeUnique<EditorPanelRegistry>(m_Context);
                m_PanelRegistry->Register(m_DebugUI);
                ANT_LOG(LogAntEditor, Display, "AntEditor panels registered");
            }

            if (m_RunMode.m_bEnableRenderer)
            {
                InitRenderer(loop);
            }
        }

        void Tick(Ant::Application::EngineLoop&, double) override
        {
            if (m_Renderer != nullptr)
            {
                const bool bSelectionCleared =
                    m_Context.GetSelection().ClearInvalidSelection(m_Context.GetWorld());
                (void)bSelectionCleared;
                m_Renderer->RenderFrame();
            }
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
            if (m_Renderer != nullptr)
            {
                m_Renderer->Resize(width, height);
            }
        }

        [[nodiscard]] bool DidRenderInitializationFail() const noexcept
        {
            return m_bRenderInitializationFailed;
        }

    private:
        void EmitLogColorDemo()
        {
            Ant::Core::LogRegistry::Get().SetVerbosityOverride(
                "LogAntEditor",
                Ant::Core::LogVerbosity::VeryVerbose);

            ANT_LOG(LogAntEditor, Display, "Log color demo: Display uses the default foreground");
            ANT_LOG(LogAntEditor, Warning, "Log color demo: Warning should be yellow");
            ANT_LOG(LogAntEditor, Error, "Log color demo: Error should be red");
            ANT_LOG(LogAntEditor, Verbose, "Log color demo: Verbose should be muted gray");
            ANT_LOG(LogAntEditor, VeryVerbose, "Log color demo: VeryVerbose should be muted gray");

            Ant::Core::LogRegistry::Get().ClearVerbosityOverride("LogAntEditor");
        }

        void InitRenderer(Ant::Application::EngineLoop& loop)
        {
            Ant::Application::IWindow* mainWindow = loop.GetMainWindow();
            if (mainWindow == nullptr)
            {
                ANT_LOG(LogAntEditor, Error, "Cannot initialize renderer without a main window");
                m_bRenderInitializationFailed = true;
                loop.RequestExit();
                return;
            }

            m_Renderer = Ant::MakeUnique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            rendererDesc.m_bEnableDebugLayer = false;
            rendererDesc.m_Backend = m_RunMode.m_RHIBackend;
            rendererDesc.m_World = &m_Context.GetWorld();
            if (m_RunMode.m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
            }
            rendererDesc.m_ClearColor = Ant::RHI::ClearColor(0.01f, 0.01f, 0.01f, 1.0f);
            if (!m_Renderer->Init(*mainWindow, rendererDesc))
            {
                ANT_LOG(LogAntEditor, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                m_bRenderInitializationFailed = true;
                loop.RequestExit();
            }
        }

        AntEditorRunMode m_RunMode;
        EditorContext m_Context;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        Ant::UniquePtr<EditorPanelRegistry> m_PanelRegistry;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        bool m_bRenderInitializationFailed = false;
    };
}
