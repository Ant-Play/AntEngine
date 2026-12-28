#include "WindowsApplication.h"

#include "WindowsWindow.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogWindow, Log, VeryVerbose);

namespace Ant::Application
{
    namespace
    {
        WindowsApplication* g_WindowsApplication = nullptr;
        constexpr const char* DebugUITraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
        constexpr const char* DebugUITraceFileName = "AntEditorDebugUITrace.log";
        constexpr std::uint32_t PostSizeMoveTraceFrameCount = 120;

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

        bool IsDebugUITraceEnabled()
        {
            static const bool bEnabled = []
            {
                char value[32] = {};
                const DWORD length = GetEnvironmentVariableA(
                    DebugUITraceEnvironmentVariable,
                    value,
                    static_cast<DWORD>(sizeof(value)));
                return length > 0 && !(value[0] == '0' && value[1] == '\0');
            }();
            return bEnabled;
        }

        void AppendDebugUITraceLine(const std::string& line)
        {
            if (!IsDebugUITraceEnabled())
            {
                return;
            }

            static bool bWroteHeader = false;
            std::ofstream trace(DebugUITraceFileName, std::ios::app);
            if (trace)
            {
                if (!bWroteHeader)
                {
                    trace << "=== AntEditor Windows trace enabled by "
                          << DebugUITraceEnvironmentVariable << " ===\n";
                    bWroteHeader = true;
                }
                trace << line << '\n';
            }

            std::string debugLine = line;
            debugLine.push_back('\n');
            OutputDebugStringA(debugLine.c_str());
        }

        const char* WindowMessageName(UINT message) noexcept
        {
            switch (message)
            {
            case WM_ENTERSIZEMOVE:
                return "WM_ENTERSIZEMOVE";
            case WM_EXITSIZEMOVE:
                return "WM_EXITSIZEMOVE";
            case WM_SIZE:
                return "WM_SIZE";
            case WM_SIZING:
                return "WM_SIZING";
            case WM_MOVE:
                return "WM_MOVE";
            case WM_MOVING:
                return "WM_MOVING";
            case WM_WINDOWPOSCHANGING:
                return "WM_WINDOWPOSCHANGING";
            case WM_WINDOWPOSCHANGED:
                return "WM_WINDOWPOSCHANGED";
            case WM_NCCALCSIZE:
                return "WM_NCCALCSIZE";
            case WM_NCPAINT:
                return "WM_NCPAINT";
            case WM_PAINT:
                return "WM_PAINT";
            case WM_DISPLAYCHANGE:
                return "WM_DISPLAYCHANGE";
            case WM_DPICHANGED:
                return "WM_DPICHANGED";
            default:
                return "Other";
            }
        }

        bool ShouldTraceWindowMessage(UINT message) noexcept
        {
            switch (message)
            {
            case WM_ENTERSIZEMOVE:
            case WM_EXITSIZEMOVE:
            case WM_SIZE:
            case WM_SIZING:
            case WM_MOVE:
            case WM_MOVING:
            case WM_WINDOWPOSCHANGING:
            case WM_WINDOWPOSCHANGED:
            case WM_NCCALCSIZE:
            case WM_NCPAINT:
            case WM_PAINT:
            case WM_DISPLAYCHANGE:
            case WM_DPICHANGED:
                return true;
            default:
                return false;
            }
        }

        void TraceRect(std::ostringstream& stream, const char* name, const RECT& rect)
        {
            stream << ' ' << name << "=("
                   << rect.left << ','
                   << rect.top << ','
                   << rect.right << ','
                   << rect.bottom << ')';
        }

        bool TryGetDwmExtendedFrameBounds(HWND hwnd, RECT& bounds) noexcept
        {
            using DwmGetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);
            constexpr DWORD ExtendedFrameBoundsAttribute = 9;

