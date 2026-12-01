#pragma once

#include "Application.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <windowsx.h>

#include <cstdint>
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

        void BeginRun() noexcept override;
        void SetMessageHandler(IApplicationMessageHandler* messageHandler) override;
        Ant::SharedPtr<IWindow> MakeWindow(const WindowDesc& desc) override;
        void PumpMessages(float timeDeltaSeconds) override;
        bool ShouldQuit() const noexcept override;
        void RequestQuit() noexcept override;
        [[nodiscard]] CloseRequestResult RequestClose(
            IWindow& window,
            CloseReason reason) override;
        [[nodiscard]] CloseResolutionStatus ResolveDeferredClose(
            IWindow& window,
            CloseRequestId requestId,
            CloseResolution resolution) noexcept override;

        LRESULT ProcessMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    private:
        bool RegisterWindowClass();
        void UnregisterWindowClass();
        WindowsWindow* FindWindow(HWND hwnd) const;
        WindowsWindow* FindTrackedWindow(IWindow& window) const noexcept;
        CloseRequestId AllocateCloseRequestId() noexcept;
        bool IsCloseRequestIdLive(CloseRequestId requestId) const noexcept;
        void InvalidateCloseRequests() noexcept;
        void InvalidateCloseRequest(WindowsWindow* window) noexcept;
        void LogTerminalBypass(const char* reason) const noexcept;
        bool ShouldProcessInput(const WindowsWindow* window) const noexcept;
        void TrackWindowResizeDuringSizeMove(std::uint32_t width, std::uint32_t height) noexcept;
        void NotifyWindowResize(WindowsWindow& window, std::uint32_t width, std::uint32_t height);
        void SynchronizeWindowClientSize(WindowsWindow& window);
        void TraceWindowGeometry(
            const WindowsWindow* window,
            HWND hwnd,
            UINT message,
            WPARAM wParam,
            LPARAM lParam,
            const char* phase) const;
        void TraceAllWindowGeometries(const char* phase) const;

        static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

        enum class PendingClosePhase : std::uint8_t
        {
            Notifying,
            Deferred,
        };

        struct PendingCloseRequest final
        {
            CloseRequestId m_RequestId;
            CloseReason m_Reason = CloseReason::WindowClose;
            PendingClosePhase m_Phase = PendingClosePhase::Notifying;
        };

        HINSTANCE m_InstanceHandle = nullptr;
        ATOM m_WindowClassAtom = 0;
        IApplicationMessageHandler* m_MessageHandler = nullptr;
        std::unordered_map<HWND, WindowsWindow*> m_Windows;
        std::unordered_map<WindowsWindow*, PendingCloseRequest> m_PendingCloseRequests;
        std::uint64_t m_NextCloseRequestValue = 1;
        bool m_bShouldQuit = false;
        bool m_bRawMouseRegistered = false;
        bool m_bInSizeMove = false;
        bool m_bResizedDuringSizeMove = false;
        std::uint32_t m_SizeMoveTraceFrames = 0;
        std::uint32_t m_SizeMoveWidth = 0;
        std::uint32_t m_SizeMoveHeight = 0;
    };
}
