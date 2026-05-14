#pragma once

#include <Ant/Application/ApplicationMessageHandler.h>
#include <Ant/Application/WindowDesc.h>

#include <memory>

namespace Ant::Application
{
    class IApplication
    {
    public:
        virtual ~IApplication() = default;

        virtual void SetMessageHandler(IApplicationMessageHandler* messageHandler) = 0;
        virtual std::shared_ptr<IWindow> MakeWindow(const WindowDesc& desc) = 0;
        virtual void PumpMessages(float timeDeltaSeconds) = 0;
        virtual bool ShouldQuit() const noexcept = 0;
        virtual void RequestQuit() noexcept = 0;
    };

    std::unique_ptr<IApplication> CreateApplication();
}
