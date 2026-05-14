#include "WindowsWindow.h"

#include "WindowsApplication.h"

#include <string>
#include <string_view>

namespace Ant::Application
{
    namespace
    {
        std::wstring WidenAscii(std::string_view text)
        {
            return std::wstring(text.begin(), text.end());
        }

        std::wstring ToWideString(std::string_view text)
        {
            if (text.empty())
            {
                return {};
            }

            const int requiredLength = MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                text.data(),
                static_cast<int>(text.size()),
                nullptr,
                0);
            if (requiredLength <= 0)
            {
                return WidenAscii(text);
            }

            std::wstring wideText(static_cast<std::size_t>(requiredLength), L'\0');
            MultiByteToWideChar(
                CP_UTF8,
                MB_ERR_INVALID_CHARS,
                text.data(),
                static_cast<int>(text.size()),
                wideText.data(),
                requiredLength);
            return wideText;
        }
    }

    WindowsWindow::WindowsWindow(WindowsApplication& application, const WindowDesc& desc)
        : m_Application(application)
        , m_Desc(desc)
        , m_Width(desc.m_Width)
        , m_Height(desc.m_Height)
    {
    }

    WindowsWindow::~WindowsWindow()
    {
        Destroy();
    }

    bool WindowsWindow::Initialize(HINSTANCE instanceHandle)
    {
        DWORD style = m_Desc.m_bDecorated ? WS_OVERLAPPEDWINDOW : WS_POPUP;
        if (!m_Desc.m_bResizable)
        {
            style &= ~WS_THICKFRAME;
            style &= ~WS_MAXIMIZEBOX;
        }

        constexpr DWORD ExStyle = 0;
        RECT rect{
            0,
            0,
            static_cast<LONG>(m_Desc.m_Width),
            static_cast<LONG>(m_Desc.m_Height)};
        AdjustWindowRectEx(&rect, style, FALSE, ExStyle);

        const std::wstring title = ToWideString(m_Desc.m_Title);
        m_WindowHandle = CreateWindowExW(
            ExStyle,
            WindowsApplication::GetWindowClassName(),
            title.c_str(),
            style,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            rect.right - rect.left,
            rect.bottom - rect.top,
            nullptr,
            nullptr,
            instanceHandle,
            this);

        if (m_WindowHandle == nullptr)
        {
            return false;
        }

        if (m_Desc.m_bShowImmediately)
        {
            Show();
        }

        return true;
    }

    void WindowsWindow::Show()
    {
        if (m_WindowHandle != nullptr)
        {
            ShowWindow(m_WindowHandle, SW_SHOW);
            UpdateWindow(m_WindowHandle);
        }
    }

    void WindowsWindow::Destroy()
    {
        if (m_WindowHandle != nullptr)
        {
            const HWND windowHandle = m_WindowHandle;
            m_WindowHandle = nullptr;
            DestroyWindow(windowHandle);
        }
    }

    bool WindowsWindow::IsValid() const noexcept
    {
        return m_WindowHandle != nullptr;
    }

    void* WindowsWindow::GetNativeHandle() const noexcept
    {
        return m_WindowHandle;
    }

    std::uint32_t WindowsWindow::GetWidth() const noexcept
    {
        return m_Width;
    }

    std::uint32_t WindowsWindow::GetHeight() const noexcept
    {
        return m_Height;
    }

    void WindowsWindow::UpdateSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        m_Width = width;
        m_Height = height;
    }

    void WindowsWindow::MarkDestroyed() noexcept
    {
        m_WindowHandle = nullptr;
    }
}
