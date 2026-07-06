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

    EngineLoop::EngineLoop(std::unique_ptr<IApplication> application)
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
        return m_Application != nullptr;
    }

    bool EngineLoop::Init(const EngineLoopDesc& desc)
    {
        if (m_bInitialized)
        {
            return true;
        }

        m_Desc = desc;
        m_bExitRequested = false;
        m_FrameCounter = 0;

        if (!PreInit())
        {
            ANT_LOG(LogEngineLoop, Error, "Failed to create platform application");
            return false;
        }

        m_Application->SetMessageHandler(this);
        m_MainWindow = m_Application->MakeWindow(m_Desc.m_MainWindowDesc);
        if (!m_MainWindow)
        {
            ANT_LOG(LogEngineLoop, Error, "Failed to create main window");
            return false;
        }

        m_bInitialized = true;
        if (m_Desc.m_Listener != nullptr)
        {
            m_Desc.m_Listener->OnInit(*this);
        }

        return true;
    }

    void EngineLoop::Tick()
    {
        ANT_CHECK(m_bInitialized);

        Ant::Core::App::UpdateTime();
        m_Application->PumpMessages(static_cast<float>(Ant::Core::App::GetDeltaTime()));

        if (m_Application->ShouldQuit())
        {
            RequestExit();
        }

        if (!IsExitRequested() && m_Desc.m_Listener != nullptr)
        {
            m_Desc.m_Listener->Tick(*this, Ant::Core::App::GetDeltaTime());
        }

        ++m_FrameCounter;
        if (m_Desc.m_MaxFrames > 0 && m_FrameCounter >= m_Desc.m_MaxFrames)
        {
            RequestExit();
        }
    }

    void EngineLoop::Exit()
    {
        if (!m_bInitialized)
        {
            return;
        }

        if (m_Desc.m_Listener != nullptr)
        {
            m_Desc.m_Listener->OnExit(*this);
        }

        if (m_MainWindow)
        {
            m_MainWindow->Destroy();
            m_MainWindow.reset();
        }

        m_bInitialized = false;
        ANT_LOG(LogEngineLoop, Display, "Engine loop exited");
    }

    int EngineLoop::Run(const EngineLoopDesc& desc)
    {
        if (!Init(desc))
        {
            return 1;
        }

        while (!IsExitRequested())
        {
            Tick();
        }

        Exit();
        return 0;
    }

    void EngineLoop::RequestExit() noexcept
    {
        m_bExitRequested = true;
        if (m_Application != nullptr)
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
        return m_MainWindow.get();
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
        RequestExit();
    }
}
