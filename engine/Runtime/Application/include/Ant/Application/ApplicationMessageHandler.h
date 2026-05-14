#pragma once

#include <Ant/Application/Window.h>

#include <cstdint>

namespace Ant::Application
{
    class IApplicationMessageHandler
    {
    public:
        virtual ~IApplicationMessageHandler() = default;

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
    };
}
