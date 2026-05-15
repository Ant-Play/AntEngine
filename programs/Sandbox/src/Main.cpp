#include <Ant/Application/EngineLoop.h>
#include <Ant/Core/Log.h>
#include <Ant/Core/Version.h>
#include <Ant/Math/Vector.h>
#include <Ant/Renderer/FirstLightRenderer.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string_view>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    bool HasArgument(int argc, char** argv, std::string_view argument)
    {
        for (int index = 1; index < argc; ++index)
        {
            if (std::string_view(argv[index]) == argument)
            {
                return true;
            }
        }

        return false;
    }

    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit SandboxListener(bool bEnableRenderSmoke)
            : m_bEnableRenderSmoke(bEnableRenderSmoke)
        {
        }

        void Tick(Ant::Application::EngineLoop&, double) override
        {
            if (m_Renderer)
            {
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

        void OnInitRender(Ant::Application::EngineLoop& loop)
        {
            if (!m_bEnableRenderSmoke)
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

            m_Renderer = std::make_unique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            rendererDesc.m_bEnableDebugLayer = false;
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

            OnInitRender(loop);
        }

        bool DidRenderInitializationFail() const noexcept
        {
            return m_bRenderInitializationFailed;
        }

    private:
        std::unique_ptr<Ant::Render::FirstLightRenderer> m_Renderer;
        bool m_bEnableRenderSmoke = false;
        bool m_bRenderInitializationFailed = false;
    };
}

int main(int argc, char** argv)
{
    try
    {
        const bool bSmoke = HasArgument(argc, argv, "--smoke");
        const bool bSmokeRender = HasArgument(argc, argv, "--smoke-render");
        SandboxListener listener(bSmokeRender);

        Ant::Application::EngineLoopDesc desc;
        desc.m_MainWindowDesc.m_Title = "AntEngine Sandbox";
        desc.m_MainWindowDesc.m_Width = 1280;
        desc.m_MainWindowDesc.m_Height = 720;
        desc.m_Listener = &listener;
        desc.m_MaxFrames = (bSmoke || bSmokeRender) ? 3u : 0u;

        Ant::Application::EngineLoop engineLoop;
        const int result = engineLoop.Run(desc);
        if (listener.DidRenderInitializationFail())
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
