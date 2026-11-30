#pragma once

#include "CloseRequest.h"
#include "Window.h"

#include <cstdint>

namespace Ant::Application
{
    struct NativeWindowMessageResult
    {
        static constexpr NativeWindowMessageResult Unhandled() noexcept
        {
            return NativeWindowMessageResult{};
        }

        static constexpr NativeWindowMessageResult Handled(std::intptr_t result = 0) noexcept
        {
            NativeWindowMessageResult messageResult;
            messageResult.m_bHandled = true;
            messageResult.m_Result = result;
            return messageResult;
        }

        bool m_bHandled = false;
        std::intptr_t m_Result = 0;
    };

    class IApplicationMessageHandler
    {
    public:
        virtual ~IApplicationMessageHandler() = default;

        virtual NativeWindowMessageResult OnRawWindowMessage(
            IWindow&,
            void*,
            std::uint32_t,
            std::uintptr_t,
            std::intptr_t)
        {
            return NativeWindowMessageResult::Unhandled();
        }

        virtual bool OnKeyDown(std::uint32_t, std::uint32_t, bool)
        {
            return false;
        }

        virtual bool OnKeyUp(std::uint32_t, std::uint32_t, bool)
        {
            return false;
        }

        virtual bool OnMouseMove(int, int)
        {
            return false;
        }

        virtual bool OnMouseButtonDown(std::uint32_t, int, int)
        {
            return false;
        }

        virtual bool OnMouseButtonUp(std::uint32_t, int, int)
        {
            return false;
        }

        virtual bool OnMouseWheel(int, int, int)
        {
            return false;
        }

        virtual void OnWindowResize(IWindow&, std::uint32_t, std::uint32_t)
        {
        }

        virtual void OnWindowClose(IWindow&)
        {
        }

        virtual CloseDecision OnCloseRequested(
            IWindow& window,
            CloseRequestId,
            CloseReason)
        {
            OnWindowClose(window);
            return CloseDecision::Allow;
        }
    };
}
