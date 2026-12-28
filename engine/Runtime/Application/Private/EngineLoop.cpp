#include "EngineLoop.h"

#include "Misc/App.h"
#include "Misc/Assert.h"
#include "Logging/Log.h"

#include <utility>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogEngineLoop, Log, VeryVerbose);

namespace Ant::Application
{
    EngineLoop::EngineLoop()
        : EngineLoop(CreateApplication())
    {
    }

    EngineLoop::EngineLoop(Ant::UniquePtr<IApplication> application)
        : m_Application(std::move(application))
    {
    }

    EngineLoop::~EngineLoop()
    {
        Exit();
    }

    bool EngineLoop::PreInit()
    {
        Ant::Core::App::ResetTime();
        ANT_LOG(LogEngineLoop, Display, "Engine loop pre-initialized");
        return static_cast<bool>(m_Application);
    }

    bool EngineLoop::Init(const EngineLoopDesc& desc)
    {
        if (m_State == State::Running)
        {
            return true;
        }
        if (m_State != State::Exited)
        {
            return false;
        }

        m_State = State::Initializing;
        m_Desc = desc;
        m_bListenerInitEntered = false;
        m_bExitRequested = false;
        m_bMaxFrameCloseIssued = false;
        m_FrameCounter = 0;
        m_ExitCode = EngineExitCode::Success;

        if (!PreInit())
        {
            Fail(EngineExitCode::ApplicationInitializationFailed, "Failed to create platform application");
            Exit();
            return false;
        }

        m_Application->BeginRun();
        m_Application->SetMessageHandler(this);
        m_MainWindow = m_Application->MakeWindow(m_Desc.m_MainWindowDesc);
        if (!m_MainWindow)
        {
            Fail(EngineExitCode::ApplicationInitializationFailed, "Failed to create main window");
            Exit();
            return false;
        }

        if (m_Desc.m_Listener != nullptr)
        {
            m_bListenerInitEntered = true;
            const Ant::Status initStatus = m_Desc.m_Listener->OnInit(*this);
            if (!initStatus)
            {
                Fail(EngineExitCode::ListenerInitializationFailed, initStatus.GetError());
                Exit();
                return false;
            }
        }

        if (m_State != State::Initializing)
        {
            return false;
        }
        m_State = State::Running;
        return true;
    }

    void EngineLoop::Tick()
    {
        ANT_CHECK(m_State == State::Running);

        if (m_Desc.m_Listener != nullptr)
            m_Desc.m_Listener->OnBeforeTick(*this);
        if (IsExitRequested())
            return;
        Ant::Core::App::UpdateTime();
        PumpPendingMessages();

        if (!IsExitRequested() && m_Desc.m_Listener != nullptr)
        {
            const Ant::Status tickStatus =
                m_Desc.m_Listener->Tick(*this, Ant::Core::App::GetDeltaTime());
            if (!tickStatus)
            {
                Fail(EngineExitCode::ListenerTickFailed, tickStatus.GetError());
            }
        }

        ++m_FrameCounter;
        if (!IsExitRequested() &&
            m_Desc.m_MaxFrames > 0 &&
            m_FrameCounter >= m_Desc.m_MaxFrames &&
            !m_bMaxFrameCloseIssued)
        {
            m_bMaxFrameCloseIssued = true;
            (void)RequestClose(CloseReason::MaxFrames);
        }
    }

    void EngineLoop::PumpPendingMessages()
    {
        m_Application->PumpMessages(static_cast<float>(Ant::Core::App::GetDeltaTime()));
        if (m_Application->ShouldQuit())
            RequestExit();
    }

    void EngineLoop::Exit()
    {
        if (m_State == State::Exited || m_State == State::Exiting)
        {
            return;
        }

        m_State = State::Exiting;
        RequestExit();
        if (m_bListenerInitEntered && m_Desc.m_Listener != nullptr)
        {
            m_Desc.m_Listener->OnExit(*this);
        }
        m_bListenerInitEntered = false;

        if (m_MainWindow)
        {
            m_MainWindow->Destroy();
            m_MainWindow.Reset();
        }

        m_State = State::Exited;
        ANT_LOG(LogEngineLoop, Display, "Engine loop exited");
    }

