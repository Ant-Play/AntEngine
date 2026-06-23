#pragma once

#include "Window.h"
#include "RHI.h"
#include "RenderFrame.h"

#include <cstdint>
#include <memory>
#include <string>

namespace Ant::Render
{
    class SceneRenderer;
    class StaticMeshRenderResource;
}

namespace Ant::Scene
{
    class World;
}

namespace Ant::Render
{
    struct FirstLightRendererDesc
    {
        bool m_bEnableDebugLayer = true;
        bool m_bEnableVSync = true;
        bool m_bDrawLegacyFirstLightTriangle = false;
        const Ant::Scene::World* m_World = nullptr;
        Ant::RHI::ClearColor m_ClearColor = Ant::RHI::ClearColor(0.02f, 0.04f, 0.08f, 1.0f);
    };

    class FirstLightRenderer final
    {
    public:
        FirstLightRenderer();
        ~FirstLightRenderer();

        bool Init(Ant::Application::IWindow& window, const FirstLightRendererDesc& desc);
        void RenderFrame();
        [[nodiscard]] bool HandleRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult);
        void Shutdown();

        [[nodiscard]] const std::string& GetAdapterName() const noexcept;

    private:
        bool TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc);
        bool InitImGui(void* nativeWindowHandle);
        void DrawImGuiOverlay();
        void ShutdownImGui();

        FirstLightRendererDesc m_Desc;
        std::unique_ptr<Ant::RHI::IRHIDevice> m_Device;
        std::unique_ptr<Ant::RHI::IRHISwapChain> m_SwapChain;
        std::unique_ptr<Ant::RHI::IRHICommandList> m_CommandList;
        std::unique_ptr<Ant::Render::SceneRenderer> m_SceneRenderer;
        std::unique_ptr<Ant::Render::StaticMeshRenderResource> m_DemoMeshResource;
        Ant::Render::RenderFrame m_RenderFrame;
        std::string m_AdapterName;
        bool m_bInitialized = false;
        bool m_bImGuiInitialized = false;
    };
}
