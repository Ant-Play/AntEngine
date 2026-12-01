#pragma once

#include <cstdint>
#include <string>

namespace Ant::Application
{
    struct WindowDesc
    {
        std::string m_Title = "AntEngine";
        std::uint32_t m_Width = 1280;
        std::uint32_t m_Height = 720;
        bool m_bResizable = true;
        bool m_bDecorated = true;
        bool m_bAcceptsInput = true;
        bool m_bShowImmediately = true;
        bool m_bEnableRawMouse = false;
    };
}
