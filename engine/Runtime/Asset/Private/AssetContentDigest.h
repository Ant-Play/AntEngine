#pragma once

#include "Cryptography/Sha256.h"

#include <array>
#include <cstddef>
#include <span>

namespace Ant::Asset::Private
{
    [[nodiscard]] inline std::array<std::byte, 32> ComputeSha256(
        std::span<const std::byte> content) noexcept
    {
        const Ant::Sha256Digest digest = Ant::ComputeSha256(content);
        std::array<std::byte, 32> bytes{};
        for (std::size_t index = 0; index < digest.size(); ++index)
        {
            bytes[index] = static_cast<std::byte>(digest[index]);
        }
        return bytes;
    }
}
