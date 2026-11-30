#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Ant
{
    using Sha256Digest = std::array<std::uint8_t, 32>;

    class Sha256Hasher final
    {
    public:
        void Update(std::span<const std::byte> bytes) noexcept;
        [[nodiscard]] Sha256Digest Finalize() noexcept;

    private:
        void Transform(const std::uint8_t* block) noexcept;

        std::array<std::uint32_t, 8> m_State = {
            0x6a09e667u,
            0xbb67ae85u,
            0x3c6ef372u,
            0xa54ff53au,
            0x510e527fu,
            0x9b05688cu,
            0x1f83d9abu,
            0x5be0cd19u,
        };
        std::array<std::uint8_t, 64> m_Buffer{};
        Sha256Digest m_FinalDigest{};
        std::size_t m_BufferSize = 0;
        std::uint64_t m_ByteCount = 0;
        bool m_bFinalized = false;
    };

    [[nodiscard]] Sha256Digest ComputeSha256(
        std::span<const std::byte> bytes) noexcept;
}