            static const DwmGetWindowAttributeFn getWindowAttribute = []
            {
                HMODULE dwmModule = LoadLibraryW(L"dwmapi.dll");
                if (dwmModule == nullptr)
                {
                    return DwmGetWindowAttributeFn{};
                }

                return reinterpret_cast<DwmGetWindowAttributeFn>(
                    GetProcAddress(dwmModule, "DwmGetWindowAttribute"));
            }();

            return getWindowAttribute != nullptr &&
                SUCCEEDED(getWindowAttribute(
                    hwnd,
                    ExtendedFrameBoundsAttribute,
                    &bounds,
                    static_cast<DWORD>(sizeof(bounds))));
        }

        void EnableProcessDpiAwareness()
        {
            if (SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
            {
                return;
            }

            SetProcessDPIAware();
        }
    }

    WindowsApplication::WindowsApplication()
        : m_InstanceHandle(GetModuleHandleW(nullptr))
    {
        EnableProcessDpiAwareness();
        ANT_CHECK(g_WindowsApplication == nullptr);
        g_WindowsApplication = this;
        ANT_CHECK(RegisterWindowClass());
    }

    WindowsApplication::~WindowsApplication()
    {
        InvalidateCloseRequests();
        if (m_bRawMouseRegistered)
        {
            RAWINPUTDEVICE mouse{ 1, 2, RIDEV_REMOVE, nullptr };
            (void)RegisterRawInputDevices(&mouse, 1, sizeof(mouse));
        }
        UnregisterWindowClass();
        g_WindowsApplication = nullptr;
    }

    const wchar_t* WindowsApplication::GetWindowClassName() noexcept
    {
        return L"AntEngineWindow";
    }

    void WindowsApplication::BeginRun() noexcept
    {
        m_bShouldQuit = false;
        InvalidateCloseRequests();
    }

    void WindowsApplication::SetMessageHandler(IApplicationMessageHandler* messageHandler)
    {
        if (m_MessageHandler != messageHandler)
        {
            InvalidateCloseRequests();
        }
        m_MessageHandler = messageHandler;
    }

    Ant::SharedPtr<IWindow> WindowsApplication::MakeWindow(const WindowDesc& desc)
    {
        auto window = Ant::MakeShared<WindowsWindow>(*this, desc);
        if (!window->Initialize(m_InstanceHandle))
        {
            ANT_LOG(LogWindow, Error, "Failed to create Windows window '{}'", desc.m_Title);
            return nullptr;
        }

        m_Windows.emplace(window->GetHwnd(), window.Get());
        if (desc.m_bEnableRawMouse && !m_bRawMouseRegistered)
        {
            RAWINPUTDEVICE mouse{ 1, 2, 0, nullptr };
            if (!RegisterRawInputDevices(&mouse, 1, sizeof(mouse)))
            {
                ANT_LOG(LogWindow, Error, "Could not register relative mouse input");
                return nullptr;
            }
            m_bRawMouseRegistered = true;
        }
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
                if (!m_bShouldQuit)
                {
                    LogTerminalBypass("WM_QUIT");
                }
                RequestQuit();
                continue;
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        if (m_SizeMoveTraceFrames > 0)
        {
            TraceAllWindowGeometries("post-size-move-frame");
            --m_SizeMoveTraceFrames;
        }
    }

    bool WindowsApplication::ShouldQuit() const noexcept
    {
        return m_bShouldQuit;
    }

    void WindowsApplication::RequestQuit() noexcept
    {
        if (m_bShouldQuit)
        {
            return;
        }

        m_bShouldQuit = true;
        InvalidateCloseRequests();
    }

