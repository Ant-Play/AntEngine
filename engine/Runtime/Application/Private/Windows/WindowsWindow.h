#pragma once

#include "Window.h"
#include "WindowDesc.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace Ant::Application
{
    class WindowsApplication;

    class WindowsWindow final : public IWindow
    {
    public:
        WindowsWindow(WindowsApplication& application, const WindowDesc& desc);
        ~WindowsWindow() override;

        bool Initialize(HINSTANCE instanceHandle);

        void Show() override;
        void Destroy() override;
        bool IsValid() const noexcept override;
        void* GetNativeHandle() const noexcept override;
        void* GetRenderNativeHandle() const noexcept override;
        std::uint32_t GetWidth() const noexcept override;
        std::uint32_t GetHeight() const noexcept override;

        HWND GetHwnd() const noexcept { return m_WindowHandle; }
        bool AcceptsInput() const noexcept { return m_Desc.m_bAcceptsInput; }
        [[nodiscard]] bool GetOuterSizeForDpi(UINT dpi, SIZE& size) const noexcept;
        void UpdateSize(std::uint32_t width, std::uint32_t height) noexcept;
        void ResizeRenderSurface(std::uint32_t width, std::uint32_t height) noexcept;
        void MarkDestroyed() noexcept;

    private:
        bool CreateRenderSurface(HINSTANCE instanceHandle);

        WindowsApplication& m_Application;
        WindowDesc m_Desc;
        HWND m_WindowHandle = nullptr;
        HWND m_RenderWindowHandle = nullptr;
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
    };
}
