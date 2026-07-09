#include "EngineLoop.h"
#include "Logging/Log.h"
#include "Logging/LogCommand.h"
#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Misc/Version.h"
#include "Math/Vector.h"
#include "Memory/Memory.h"
#include "FirstLightRenderer.h"
#include "StaticMeshAsset.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"
#include "World.h"

#include "SandboxDemoScene.h"
#include "SandboxDynamicScene.h"
#include "SandboxRunMode.h"

#include <cstdint>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

#include "NullRHI.h"

#if defined(_WIN32)
#include "D3D12RHI.h"

#include <imgui.h>
#endif

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    std::atomic_uint64_t g_DiagnosticsReportSequence{1};

    std::string_view GetDiagnosticsReportFileStem(
        Ant::Core::DiagnosticsReportKind kind) noexcept
    {
        switch (kind)
        {
        case Ant::Core::DiagnosticsReportKind::Ensure:
            return "ensure";
        case Ant::Core::DiagnosticsReportKind::Fatal:
            return "fatal";
        }

        return "diagnostic";
    }

    std::filesystem::path MakeDiagnosticsReportPath(
        const Ant::Core::DiagnosticsReport& report)
    {
        constexpr const char* DiagnosticsReportDirectory = "Saved/Diagnostics";
        const std::uint64_t sequence =
            g_DiagnosticsReportSequence.fetch_add(1, std::memory_order_relaxed);
        const auto timestamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
        const std::string fileName =
            std::to_string(timestamp) +
            "-" +
            std::string(GetDiagnosticsReportFileStem(report.m_Kind)) +
            "-" +
            std::to_string(sequence) +
            ".txt";
        return std::filesystem::path(DiagnosticsReportDirectory) / fileName;
    }

    void WriteSandboxDiagnosticsReport(const Ant::Core::DiagnosticsReport& report)
    {
        const std::filesystem::path reportPath = MakeDiagnosticsReportPath(report);
        if (!Ant::Core::WriteDiagnosticsReport(report, reportPath))
        {
            std::cerr << "[Error][LogSandbox] Failed to write diagnostics report: "
                      << reportPath.string() << '\n';
        }
    }

    class SandboxFirstLightPanel final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        std::string_view GetName() const noexcept override
        {
            return "AntEngine First Light";
        }

        void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
        {
#if defined(_WIN32)
            ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.78f);

            constexpr ImGuiWindowFlags overlayFlags =
                ImGuiWindowFlags_NoDecoration |
                ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing |
                ImGuiWindowFlags_NoNav;

            if (ImGui::Begin("AntEngine First Light", nullptr, overlayFlags))
            {
                ImGui::TextUnformatted("AntEngine First Light");
                ImGui::Separator();
                ImGui::Text("Frame: %llu", static_cast<unsigned long long>(context.m_FrameIndex));
                ImGui::Text("Back buffer: %u", context.m_BackBufferIndex);
                ImGui::Text("Adapter: %.*s",
                    static_cast<int>(context.m_AdapterName.size()),
                    context.m_AdapterName.data());
            }
            ImGui::End();
#else
            (void)context;