    int EngineLoop::Run(const EngineLoopDesc& desc)
    {
        if (!Init(desc))
        {
            return static_cast<int>(m_ExitCode);
        }

        while (!IsExitRequested())
        {
            Tick();
        }

        Exit();
        return static_cast<int>(m_ExitCode);
    }

    void EngineLoop::Fail(EngineExitCode exitCode, std::string message)
    {
        if (m_ExitCode != EngineExitCode::Success)
        {
            return;
        }

        m_ExitCode = exitCode;
        try
        {
            ANT_LOG(
                LogEngineLoop,
                Error,
                "[ApplicationClose] Action=Bypass Reason=FatalShutdown ExitCode={}",
                static_cast<int>(exitCode));
        }
        catch (...)
        {
        }
        try
        {
            ANT_LOG(
                LogEngineLoop,
                Error,
                "Engine loop failed with exit code {}: {}",
                static_cast<int>(exitCode),
                message);
        }
        catch (...)
        {
        }

        if (m_Application && m_MainWindow)
        {
            try
            {
                (void)m_Application->RequestClose(
                    *m_MainWindow,
                    CloseReason::FatalShutdown);
            }
            catch (...)
            {
            }
        }
        RequestExit();
    }

    void EngineLoop::RequestExit() noexcept
    {
        if (m_bExitRequested)
        {
            return;
        }

        m_bExitRequested = true;
        if (m_Application)
        {
            m_Application->RequestQuit();
        }
    }

    bool EngineLoop::IsExitRequested() const noexcept
    {
        return m_bExitRequested;
    }

    IWindow* EngineLoop::GetMainWindow() const noexcept
    {
        return m_MainWindow.Get();
    }

    CloseRequestResult EngineLoop::RequestClose(CloseReason reason)
    {
        if (m_bExitRequested ||
            m_State == State::Exiting ||
            m_State == State::Exited ||
            !m_Application ||
            !m_MainWindow)
        {
            return {};
        }

        const CloseRequestResult result = m_Application->RequestClose(
            *m_MainWindow,
            reason);
        if (result.m_Status == CloseRequestStatus::Allowed)
        {
            RequestExit();
        }
        return result;
    }

    CloseResolutionStatus EngineLoop::ResolveDeferredClose(
        CloseRequestId requestId,
        CloseResolution resolution) noexcept
    {
        if (m_bExitRequested ||
            m_State == State::Exiting ||
            m_State == State::Exited ||
            !m_Application ||
            !m_MainWindow)
        {
            return CloseResolutionStatus::RejectedInvalid;
        }

        const CloseResolutionStatus status = m_Application->ResolveDeferredClose(
            *m_MainWindow,
            requestId,
            resolution);
        if (status == CloseResolutionStatus::AppliedAllow)
        {
            RequestExit();
        }
        return status;
    }

    bool EngineLoop::OnWindowInput(IWindow& window, const InputEvent& event)
    {
        return m_Desc.m_Listener != nullptr && m_MainWindow.Get() == &window &&
            m_Desc.m_Listener->OnInput(*this, window, event);
    }

    NativeWindowMessageResult EngineLoop::OnRawWindowMessage(
        IWindow& window,
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam)
    {
        if (m_Desc.m_Listener == nullptr)
        {
            return NativeWindowMessageResult::Unhandled();
        }

        return m_Desc.m_Listener->OnRawWindowMessage(
            *this,
            window,
            nativeWindowHandle,
            message,
            wParam,
            lParam);
    }

    void EngineLoop::OnWindowResize(IWindow& window, std::uint32_t width, std::uint32_t height)
    {
        if (m_Desc.m_Listener != nullptr)
        {
            m_Desc.m_Listener->OnWindowResize(*this, window, width, height);
        }
    }

    void EngineLoop::OnWindowClose(IWindow&)
    {
        (void)RequestClose(CloseReason::WindowClose);
    }

    CloseDecision EngineLoop::OnCloseRequested(
        IWindow& window,
        CloseRequestId requestId,
        CloseReason reason)
    {
        if (m_bExitRequested || m_State == State::Exiting || m_State == State::Exited)
        {
            return CloseDecision::Cancel;
        }
        if (m_Desc.m_Listener == nullptr)
        {
            return CloseDecision::Allow;
        }

        return m_Desc.m_Listener->OnCloseRequested(
            *this,
            window,
            requestId,
            reason);
    }
}
