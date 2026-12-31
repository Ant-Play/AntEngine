#include "Cryptography/Sha256.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace Ant
{
    namespace
    {
        constexpr std::array<std::uint32_t, 64> RoundConstants = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
            0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
            0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
            0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
            0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
            0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
            0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
            0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
            0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
        };
    }

    void Sha256Hasher::Update(std::span<const std::byte> bytes) noexcept
    {
        if (m_bFinalized)
        {
            return;
        }

        m_ByteCount += static_cast<std::uint64_t>(bytes.size());
        std::size_t offset = 0;
        if (m_BufferSize != 0)
        {
            const std::size_t copied =
                std::min(bytes.size(), m_Buffer.size() - m_BufferSize);
            for (std::size_t index = 0; index < copied; ++index)
            {
                m_Buffer[m_BufferSize + index] =
                    std::to_integer<std::uint8_t>(bytes[index]);
            }
            m_BufferSize += copied;
            offset += copied;
            if (m_BufferSize == m_Buffer.size())
            {
                Transform(m_Buffer.data());
                m_BufferSize = 0;
            }
            else
            {
                return;
            }
        }

        while (bytes.size() - offset >= m_Buffer.size())
        {
            std::array<std::uint8_t, 64> block{};
            for (std::size_t index = 0; index < block.size(); ++index)
            {
                block[index] = std::to_integer<std::uint8_t>(bytes[offset + index]);
            }
            Transform(block.data());
            offset += block.size();
        }

        const std::size_t remaining = bytes.size() - offset;
        for (std::size_t index = 0; index < remaining; ++index)
        {
            m_Buffer[index] = std::to_integer<std::uint8_t>(bytes[offset + index]);
        }
        m_BufferSize = remaining;
    }

    Sha256Digest Sha256Hasher::Finalize() noexcept
    {
        if (m_bFinalized)
        {
            return m_FinalDigest;
        }

        const std::uint64_t bitCount = m_ByteCount * 8u;
        m_Buffer[m_BufferSize++] = 0x80u;
        if (m_BufferSize > 56u)
        {
            std::fill(
                m_Buffer.begin() + static_cast<std::ptrdiff_t>(m_BufferSize),
                m_Buffer.end(),
                std::uint8_t{0});
            Transform(m_Buffer.data());
            m_BufferSize = 0;
        }
        std::fill(
            m_Buffer.begin() + static_cast<std::ptrdiff_t>(m_BufferSize),
            m_Buffer.begin() + 56,
            std::uint8_t{0});
        for (std::size_t index = 0; index < 8u; ++index)
        {
            m_Buffer[63u - index] =
                static_cast<std::uint8_t>(bitCount >> (index * 8u));
        }
        Transform(m_Buffer.data());

        for (std::size_t word = 0; word < m_State.size(); ++word)
        {
            for (std::size_t byte = 0; byte < 4u; ++byte)
            {
                m_FinalDigest[word * 4u + byte] = static_cast<std::uint8_t>(
                    m_State[word] >> ((3u - byte) * 8u));
            }
        }
        m_bFinalized = true;
        return m_FinalDigest;
    }

    void Sha256Hasher::Transform(const std::uint8_t* block) noexcept
    {
        std::array<std::uint32_t, 64> schedule{};
        for (std::size_t index = 0; index < 16u; ++index)
        {
            const std::size_t offset = index * 4u;
            schedule[index] =
                (static_cast<std::uint32_t>(block[offset]) << 24u) |
                (static_cast<std::uint32_t>(block[offset + 1u]) << 16u) |
                (static_cast<std::uint32_t>(block[offset + 2u]) << 8u) |
                static_cast<std::uint32_t>(block[offset + 3u]);
        }
        for (std::size_t index = 16u; index < schedule.size(); ++index)
        {
            const std::uint32_t s0 =
                std::rotr(schedule[index - 15u], 7) ^
                std::rotr(schedule[index - 15u], 18) ^
                (schedule[index - 15u] >> 3u);
            const std::uint32_t s1 =
                std::rotr(schedule[index - 2u], 17) ^
                std::rotr(schedule[index - 2u], 19) ^
                (schedule[index - 2u] >> 10u);
            schedule[index] = schedule[index - 16u] + s0 +
                schedule[index - 7u] + s1;
        }

        std::uint32_t a = m_State[0];
        std::uint32_t b = m_State[1];
        std::uint32_t c = m_State[2];
        std::uint32_t d = m_State[3];
        std::uint32_t e = m_State[4];
        std::uint32_t f = m_State[5];
        std::uint32_t g = m_State[6];
        std::uint32_t h = m_State[7];

        for (std::size_t index = 0; index < schedule.size(); ++index)
        {
            const std::uint32_t sum1 =
                std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const std::uint32_t choice = (e & f) ^ ((~e) & g);
            const std::uint32_t temporary1 =
                h + sum1 + choice + RoundConstants[index] + schedule[index];
            const std::uint32_t sum0 =
                std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temporary2 = sum0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temporary1;
            d = c;
            c = b;
            b = a;
            a = temporary1 + temporary2;
        }

        m_State[0] += a;
        m_State[1] += b;
        m_State[2] += c;
        m_State[3] += d;
        m_State[4] += e;
        m_State[5] += f;
        m_State[6] += g;
        m_State[7] += h;
    }

    Sha256Digest ComputeSha256(std::span<const std::byte> bytes) noexcept
    {
#if defined(_WIN32) && defined(BCRYPT_SHA256_ALG_HANDLE)
        // Large immutable asset buffers can use the OS provider in one call.
        // CNG documents pbInput as read-only despite the non-const signature.
        // Never truncate a size or return a partial result on provider failure.
        if (bytes.size() >= 64 * 1024 && bytes.size() <= std::numeric_limits<ULONG>::max())
        {
            Sha256Digest digest{};
            auto* input = reinterpret_cast<PUCHAR>(const_cast<std::byte*>(bytes.data()));
            if (BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                    input, static_cast<ULONG>(bytes.size()), digest.data(), static_cast<ULONG>(digest.size()))))
                return digest;
        }
#endif
        Sha256Hasher hasher;
        hasher.Update(bytes);
        return hasher.Finalize();
    }
}
