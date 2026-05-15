#pragma once

#include <Ant/Application/Window.h>
#include <Ant/RHI/RHI.h>
#include <Ant/RenderCore/RenderFrame.h>

#include <memory>
#include <string>

namespace Ant::Render
{
    struct FirstLightRendererDesc
    {
        bool m_bEnableDebugLayer = true;
        bool m_bEnableVSync = true;
        Ant::RHI::ClearColor m_ClearColor = Ant::RHI::ClearColor(0.02f, 0.04f, 0.08f, 1.0f);
    };

    class FirstLightRenderer final
    {
    public:
        FirstLightRenderer() = default;
        ~FirstLightRenderer();

        bool Init(Ant::Application::IWindow& window, const FirstLightRendererDesc& desc);
        void RenderFrame();
        void Shutdown();

        [[nodiscard]] const std::string& GetAdapterName() const noexcept;

    private:
        bool TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc);

        FirstLightRendererDesc m_Desc;
        std::unique_ptr<Ant::RHI::IRHIDevice> m_Device;
        std::unique_ptr<Ant::RHI::IRHISwapChain> m_SwapChain;
        std::unique_ptr<Ant::RHI::IRHICommandList> m_CommandList;
        Ant::Render::RenderFrame m_RenderFrame;
        std::string m_AdapterName;
        bool m_bInitialized = false;
    };
}
