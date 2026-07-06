#pragma once

#include <cstdint>

namespace Ant::Application
{
    class IWindow
    {
    public:
        virtual ~IWindow() = default;

        virtual void Show() = 0;
        virtual void Destroy() = 0;
        virtual bool IsValid() const noexcept = 0;
        virtual void* GetNativeHandle() const noexcept = 0;
        virtual void* GetRenderNativeHandle() const noexcept { return GetNativeHandle(); }
        virtual std::uint32_t GetWidth() const noexcept = 0;
        virtual std::uint32_t GetHeight() const noexcept = 0;
    };
}
