#include "WindowsApplication.h"

#include "WindowsWindow.h"

#include <Ant/Core/Assert.h>
#include <Ant/Core/Log.h>

#include <cstdint>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogWindow, Log, VeryVerbose);

namespace Ant::Application
{
    namespace
    {
        WindowsApplication* g_WindowsApplication = nullptr;

        std::uint32_t LowWord(LPARAM value) noexcept
        {
            return static_cast<std::uint32_t>(LOWORD(value));
        }

        std::uint32_t HighWord(LPARAM value) noexcept
        {
            return static_cast<std::uint32_t>(HIWORD(value));
        }

        bool IsKeyRepeat(LPARAM lParam) noexcept
        {
            return (lParam & (1 << 30)) != 0;
        }

        POINT ClientPointFromScreen(HWND hwnd, LPARAM lParam) noexcept
        {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &point);
            return point;
        }
    }

    WindowsApplication::WindowsApplication()
        : m_InstanceHandle(GetModuleHandleW(nullptr))
    {
        ANT_CHECK(g_WindowsApplication == nullptr);
        g_WindowsApplication = this;
        ANT_CHECK(RegisterWindowClass());
    }

    WindowsApplication::~WindowsApplication()
    {
        UnregisterWindowClass();
        g_WindowsApplication = nullptr;
    }

    const wchar_t* WindowsApplication::GetWindowClassName() noexcept
    {
        return L"AntEngineWindow";
    }

    void WindowsApplication::SetMessageHandler(IApplicationMessageHandler* messageHandler)
    {
        m_MessageHandler = messageHandler;
    }

    std::shared_ptr<IWindow> WindowsApplication::MakeWindow(const WindowDesc& desc)
    {
        auto window = std::make_shared<WindowsWindow>(*this, desc);
        if (!window->Initialize(m_InstanceHandle))
        {
            ANT_LOG(LogWindow, Error, "Failed to create Windows window '{}'", desc.m_Title);
            return nullptr;
        }

        m_Windows.emplace(window->GetHwnd(), window.get());
        ANT_LOG(LogWindow, Display, "Created Windows window '{}'", desc.m_Title);
        return window;
    }

    void WindowsApplication::PumpMessages(float timeDeltaSeconds)
    {
        (void)timeDeltaSeconds;

        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                RequestQuit();
                continue;
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    bool WindowsApplication::ShouldQuit() const noexcept
    {
        return m_bShouldQuit;
    }

    void WindowsApplication::RequestQuit() noexcept
    {
        m_bShouldQuit = true;
    }

    LRESULT WindowsApplication::ProcessMessage(
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        WindowsWindow* window = FindWindow(hwnd);

        if (window != nullptr && m_MessageHandler != nullptr)
        {
            const NativeWindowMessageResult rawMessageResult =
                m_MessageHandler->OnRawWindowMessage(
                    *window,
                    hwnd,
                    message,
                    static_cast<std::uintptr_t>(wParam),
                    static_cast<std::intptr_t>(lParam));
            if (rawMessageResult.m_bHandled)
            {
                return static_cast<LRESULT>(rawMessageResult.m_Result);
            }
        }

        switch (message)
        {
        case WM_CLOSE:
            if (window != nullptr && m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnWindowClose(*window);
            }
            RequestQuit();
            return 0;

        case WM_SIZE:
            if (window != nullptr)
            {
                const std::uint32_t width = LowWord(lParam);
                const std::uint32_t height = HighWord(lParam);
                window->UpdateSize(width, height);
                if (m_MessageHandler != nullptr)
                {
                    m_MessageHandler->OnWindowResize(*window, width, height);
                }
            }
            return 0;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnKeyDown(
                    static_cast<std::uint32_t>(wParam),
                    0,
                    IsKeyRepeat(lParam)))
            {
                return 0;
            }
            break;

        case WM_CHAR:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnKeyDown(0, static_cast<std::uint32_t>(wParam), false))
            {
                return 0;
            }
            break;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnKeyUp(static_cast<std::uint32_t>(wParam), 0, false))
            {
                return 0;
            }
            break;

        case WM_MOUSEMOVE:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_LBUTTONDOWN:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonDown(
                    0,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_LBUTTONUP:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonUp(
                    0,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_RBUTTONDOWN:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonDown(
                    1,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_RBUTTONUP:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonUp(
                    1,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_MBUTTONDOWN:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonDown(
                    2,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_MBUTTONUP:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnMouseButtonUp(
                    2,
                    GET_X_LPARAM(lParam),
                    GET_Y_LPARAM(lParam)))
            {
                return 0;
            }
            break;

        case WM_MOUSEWHEEL:
            if (ShouldProcessInput(window))
            {
                const POINT point = ClientPointFromScreen(hwnd, lParam);
                if (m_MessageHandler->OnMouseWheel(
                        GET_WHEEL_DELTA_WPARAM(wParam),
                        point.x,
                        point.y))
                {
                    return 0;
                }
            }
            break;

        case WM_DESTROY:
            if (window != nullptr)
            {
                window->MarkDestroyed();
            }
            m_Windows.erase(hwnd);
            RequestQuit();
            PostQuitMessage(0);
            return 0;

        default:
            break;
        }

        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    bool WindowsApplication::RegisterWindowClass()
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(WNDCLASSEXW);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = &WindowsApplication::StaticWndProc;
        windowClass.hInstance = m_InstanceHandle;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = GetWindowClassName();

        m_WindowClassAtom = RegisterClassExW(&windowClass);
        return m_WindowClassAtom != 0;
    }

    void WindowsApplication::UnregisterWindowClass()
    {
        if (m_WindowClassAtom != 0)
        {
            UnregisterClassW(GetWindowClassName(), m_InstanceHandle);
            m_WindowClassAtom = 0;
        }
    }

    WindowsWindow* WindowsApplication::FindWindow(HWND hwnd) const
    {
        const auto iterator = m_Windows.find(hwnd);
        if (iterator != m_Windows.end())
        {
            return iterator->second;
        }

        return reinterpret_cast<WindowsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    bool WindowsApplication::ShouldProcessInput(const WindowsWindow* window) const noexcept
    {
        return window != nullptr && window->AcceptsInput() && m_MessageHandler != nullptr;
    }

    LRESULT CALLBACK WindowsApplication::StaticWndProc(
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
            auto* window = static_cast<WindowsWindow*>(createStruct->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        }

        if (g_WindowsApplication != nullptr)
        {
            return g_WindowsApplication->ProcessMessage(hwnd, message, wParam, lParam);
        }

        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}
