#pragma once

#include "RHIFrame.h"

#include <cstdint>

namespace Ant::RHI
{
    struct SwapChainDesc
    {
        void* m_NativeWindowHandle = nullptr;
        std::uint32_t m_Width = 1280;
        std::uint32_t m_Height = 720;
        std::uint32_t m_BackBufferCount = 2;
        Format m_Format = Format::B8G8R8A8Unorm;
        bool m_bEnableVSync = true;
        // Zero keeps backend-default presentation. This is an optional windowed VSync policy.
        std::uint32_t m_MaxWindowFrameLatency = 0;
        bool m_bAllowWindowedTearing = false;
    };

    enum class FrameOpportunity : std::uint8_t
    {
        Unavailable,
        Ready,
        WindowMessages,
        SurfaceUnavailable,
        TimedOut,
        Failed,
        Count,
    };

    struct PresentTearingStatus
    {
        bool m_bSupported = false;
        bool m_bActive = false;
    };

    class IRHISwapChain
    {
    public:
        virtual ~IRHISwapChain() = default;
        virtual std::uint32_t GetCurrentBackBufferIndex() const = 0;
        // Resize is a backend operation and requires a non-zero extent.
        // Window minimization is represented and deferred by the renderer.
        virtual void Resize(std::uint32_t width, std::uint32_t height) = 0;
        virtual void Present(bool bEnableVSync) = 0;
        [[nodiscard]] virtual bool WasLastPresentAccepted() const noexcept { return true; }
        [[nodiscard]] virtual PresentTearingStatus GetPresentTearingStatus() const noexcept { return {}; }
        [[nodiscard]] virtual std::uint32_t GetActiveWindowFrameLatency() const noexcept { return 0; }
        [[nodiscard]] virtual FrameOpportunity WaitForFrameOpportunity(std::uint32_t) noexcept
        {
            return FrameOpportunity::Unavailable;
        }
    };
}
