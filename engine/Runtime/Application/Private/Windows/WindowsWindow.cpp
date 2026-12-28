#include "WindowsWindow.h"

#include "WindowsApplication.h"

#include <string>
#include <string_view>
#include <algorithm>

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
        if (!AdjustWindowRectExForDpi(&rect, style, FALSE, ExStyle, GetDpiForSystem()))
            return false;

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

        if (!CreateRenderSurface(instanceHandle))
        {
            Destroy();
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
        if (m_RenderWindowHandle != nullptr)
        {
            const HWND renderWindowHandle = m_RenderWindowHandle;
            m_RenderWindowHandle = nullptr;
            DestroyWindow(renderWindowHandle);
        }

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

    void* WindowsWindow::GetRenderNativeHandle() const noexcept
    {
        return m_RenderWindowHandle != nullptr ? m_RenderWindowHandle : m_WindowHandle;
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

    bool WindowsWindow::GetOuterSizeForDpi(UINT dpi, SIZE& size) const noexcept
    {
        // The swap chain resolution is a physical client size. Only the frame and
        // caption scale when a restored game window moves between monitors.
        if (!m_WindowHandle || !dpi || !m_Width || !m_Height || IsIconic(m_WindowHandle) || IsZoomed(m_WindowHandle))
            return false;
        RECT rect{0, 0, static_cast<LONG>(m_Width), static_cast<LONG>(m_Height)};
        if (!AdjustWindowRectExForDpi(&rect, static_cast<DWORD>(GetWindowLongPtrW(m_WindowHandle, GWL_STYLE)),
            GetMenu(m_WindowHandle) != nullptr, static_cast<DWORD>(GetWindowLongPtrW(m_WindowHandle, GWL_EXSTYLE)), dpi))
            return false;
        size = {rect.right - rect.left, rect.bottom - rect.top};
        return true;
    }

    void WindowsWindow::ResizeRenderSurface(std::uint32_t width, std::uint32_t height) noexcept
    {
        if (m_WindowHandle == nullptr || m_RenderWindowHandle == nullptr)
        {
            return;
        }

        RECT clientRect{};
        if (GetClientRect(m_WindowHandle, &clientRect))
        {
            width = static_cast<std::uint32_t>(
                std::max<LONG>(clientRect.right - clientRect.left, 0));
            height = static_cast<std::uint32_t>(
                std::max<LONG>(clientRect.bottom - clientRect.top, 0));
        }

        MoveWindow(m_RenderWindowHandle,
            0,
            0,
            static_cast<int>(std::max(width, 1u)),
            static_cast<int>(std::max(height, 1u)),
            FALSE);
    }

    void WindowsWindow::MarkDestroyed() noexcept
    {
        m_WindowHandle = nullptr;
        m_RenderWindowHandle = nullptr;
    }

    bool WindowsWindow::CreateRenderSurface(HINSTANCE instanceHandle)
    {
        if (m_WindowHandle == nullptr)
        {
            return false;
        }

        RECT clientRect{};
        if (!GetClientRect(m_WindowHandle, &clientRect))
        {
            return false;
        }

        const int width = static_cast<int>(
            std::max<LONG>(clientRect.right - clientRect.left, 1));
        const int height = static_cast<int>(
            std::max<LONG>(clientRect.bottom - clientRect.top, 1));

        constexpr DWORD renderStyle = WS_CHILD | WS_VISIBLE | WS_DISABLED;
        m_RenderWindowHandle = CreateWindowExW(
            0,
            L"STATIC",
            L"",
            renderStyle,
            0,
            0,
            width,
            height,
            m_WindowHandle,
            nullptr,
            instanceHandle,
            nullptr);

        return m_RenderWindowHandle != nullptr;
    }
}
