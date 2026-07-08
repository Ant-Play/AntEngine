#pragma once

#include "ApplicationMessageHandler.h"
#include "WindowDesc.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

namespace Ant::Application
{
    class IApplication
    {
    public:
        virtual ~IApplication() = default;

        virtual void SetMessageHandler(IApplicationMessageHandler* messageHandler) = 0;
        virtual Ant::SharedPtr<IWindow> MakeWindow(const WindowDesc& desc) = 0;
        virtual void PumpMessages(float timeDeltaSeconds) = 0;
        virtual bool ShouldQuit() const noexcept = 0;
        virtual void RequestQuit() noexcept = 0;
    };

    Ant::UniquePtr<IApplication> CreateApplication();
}
