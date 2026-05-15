#pragma once

#include <Ant/RHI/RHIDevice.h>
#include <Ant/RHI/RHISwapChain.h>

namespace Ant::Render
{
    struct FrameRenderContext
    {
        constexpr FrameRenderContext() noexcept = default;

        constexpr FrameRenderContext(
            Ant::RHI::IRHICommandList& commandList,
            Ant::RHI::IRHISwapChain& swapChain) noexcept
            : m_CommandList(&commandList)
            , m_SwapChain(&swapChain)
        {
        }

        Ant::RHI::IRHICommandList* m_CommandList = nullptr;
        Ant::RHI::IRHISwapChain* m_SwapChain = nullptr;
    };
}
