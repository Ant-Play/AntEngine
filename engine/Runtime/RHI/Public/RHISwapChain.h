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
    };
}