    CloseRequestResult WindowsApplication::RequestClose(
        IWindow& requestedWindow,
        CloseReason reason)
    {
        if (m_bShouldQuit)
        {
            return {};
        }

        WindowsWindow* window = FindTrackedWindow(requestedWindow);
        if (window == nullptr)
        {
            return {};
        }

        const bool bFatal = reason == CloseReason::FatalShutdown;
        if (bFatal)
        {
            for (const auto& [pendingWindow, pendingRequest] : m_PendingCloseRequests)
            {
                (void)pendingWindow;
                if (pendingRequest.m_Reason == CloseReason::FatalShutdown)
                {
                    return CloseRequestResult{
                        .m_RequestId = pendingRequest.m_RequestId,
                        .m_Status = CloseRequestStatus::Allowed,
                    };
                }
            }
        }

        if (!bFatal)
        {
            const auto pending = m_PendingCloseRequests.find(window);
            if (pending != m_PendingCloseRequests.end())
            {
                return CloseRequestResult{
                    .m_RequestId = pending->second.m_RequestId,
                    .m_Status = CloseRequestStatus::Coalesced,
                };
            }
        }
        if (bFatal)
        {
            InvalidateCloseRequests();
        }

        const CloseRequestId requestId = AllocateCloseRequestId();
        m_PendingCloseRequests.emplace(
            window,
            PendingCloseRequest{
                .m_RequestId = requestId,
                .m_Reason = reason,
                .m_Phase = PendingClosePhase::Notifying,
            });

        CloseDecision decision = CloseDecision::Allow;
        if (m_MessageHandler != nullptr)
        {
            try
            {
                decision = m_MessageHandler->OnCloseRequested(
                    requestedWindow,
                    requestId,
                    reason);
            }
            catch (...)
            {
                decision = CloseDecision::Cancel;
                try
                {
                    ANT_LOG(
                        LogWindow,
                        Error,
                        "[ApplicationClose] Action={} Reason=HandlerException RequestId={}",
                        bFatal ? "Ignore" : "Cancel",
                        requestId.m_Value);
                }
                catch (...)
                {
                    OutputDebugStringA(
                        "[ApplicationClose] Reason=HandlerException\n");
                }
            }
        }

        auto current = m_PendingCloseRequests.find(window);
        if (bFatal)
        {
            InvalidateCloseRequests();
            return CloseRequestResult{
                .m_RequestId = requestId,
                .m_Status = CloseRequestStatus::Allowed,
            };
        }

        if (current == m_PendingCloseRequests.end() ||
            current->second.m_RequestId != requestId)
        {
            return {};
        }

        if (m_bShouldQuit || FindTrackedWindow(requestedWindow) != window)
        {
            m_PendingCloseRequests.erase(current);
            return {};
        }

        switch (decision)
        {
        case CloseDecision::Allow:
            m_PendingCloseRequests.erase(current);
            return CloseRequestResult{
                .m_RequestId = requestId,
                .m_Status = CloseRequestStatus::Allowed,
            };

        case CloseDecision::Cancel:
            m_PendingCloseRequests.erase(current);
            return CloseRequestResult{
                .m_RequestId = requestId,
                .m_Status = CloseRequestStatus::Canceled,
            };

        case CloseDecision::Defer:
            current->second.m_Phase = PendingClosePhase::Deferred;
            return CloseRequestResult{
                .m_RequestId = requestId,
                .m_Status = CloseRequestStatus::Deferred,
            };

        default:
            m_PendingCloseRequests.erase(current);
            try
            {
                ANT_LOG(
                    LogWindow,
                    Error,
                    "[ApplicationClose] Action=Cancel Reason=InvalidDecision RequestId={}",
                    requestId.m_Value);
            }
            catch (...)
            {
                OutputDebugStringA(
                    "[ApplicationClose] Action=Cancel Reason=InvalidDecision\n");
            }
            return CloseRequestResult{
                .m_RequestId = requestId,
                .m_Status = CloseRequestStatus::Canceled,
            };
        }
    }

