#include "EngineLoop.h"
#include "Logging/Log.h"
#include "Misc/Version.h"
#include "Math/Vector.h"
#include "CameraComponent.h"
#include "FirstLightRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include "SandboxRunMode.h"

#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit SandboxListener(bool bEnableRenderer)
            : m_bEnableRenderer(bEnableRenderer)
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

            m_Renderer = std::make_unique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            rendererDesc.m_bEnableDebugLayer = false;
            rendererDesc.m_World = &m_World;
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
            m_DemoMeshAsset = std::make_shared<Ant::Asset::StaticMeshAsset>(
                std::vector<Ant::Asset::StaticMeshVertex>{
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(-0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, -0.38, 0.0) },
                },
                std::vector<std::uint32_t>{ 2u, 1u, 0u });

            const Ant::Scene::ActorHandle cameraHandle = m_World.SpawnActor("SandboxCamera");
            const Ant::Scene::ActorHandle meshHandle = m_World.SpawnActor("SandboxTriangle");

            if (Ant::Scene::Actor* cameraActor = m_World.ResolveActor(cameraHandle))
            {
                Ant::Scene::CameraComponent& camera =
                    cameraActor->AddComponent<Ant::Scene::CameraComponent>();
                camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);
                cameraActor->SetRootComponent(&camera);
            }

            if (Ant::Scene::Actor* meshActor = m_World.ResolveActor(meshHandle))
            {
                Ant::Scene::StaticMeshComponent& staticMesh =
                    meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
                staticMesh.SetStaticMesh(m_DemoMeshAsset);
                meshActor->SetRootComponent(&staticMesh);
            }
        }

        Ant::Scene::World m_World;
        std::shared_ptr<Ant::Asset::StaticMeshAsset> m_DemoMeshAsset;
        std::unique_ptr<Ant::Render::FirstLightRenderer> m_Renderer;
        bool m_bEnableRenderer = true;
        bool m_bRenderInitializationFailed = false;
    };
}

int main(int argc, char** argv)
{
    try
    {
        const Ant::Sandbox::SandboxRunMode runMode = Ant::Sandbox::ResolveSandboxRunMode(argc, argv);
        SandboxListener listener(runMode.m_bEnableRenderer);

        Ant::Application::EngineLoopDesc desc;
        desc.m_MainWindowDesc.m_Title = "AntEngine Sandbox";
        desc.m_MainWindowDesc.m_Width = 1280;
        desc.m_MainWindowDesc.m_Height = 720;
        desc.m_Listener = &listener;
        desc.m_MaxFrames = runMode.m_MaxFrames;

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
