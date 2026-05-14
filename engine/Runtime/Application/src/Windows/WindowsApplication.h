#pragma once

#include <Ant/Application/Application.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <windowsx.h>

#include <memory>
#include <unordered_map>

namespace Ant::Application
{
    class WindowsWindow;

    class WindowsApplication final : public IApplication
    {
    public:
        WindowsApplication();
        ~WindowsApplication() override;

        static const wchar_t* GetWindowClassName() noexcept;

        void SetMessageHandler(IApplicationMessageHandler* messageHandler) override;
        std::shared_ptr<IWindow> MakeWindow(const WindowDesc& desc) override;
        void PumpMessages(float timeDeltaSeconds) override;
        bool ShouldQuit() const noexcept override;
        void RequestQuit() noexcept override;

        LRESULT ProcessMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    private:
        bool RegisterWindowClass();
        void UnregisterWindowClass();
        WindowsWindow* FindWindow(HWND hwnd) const;
        bool ShouldProcessInput(const WindowsWindow* window) const noexcept;

        static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

        HINSTANCE m_InstanceHandle = nullptr;
        ATOM m_WindowClassAtom = 0;
        IApplicationMessageHandler* m_MessageHandler = nullptr;
        std::unordered_map<HWND, WindowsWindow*> m_Windows;
        bool m_bShouldQuit = false;
    };
}
