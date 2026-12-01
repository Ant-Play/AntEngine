#pragma once

#include <cstdint>

namespace Ant::Application
{
    enum class InputEventType
    {
        KeyDown,
        KeyUp,
        MouseButtonDown,
        MouseButtonUp,
        MouseMove,
        MouseDelta,
        MouseWheel,
        FocusGained,
        FocusLost,
        WindowClose,
        WindowResize
    };

    struct KeyEvent
    {
        std::uint32_t m_KeyCode = 0;
        std::uint32_t m_CharacterCode = 0;
        bool m_bIsRepeat = false;
    };

    struct MouseEvent
    {
        int m_X = 0;
        int m_Y = 0;
        int m_WheelDelta = 0;
        std::uint32_t m_Button = 0;
    };

    struct WindowEvent
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
    };

    struct InputEvent
    {
        InputEventType m_Type = InputEventType::KeyDown;
        KeyEvent m_Key;
        MouseEvent m_Mouse;
        WindowEvent m_Window;
    };
}
