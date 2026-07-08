#pragma once

#include "Application.h"
#include "ApplicationMessageHandler.h"
#include "WindowDesc.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <cstdint>

namespace Ant::Application
{
    class EngineLoop;

    class IEngineLoopListener
    {
    public:
        virtual ~IEngineLoopListener() = default;
        virtual void OnInit(EngineLoop&) {}
        virtual void Tick(EngineLoop&, double) {}
        virtual void OnExit(EngineLoop&) {}
        virtual NativeWindowMessageResult OnRawWindowMessage(
            EngineLoop&,
            IWindow&,
            void*,
            std::uint32_t,
            std::uintptr_t,
            std::intptr_t)
        {
            return NativeWindowMessageResult::Unhandled();
        }
        virtual void OnWindowResize(EngineLoop&, IWindow&, std::uint32_t, std::uint32_t) {}
    };

    struct EngineLoopDesc
    {
        WindowDesc m_MainWindowDesc;
        IEngineLoopListener* m_Listener = nullptr;
        std::uint32_t m_MaxFrames = 0;
    };

    class EngineLoop final : public IApplicationMessageHandler
    {
    public:
        EngineLoop();
        explicit EngineLoop(Ant::UniquePtr<IApplication> application);
        ~EngineLoop() override;

        bool PreInit();
        bool Init(const EngineLoopDesc& desc);
        void Tick();
        void Exit();
        int Run(const EngineLoopDesc& desc);

        void RequestExit() noexcept;
        bool IsExitRequested() const noexcept;
        IWindow* GetMainWindow() const noexcept;

        NativeWindowMessageResult OnRawWindowMessage(
            IWindow& window,
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam) override;
        void OnWindowResize(IWindow& window, std::uint32_t width, std::uint32_t height) override;
        void OnWindowClose(IWindow& window) override;

    private:
        EngineLoopDesc m_Desc;
        Ant::UniquePtr<IApplication> m_Application;
        Ant::SharedPtr<IWindow> m_MainWindow;
        bool m_bInitialized = false;
        bool m_bExitRequested = false;
        std::uint32_t m_FrameCounter = 0;
    };
}