    CloseResolutionStatus WindowsApplication::ResolveDeferredClose(
        IWindow& requestedWindow,
        CloseRequestId requestId,
        CloseResolution resolution) noexcept
    {
        if (!requestId.IsValid() ||
            (resolution != CloseResolution::Allow && resolution != CloseResolution::Cancel))
        {
            return CloseResolutionStatus::RejectedInvalid;
        }

        WindowsWindow* window = FindTrackedWindow(requestedWindow);
        if (window == nullptr)
        {
            return IsCloseRequestIdLive(requestId)
                ? CloseResolutionStatus::RejectedWrongWindow
                : CloseResolutionStatus::RejectedStaleOrDuplicate;
        }

        auto pending = m_PendingCloseRequests.find(window);
        if (pending == m_PendingCloseRequests.end() ||
            pending->second.m_RequestId != requestId)
        {
            return IsCloseRequestIdLive(requestId)
                ? CloseResolutionStatus::RejectedWrongWindow
                : CloseResolutionStatus::RejectedStaleOrDuplicate;
        }

        if (pending->second.m_Phase != PendingClosePhase::Deferred)
        {
            return CloseResolutionStatus::RejectedNotDeferred;
        }

        m_PendingCloseRequests.erase(pending);
        return resolution == CloseResolution::Allow
            ? CloseResolutionStatus::AppliedAllow
            : CloseResolutionStatus::AppliedCancel;
    }