#endif
        }
    };

    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        SandboxListener(
            bool bEnableRenderer,
            bool bEnableDebugUI,
            bool bEnableDynamicScene,
            Ant::RHI::RHIBackendType rhiBackend)
            : m_bEnableRenderer(bEnableRenderer)
            , m_bEnableDebugUI(bEnableDebugUI)
            , m_bEnableDynamicScene(bEnableDynamicScene)
            , m_RHIBackend(rhiBackend)
        {
        }

        void Tick(Ant::Application::EngineLoop&, double deltaSeconds) override
        {
            if (m_Renderer)
            {
                if (m_bEnableDynamicScene)
                {
                    Ant::Sandbox::TickSandboxDynamicScene(m_World, m_DynamicSceneState, deltaSeconds);
                }
                m_Renderer->RenderFrame();
            }
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            if (m_Renderer)
            {
                m_Renderer->Shutdown();
                m_Renderer.reset();
            }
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

        void OnInitRender(Ant::Application::EngineLoop& loop)
        {
            if (!m_bEnableRenderer)
            {
                return;
            }

            Ant::Application::IWindow* mainWindow = loop.GetMainWindow();
            if (mainWindow == nullptr)
            {
                ANT_LOG(LogSandbox, Error, "Cannot initialize renderer without a main window");
                loop.RequestExit();
                return;
            }

            m_Renderer = Ant::MakeUnique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            rendererDesc.m_bEnableDebugLayer = false;
            rendererDesc.m_Backend = m_RHIBackend;
            rendererDesc.m_World = &m_World;
            rendererDesc.m_DebugUIIniFilename = "AntSandboxDebugUI.ini";
            if (m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
                m_FirstLightPanelHandle = m_DebugUI.RegisterPanel(m_FirstLightPanel);
            }
            if (!m_Renderer->Init(*mainWindow, rendererDesc))
            {
                ANT_LOG(LogSandbox, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                m_bRenderInitializationFailed = true;
                loop.RequestExit();
            }
        }

        void OnInit(Ant::Application::EngineLoop& loop) override
        {
            const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
            const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

            ANT_LOG(
                LogSandbox,
                Display,
                "{} {}",
                Ant::Core::GetEngineName(),
                Ant::Core::GetEngineVersion());
            ANT_LOG(LogSandbox, Display, "Vector3 dot: {}", left.Dot(right));

            if (m_bEnableRenderer)
            {
                BuildDemoScene();
            }
            OnInitRender(loop);
        }

        bool DidRenderInitializationFail() const noexcept
        {
            return m_bRenderInitializationFailed;
        }

    private:
        void BuildDemoScene()
        {
            m_DemoMeshAsset = Ant::Sandbox::BuildSandboxDemoScene(
                m_World,
                m_DynamicSceneState);
        }

        Ant::Scene::World m_World;
        Ant::Sandbox::SandboxDynamicSceneState m_DynamicSceneState;
        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> m_DemoMeshAsset;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        SandboxFirstLightPanel m_FirstLightPanel;
        Ant::DebugUI::DebugUIPanelHandle m_FirstLightPanelHandle = 0;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        bool m_bEnableRenderer = true;
        bool m_bEnableDebugUI = false;
        bool m_bEnableDynamicScene = false;
        Ant::RHI::RHIBackendType m_RHIBackend = Ant::RHI::RHIBackendType::Default;
        bool m_bRenderInitializationFailed = false;
    };
}

int main(int argc, char** argv)
{
    try
    {
#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();
        Ant::Core::Debug::SetDiagnosticsReportHandler(WriteSandboxDiagnosticsReport);

        const Ant::Sandbox::SandboxRunMode runMode = Ant::Sandbox::ResolveSandboxRunMode(argc, argv);
        if (!runMode.m_LogCommands.empty())
        {
            const Ant::Result<Ant::Core::LogCommandOutput, std::string> logCommandResult =
                Ant::Core::ApplyLogCommandList(runMode.m_LogCommands);
            if (!logCommandResult)
            {
                ANT_LOG(LogSandbox, Error, "Invalid --log-cmds: {}", logCommandResult.GetError());
                return 1;
            }
        }

        int result = 0;
        bool bRenderInitializationFailed = false;
        {
            SandboxListener listener(
                runMode.m_bEnableRenderer,
                runMode.m_bEnableDebugUI,
                runMode.m_bEnableDynamicScene,
                runMode.m_RHIBackend);

            Ant::Application::EngineLoopDesc desc;
            desc.m_MainWindowDesc.m_Title = "AntEngine Sandbox";
            desc.m_MainWindowDesc.m_Width = 1280;
            desc.m_MainWindowDesc.m_Height = 720;
            desc.m_Listener = &listener;
            desc.m_MaxFrames = runMode.m_MaxFrames;

            Ant::Application::EngineLoop engineLoop;
            result = engineLoop.Run(desc);
            bRenderInitializationFailed = listener.DidRenderInitializationFail();
        }

        Ant::Memory::DumpMemorySummaryToLog("Shutdown memory summary");
        Ant::Core::Logger::Get().Flush();
        if (bRenderInitializationFailed)
        {
            return 1;
        }

        return result;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "[Error][LogSandbox] Unhandled exception: " << exception.what() << '\n';
        return 1;
    }
}
