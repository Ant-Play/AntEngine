#pragma once

#include "DebugUIFrame.h"

#include "RHI.h"
#include "Window.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace Ant::DebugUI
{
    class IDebugUIPanel;

    using DebugUIPanelHandle = std::uint64_t;

    class IDebugUIBackend : public IDebugUIImageRenderer
    {
    public:
        virtual ~IDebugUIBackend() = default;

        [[nodiscard]] virtual bool Initialize(
            Ant::Application::IWindow& window,
            Ant::RHI::IRHIDevice& device,
            Ant::RHI::IRHISwapChain& swapChain,
            std::string_view debugUIIniFilename) = 0;
        virtual void BeginFrame() = 0;
        virtual void EndFrame() = 0;
        virtual void Render(Ant::RHI::IRHICommandList& commandList) = 0;
        [[nodiscard]] virtual bool ProcessRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) = 0;
        virtual void Shutdown() = 0;
    };

    class DebugUISystem final
    {
    public:
        DebugUISystem();
        explicit DebugUISystem(Ant::UniquePtr<IDebugUIBackend> backend);
        ~DebugUISystem();

        DebugUISystem(const DebugUISystem&) = delete;
        DebugUISystem& operator=(const DebugUISystem&) = delete;
        DebugUISystem(DebugUISystem&&) = delete;
        DebugUISystem& operator=(DebugUISystem&&) = delete;

        [[nodiscard]] bool Initialize(
            Ant::Application::IWindow& window,
            Ant::RHI::IRHIDevice& device,
            Ant::RHI::IRHISwapChain& swapChain,
            std::string_view debugUIIniFilename);
        void BeginFrame();
        void EndFrame();
        void DrawPanels(const DebugUIFrameContext& context);
        void Render(Ant::RHI::IRHICommandList& commandList);
        [[nodiscard]] bool HandleRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult);
        void Shutdown();

        [[nodiscard]] DebugUIPanelHandle RegisterPanel(IDebugUIPanel& panel, int priority = 0);
        [[nodiscard]] bool UnregisterPanel(DebugUIPanelHandle handle);
        [[nodiscard]] bool IsInitialized() const noexcept;

    private:
        struct PanelEntry
        {
            DebugUIPanelHandle m_Handle = 0;
            IDebugUIPanel* m_Panel = nullptr;
            int m_Priority = 0;
            std::uint64_t m_RegistrationOrder = 0;
        };

        static bool DrawsBefore(const PanelEntry& lhs, const PanelEntry& rhs) noexcept;

        Ant::UniquePtr<IDebugUIBackend> m_Backend;
        std::vector<PanelEntry> m_Panels;
        DebugUIPanelHandle m_NextPanelHandle = 1;
        std::uint64_t m_NextRegistrationOrder = 0;
        bool m_bInitialized = false;
    };
}
