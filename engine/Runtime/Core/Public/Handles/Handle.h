#pragma once

#include <cstdint>
#include <limits>

namespace Ant::Core
{
    template <typename TTag>
    struct Handle final
    {
        static constexpr std::uint32_t InvalidIndex =
            std::numeric_limits<std::uint32_t>::max();

        std::uint32_t m_Index = InvalidIndex;
        std::uint32_t m_Generation = 0;

        constexpr Handle() noexcept = default;

        constexpr Handle(std::uint32_t index, std::uint32_t generation) noexcept
            : m_Index(index)
            , m_Generation(generation)
        {
        }

        [[nodiscard]] constexpr bool IsValid() const noexcept
        {
            return m_Index != InvalidIndex && m_Generation != 0;
        }

        friend constexpr bool operator==(const Handle&, const Handle&) noexcept = default;
    };
}
