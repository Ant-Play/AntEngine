#pragma once

#include "CloseRequest.h"
#include "InputEvent.h"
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

        virtual bool OnWindowInput(IWindow&, const InputEvent& event)
        {
            switch (event.m_Type)
            {
            case InputEventType::KeyDown:
                return OnKeyDown(event.m_Key.m_KeyCode, event.m_Key.m_CharacterCode, event.m_Key.m_bIsRepeat);
            case InputEventType::KeyUp:
                return OnKeyUp(event.m_Key.m_KeyCode, event.m_Key.m_CharacterCode, event.m_Key.m_bIsRepeat);
            case InputEventType::MouseMove:
                return OnMouseMove(event.m_Mouse.m_X, event.m_Mouse.m_Y);
            case InputEventType::MouseButtonDown:
                return OnMouseButtonDown(event.m_Mouse.m_Button, event.m_Mouse.m_X, event.m_Mouse.m_Y);
            case InputEventType::MouseButtonUp:
                return OnMouseButtonUp(event.m_Mouse.m_Button, event.m_Mouse.m_X, event.m_Mouse.m_Y);
            case InputEventType::MouseWheel:
                return OnMouseWheel(event.m_Mouse.m_WheelDelta, event.m_Mouse.m_X, event.m_Mouse.m_Y);
            default:
                return false;
            }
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