    LRESULT WindowsApplication::ProcessMessage(
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        WindowsWindow* window = FindWindow(hwnd);
        if (ShouldTraceWindowMessage(message))
        {
            TraceWindowGeometry(window, hwnd, message, wParam, lParam, "pre-raw");
        }

        switch (message)
        {
        case WM_CLOSE:
            try
            {
                if (window == nullptr || FindTrackedWindow(*window) == nullptr)
                {
                    if (!m_bShouldQuit)
                    {
                        LogTerminalBypass("UntrackedWindowClose");
                    }
                    RequestQuit();
                    return 0;
                }

                const CloseRequestResult result = RequestClose(
                    *window,
                    CloseReason::WindowClose);
                if (result.m_Status == CloseRequestStatus::Allowed)
                {
                    RequestQuit();
                }
            }
            catch (...)
            {
                try
                {
                    ANT_LOG(
                        LogWindow,
                        Error,
                        "[ApplicationClose] Action=Cancel Reason=DispatchException");
                }
                catch (...)
                {
                    OutputDebugStringA(
                        "[ApplicationClose] Action=Cancel Reason=DispatchException\n");
                }
            }
            return 0;

        case WM_DESTROY:
            if (!m_bShouldQuit)
            {
                LogTerminalBypass("WM_DESTROY");
            }
            if (window != nullptr)
            {
                InvalidateCloseRequest(window);
                window->MarkDestroyed();
            }
            m_Windows.erase(hwnd);
            RequestQuit();
            return 0;

        default:
            break;
        }

        if (ShouldProcessInput(window) && (message == WM_SETFOCUS || message == WM_KILLFOCUS))
        {
            const auto type = message == WM_SETFOCUS ? InputEventType::FocusGained : InputEventType::FocusLost;
            (void)m_MessageHandler->OnWindowInput(*window, InputEvent{ .m_Type = type });
        }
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
                if (ShouldTraceWindowMessage(message))
                {
                    TraceWindowGeometry(window, hwnd, message, wParam, lParam, "raw-handled");
                }
                return static_cast<LRESULT>(rawMessageResult.m_Result);
            }
        }

        switch (message)
        {
        case WM_GETDPISCALEDSIZE:
            if (window && lParam && window->GetOuterSizeForDpi(static_cast<UINT>(wParam), *reinterpret_cast<SIZE*>(lParam)))
                return TRUE;
            break;

        case WM_DPICHANGED:
        {
            SIZE outer{};
            if (window && lParam && window->GetOuterSizeForDpi(LOWORD(wParam), outer))
            {
                const auto proposed = *reinterpret_cast<const RECT*>(lParam);
                // Windows retains the old non-client dimensions on a move if this
                // notification is ignored. Commit the new frame before WM_SIZE.
                if (SetWindowPos(hwnd, nullptr, proposed.left, proposed.top, outer.cx, outer.cy,
                    SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
                {
                    TraceWindowGeometry(window, hwnd, message, wParam, lParam, "dpi-adjusted");
                    return 0;
                }
            }
            break;
        }

        case WM_ENTERSIZEMOVE:
            m_bInSizeMove = true;
            m_bResizedDuringSizeMove = false;
            m_SizeMoveWidth = 0;
            m_SizeMoveHeight = 0;
            TraceWindowGeometry(window, hwnd, message, wParam, lParam, "enter-size-move");
            return 0;

        case WM_SIZE:
            if (window != nullptr)
            {
                const std::uint32_t width = LowWord(lParam);
                const std::uint32_t height = HighWord(lParam);
                if (m_bInSizeMove)
                {
                    TrackWindowResizeDuringSizeMove(width, height);
                    NotifyWindowResize(*window, width, height);
                    TraceWindowGeometry(
                        window,
                        hwnd,
                        message,
                        wParam,
                        lParam,
                        "notify-resize-size-move");
                }
                else
                {
                    NotifyWindowResize(*window, width, height);
                    TraceWindowGeometry(window, hwnd, message, wParam, lParam, "notify-resize");
                }
            }
            return 0;

        case WM_EXITSIZEMOVE:
        {
            if (window != nullptr && m_bResizedDuringSizeMove)
            {
                SynchronizeWindowClientSize(*window);
                m_SizeMoveTraceFrames = PostSizeMoveTraceFrameCount;
                TraceWindowGeometry(window, hwnd, message, wParam, lParam, "exit-size-move-sync");
            }
            else
            {
                TraceWindowGeometry(window, hwnd, message, wParam, lParam, "exit-size-move-no-resize");
            }
            m_bInSizeMove = false;
            m_bResizedDuringSizeMove = false;
            m_SizeMoveWidth = 0;
            m_SizeMoveHeight = 0;
            return 0;
        }

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnWindowInput(*window, InputEvent{
                    .m_Type = InputEventType::KeyDown,
                    .m_Key = { static_cast<std::uint32_t>(wParam), 0, IsKeyRepeat(lParam) } }))
            {
                return 0;
            }
            break;

        case WM_CHAR:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnWindowInput(*window, InputEvent{
                    .m_Type = InputEventType::KeyDown,
                    .m_Key = { 0, static_cast<std::uint32_t>(wParam), false } }))
            {
                return 0;
            }
            break;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnWindowInput(*window, InputEvent{
                    .m_Type = InputEventType::KeyUp,
                    .m_Key = { static_cast<std::uint32_t>(wParam), 0, false } }))
            {
                return 0;
            }
            break;

        case WM_MOUSEMOVE:
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnWindowInput(*window, InputEvent{
                    .m_Type = InputEventType::MouseMove,
                    .m_Mouse = { .m_X = GET_X_LPARAM(lParam), .m_Y = GET_Y_LPARAM(lParam) } }))
            {
                return 0;
            }
            break;

        case WM_INPUT:
            if (ShouldProcessInput(window))
            {
                RAWINPUT input{};
                UINT size = sizeof(input);
                const auto copied = GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, &input,
                    &size, sizeof(RAWINPUTHEADER));
                if (copied != static_cast<UINT>(-1) && copied >= offsetof(RAWINPUT, data) + sizeof(RAWMOUSE) &&
                    input.header.dwType == RIM_TYPEMOUSE && !(input.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE))
                {
                    (void)m_MessageHandler->OnWindowInput(*window, InputEvent{
                        .m_Type = InputEventType::MouseDelta,
                        .m_Mouse = { .m_X = input.data.mouse.lLastX, .m_Y = input.data.mouse.lLastY } });
                }
            }
            // The foreground Raw Input message must reach DefWindowProc for cleanup.
            break;

        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        {
            const bool pressed = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN ||
                message == WM_MBUTTONDOWN;
            const std::uint32_t button = message == WM_LBUTTONDOWN || message == WM_LBUTTONUP ? 0u :
                message == WM_RBUTTONDOWN || message == WM_RBUTTONUP ? 1u : 2u;
            if (ShouldProcessInput(window) &&
                m_MessageHandler->OnWindowInput(*window, InputEvent{
                    .m_Type = pressed ? InputEventType::MouseButtonDown : InputEventType::MouseButtonUp,
                    .m_Mouse = { .m_X = GET_X_LPARAM(lParam), .m_Y = GET_Y_LPARAM(lParam),
                        .m_Button = button } }))
            {
                return 0;
            }
            break;
        }

        case WM_MOUSEWHEEL:
            if (ShouldProcessInput(window))
            {
                const POINT point = ClientPointFromScreen(hwnd, lParam);
                if (m_MessageHandler->OnWindowInput(*window, InputEvent{
                        .m_Type = InputEventType::MouseWheel,
                        .m_Mouse = { .m_X = point.x, .m_Y = point.y,
                            .m_WheelDelta = GET_WHEEL_DELTA_WPARAM(wParam) } }))
                {
                    return 0;
                }
            }
            break;

        default:
            break;
        }

        if (ShouldTraceWindowMessage(message))
        {
            TraceWindowGeometry(window, hwnd, message, wParam, lParam, "def-window-proc");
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

    WindowsWindow* WindowsApplication::FindTrackedWindow(IWindow& requestedWindow) const noexcept
    {
        for (const auto& [hwnd, window] : m_Windows)
        {
            (void)hwnd;
            if (window == &requestedWindow)
            {
                return window;
            }
        }
        return nullptr;
    }

    CloseRequestId WindowsApplication::AllocateCloseRequestId() noexcept
    {
        for (;;)
        {
            CloseRequestId requestId{m_NextCloseRequestValue};
            ++m_NextCloseRequestValue;
            if (m_NextCloseRequestValue == 0)
            {
                m_NextCloseRequestValue = 1;
            }

            if (requestId.IsValid() && !IsCloseRequestIdLive(requestId))
            {
                return requestId;
            }
        }
    }

    bool WindowsApplication::IsCloseRequestIdLive(CloseRequestId requestId) const noexcept
    {
        return std::any_of(
            m_PendingCloseRequests.begin(),
            m_PendingCloseRequests.end(),
            [requestId](const auto& entry)
            {
                return entry.second.m_RequestId == requestId;
            });
    }

    void WindowsApplication::InvalidateCloseRequests() noexcept
    {
        m_PendingCloseRequests.clear();
    }

    void WindowsApplication::InvalidateCloseRequest(WindowsWindow* window) noexcept
    {
        m_PendingCloseRequests.erase(window);
    }

    void WindowsApplication::LogTerminalBypass(const char* reason) const noexcept
    {
        try
        {
            ANT_LOG(
                LogWindow,
                Warning,
                "[ApplicationClose] Action=Bypass Reason={}",
                reason);
        }
        catch (...)
        {
            OutputDebugStringA("[ApplicationClose] Action=Bypass\n");
        }
    }

    bool WindowsApplication::ShouldProcessInput(const WindowsWindow* window) const noexcept
    {
        return window != nullptr && window->AcceptsInput() && m_MessageHandler != nullptr;
    }

    void WindowsApplication::TrackWindowResizeDuringSizeMove(
        std::uint32_t width,
        std::uint32_t height) noexcept
    {
        m_bResizedDuringSizeMove = true;
        m_SizeMoveWidth = width;
        m_SizeMoveHeight = height;
    }

    void WindowsApplication::NotifyWindowResize(
        WindowsWindow& window,
        std::uint32_t width,
        std::uint32_t height)
    {
        window.UpdateSize(width, height);
        window.ResizeRenderSurface(width, height);
        if (m_MessageHandler != nullptr)
        {
            m_MessageHandler->OnWindowResize(window, width, height);
        }
    }

    void WindowsApplication::SynchronizeWindowClientSize(WindowsWindow& window)
    {
        const HWND hwnd = window.GetHwnd();
        if (hwnd == nullptr)
        {
            return;
        }

        RECT clientRect{};
        if (!GetClientRect(hwnd, &clientRect))
        {
            if (m_bResizedDuringSizeMove)
            {
                NotifyWindowResize(window, m_SizeMoveWidth, m_SizeMoveHeight);
            }
            return;
        }

        const LONG clientWidth = clientRect.right - clientRect.left;
        const LONG clientHeight = clientRect.bottom - clientRect.top;
        const std::uint32_t width =
            static_cast<std::uint32_t>(std::max<LONG>(clientWidth, 0));
        const std::uint32_t height =
            static_cast<std::uint32_t>(std::max<LONG>(clientHeight, 0));
        NotifyWindowResize(window, width, height);
    }

    void WindowsApplication::TraceWindowGeometry(
        const WindowsWindow* window,
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam,
        const char* phase) const
    {
        if (!IsDebugUITraceEnabled())
        {
            return;
        }

        std::ostringstream stream;
        stream << "[DebugUI][Win32]"
               << " Phase=" << phase
               << " Message=" << WindowMessageName(message)
               << " MessageId=0x" << std::hex << message
               << " HWND=0x" << reinterpret_cast<std::uintptr_t>(hwnd)
               << std::dec
               << " WParam=" << static_cast<std::uintptr_t>(wParam)
               << " LParam=" << static_cast<std::intptr_t>(lParam)
               << " SizeParam=(" << LowWord(lParam) << 'x' << HighWord(lParam) << ')'
               << " InSizeMove=" << m_bInSizeMove
               << " ResizedDuringSizeMove=" << m_bResizedDuringSizeMove
               << " SizeMoveSize=(" << m_SizeMoveWidth << 'x'
               << m_SizeMoveHeight << ')'
               << " TraceFrames=" << m_SizeMoveTraceFrames;

        if (window != nullptr)
        {
            stream << " CachedWindowSize=("
                   << window->GetWidth() << 'x'
                   << window->GetHeight() << ')';
        }
        else
        {
            stream << " CachedWindowSize=(null)";
        }

        if (hwnd != nullptr)
        {
            RECT clientRect{};
            if (GetClientRect(hwnd, &clientRect))
            {
                TraceRect(stream, "ClientRect", clientRect);
                stream << " ClientSize=("
                       << clientRect.right - clientRect.left << 'x'
                       << clientRect.bottom - clientRect.top << ')';
            }
            else
            {
                stream << " ClientRect=(unavailable)";
            }

            RECT windowRect{};
            if (GetWindowRect(hwnd, &windowRect))
            {
                TraceRect(stream, "WindowRect", windowRect);
            }
            else
            {
                stream << " WindowRect=(unavailable)";
            }

            RECT extendedFrameBounds{};
            if (TryGetDwmExtendedFrameBounds(hwnd, extendedFrameBounds))
            {
                TraceRect(stream, "ExtendedFrameBounds", extendedFrameBounds);
            }
            else
            {
                stream << " ExtendedFrameBounds=(unavailable)";
            }

            POINT clientOrigin{0, 0};
            if (ClientToScreen(hwnd, &clientOrigin))
            {
                stream << " ClientOrigin=("
                       << clientOrigin.x << ','
                       << clientOrigin.y << ')';
            }
            else
            {
                stream << " ClientOrigin=(unavailable)";
            }
        }
        else
        {
            stream << " ClientRect=(null)"
                   << " WindowRect=(null)"
                   << " ClientOrigin=(null)";
        }

        AppendDebugUITraceLine(stream.str());
    }

    void WindowsApplication::TraceAllWindowGeometries(const char* phase) const
    {
        for (const auto& entry : m_Windows)
        {
            TraceWindowGeometry(entry.second, entry.first, 0, 0, 0, phase);
        }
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
