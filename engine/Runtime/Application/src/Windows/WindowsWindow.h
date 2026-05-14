#pragma once

#include <Ant/Application/Window.h>
#include <Ant/Application/WindowDesc.h>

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
        std::uint32_t GetWidth() const noexcept override;
        std::uint32_t GetHeight() const noexcept override;

        HWND GetHwnd() const noexcept { return m_WindowHandle; }
        bool AcceptsInput() const noexcept { return m_Desc.m_bAcceptsInput; }
        void UpdateSize(std::uint32_t width, std::uint32_t height) noexcept;
        void MarkDestroyed() noexcept;

    private:
        WindowsApplication& m_Application;
        WindowDesc m_Desc;
        HWND m_WindowHandle = nullptr;
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
    };
}
