#pragma once

#include <Ant/Application/Application.h>
#include <Ant/Application/ApplicationMessageHandler.h>
#include <Ant/Application/WindowDesc.h>

#include <cstdint>
#include <memory>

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
        explicit EngineLoop(std::unique_ptr<IApplication> application);
        ~EngineLoop() override;

        bool PreInit();
        bool Init(const EngineLoopDesc& desc);
        void Tick();
        void Exit();
        int Run(const EngineLoopDesc& desc);

        void RequestExit() noexcept;
        bool IsExitRequested() const noexcept;
        IWindow* GetMainWindow() const noexcept;

        void OnWindowClose(IWindow& window) override;

    private:
        EngineLoopDesc m_Desc;
        std::unique_ptr<IApplication> m_Application;
        std::shared_ptr<IWindow> m_MainWindow;
        bool m_bInitialized = false;
        bool m_bExitRequested = false;
        std::uint32_t m_FrameCounter = 0;
    };
}
