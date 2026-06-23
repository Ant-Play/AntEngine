#pragma once

#include <cstdint>
#include <limits>

namespace Ant::Scene
{
    struct ActorHandle final
    {
        static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

        std::uint32_t m_Index = InvalidIndex;
        std::uint32_t m_Generation = 0;

        constexpr ActorHandle() noexcept = default;
        constexpr ActorHandle(std::uint32_t index, std::uint32_t generation) noexcept
            : m_Index(index)
            , m_Generation(generation)
        {
        }

        constexpr bool IsValid() const noexcept
        {
            return m_Index != InvalidIndex && m_Generation != 0;
        }

        friend constexpr bool operator==(const ActorHandle&, const ActorHandle&) noexcept = default;
    };

    struct ComponentHandle final
    {
        static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

        std::uint32_t m_Index = InvalidIndex;
        std::uint32_t m_Generation = 0;

        constexpr ComponentHandle() noexcept = default;
        constexpr ComponentHandle(std::uint32_t index, std::uint32_t generation) noexcept
            : m_Index(index)
            , m_Generation(generation)
        {
        }

        constexpr bool IsValid() const noexcept
        {
            return m_Index != InvalidIndex && m_Generation != 0;
        }

        friend constexpr bool operator==(const ComponentHandle&, const ComponentHandle&) noexcept = default;
    };
}
