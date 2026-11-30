#pragma once

#include <cstdint>

namespace Ant::Reflection
{
    class SchemaFingerprint final
    {
    public:
        constexpr SchemaFingerprint() noexcept = default;
        constexpr SchemaFingerprint(std::uint64_t lane0, std::uint64_t lane1) noexcept
            : m_Lane0(lane0)
            , m_Lane1(lane1)
        {
        }

        [[nodiscard]] constexpr bool IsValid() const noexcept
        {
            return m_Lane0 != 0u || m_Lane1 != 0u;
        }

        [[nodiscard]] constexpr std::uint64_t GetLane0() const noexcept
        {
            return m_Lane0;
        }

        [[nodiscard]] constexpr std::uint64_t GetLane1() const noexcept
        {
            return m_Lane1;
        }

        [[nodiscard]] static constexpr SchemaFingerprint NormalizeComputedForTesting(
            std::uint64_t lane0,
            std::uint64_t lane1) noexcept
        {
            return lane0 == 0u && lane1 == 0u
                ? SchemaFingerprint(0u, 1u)
                : SchemaFingerprint(lane0, lane1);
        }

        friend constexpr bool operator==(
            const SchemaFingerprint&,
            const SchemaFingerprint&) noexcept = default;

    private:
        std::uint64_t m_Lane0 = 0;
        std::uint64_t m_Lane1 = 0;
    };
}
