#pragma once

#include "Application.h"
#include "ApplicationMessageHandler.h"
#include "Misc/Result.h"
#include "WindowDesc.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <string>

namespace Ant::Application
{
    class EngineLoop;

    enum class EngineExitCode : int
    {
        Success = 0,
        ApplicationInitializationFailed = 10,
        ListenerInitializationFailed = 11,
        ListenerTickFailed = 12,
    };

    class IEngineLoopListener
    {
    public:
        virtual ~IEngineLoopListener() = default;
        virtual Ant::Status OnInit(EngineLoop&) { return Ant::Status::Success(); }
        // Lets a windowed listener wait for a frame before the real delta and input are sampled.
        virtual void OnBeforeTick(EngineLoop&) {}
        virtual Ant::Status Tick(EngineLoop&, double) { return Ant::Status::Success(); }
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
        virtual bool OnInput(EngineLoop&, IWindow&, const InputEvent&) { return false; }
        virtual CloseDecision OnCloseRequested(
            EngineLoop&,
            IWindow&,
            CloseRequestId,
            CloseReason)
        {
            return CloseDecision::Allow;
        }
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
        void PumpPendingMessages();
        IWindow* GetMainWindow() const noexcept;
        [[nodiscard]] CloseRequestResult RequestClose(CloseReason reason);
        [[nodiscard]] CloseResolutionStatus ResolveDeferredClose(
            CloseRequestId requestId,
            CloseResolution resolution) noexcept;

        NativeWindowMessageResult OnRawWindowMessage(
            IWindow& window,
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam) override;
        void OnWindowResize(IWindow& window, std::uint32_t width, std::uint32_t height) override;
        bool OnWindowInput(IWindow& window, const InputEvent& event) override;
        void OnWindowClose(IWindow& window) override;
        CloseDecision OnCloseRequested(
            IWindow& window,
            CloseRequestId requestId,
            CloseReason reason) override;

    private:
        enum class State
        {
            Exited,
            Initializing,
            Running,
            Exiting,
        };

        void Fail(EngineExitCode exitCode, std::string message);

        EngineLoopDesc m_Desc;
        Ant::UniquePtr<IApplication> m_Application;
        Ant::SharedPtr<IWindow> m_MainWindow;
        State m_State = State::Exited;
        bool m_bListenerInitEntered = false;
        bool m_bExitRequested = false;
        bool m_bMaxFrameCloseIssued = false;
        std::uint32_t m_FrameCounter = 0;
        EngineExitCode m_ExitCode = EngineExitCode::Success;
    };
}
