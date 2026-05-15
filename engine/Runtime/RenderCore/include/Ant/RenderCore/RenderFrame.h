#pragma once

#include <cstdint>

namespace Ant::Render
{
    class RenderFrame
    {
    public:
        void Advance(std::uint32_t backBufferIndex) noexcept;

        [[nodiscard]] std::uint64_t GetFrameIndex() const noexcept;
        [[nodiscard]] std::uint32_t GetBackBufferIndex() const noexcept;

    private:
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
    };
}
