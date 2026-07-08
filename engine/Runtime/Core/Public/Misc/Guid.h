#pragma once

#include "Misc/Result.h"

#include <compare>
#include <cstdint>
#include <string>
#include <string_view>

namespace Ant
{
    struct Guid final
    {
        std::uint32_t m_A = 0;
        std::uint32_t m_B = 0;
        std::uint32_t m_C = 0;
        std::uint32_t m_D = 0;

        [[nodiscard]] static Guid NewGuid();
        [[nodiscard]] static Result<Guid, std::string> Parse(std::string_view text);
        [[nodiscard]] static constexpr Guid Zero() noexcept { return {}; }
        [[nodiscard]] constexpr bool IsZero() const noexcept
        {
            return m_A == 0 && m_B == 0 && m_C == 0 && m_D == 0;
        }

        [[nodiscard]] std::string ToString() const;

        friend constexpr bool operator==(const Guid&, const Guid&) noexcept = default;
        friend constexpr auto operator<=>(const Guid&, const Guid&) noexcept = default;
    };
}
