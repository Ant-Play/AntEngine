#pragma once

#include "Misc/Guid.h"
#include "Misc/Result.h"

#include <compare>
#include <string>
#include <string_view>

namespace Ant::Asset
{
    struct AssetId final
    {
        Ant::Guid m_Guid;
        bool m_bPersistent = false;

        [[nodiscard]] static Ant::Result<AssetId, std::string> Parse(std::string_view text);
        [[nodiscard]] static Ant::Result<AssetId, std::string> Persistent(Ant::Guid guid);

        [[nodiscard]] bool IsPersistent() const noexcept;
        [[nodiscard]] std::string ToString() const;

        friend constexpr bool operator==(const AssetId&, const AssetId&) noexcept = default;
        friend constexpr auto operator<=>(const AssetId&, const AssetId&) noexcept = default;
    };
}
