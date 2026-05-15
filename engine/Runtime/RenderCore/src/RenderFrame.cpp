#include <Ant/RenderCore/RenderFrame.h>

namespace Ant::Render
{
    void RenderFrame::Advance(std::uint32_t backBufferIndex) noexcept
    {
        ++m_FrameIndex;
        m_BackBufferIndex = backBufferIndex;
    }

    std::uint64_t RenderFrame::GetFrameIndex() const noexcept
    {
        return m_FrameIndex;
    }

    std::uint32_t RenderFrame::GetBackBufferIndex() const noexcept
    {
        return m_BackBufferIndex;
    }
}
