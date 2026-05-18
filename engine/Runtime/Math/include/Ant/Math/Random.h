#pragma once

#include <Ant/Math/MathCommon.h>

#include <cstdint>
#include <limits>

namespace Ant::Math
{
    class RandomStream
    {
    public:
        constexpr RandomStream() noexcept
        {
            Seed(0);
        }

        explicit constexpr RandomStream(std::uint64_t seed) noexcept
        {
            Seed(seed);
        }

        constexpr void Seed(std::uint64_t seed) noexcept
        {
            m_Seed = seed;
            m_State = seed + Increment;
            NextUInt();
        }

        constexpr std::uint64_t InitialSeed() const noexcept
        {
            return m_Seed;
        }

        constexpr std::uint64_t State() const noexcept
        {
            return m_State;
        }

        constexpr std::uint32_t NextUInt() noexcept
        {
            const std::uint64_t oldState = m_State;
            m_State = (oldState * Multiplier) + Increment;

            const std::uint32_t xorshifted = static_cast<std::uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
            const std::uint32_t rotation = static_cast<std::uint32_t>(oldState >> 59u);
            return (xorshifted >> rotation) | (xorshifted << ((0u - rotation) & 31u));
        }

        constexpr float NextFloat() noexcept
        {
            return static_cast<float>(NextUInt() >> 8u) * (1.0f / 16777216.0f);
        }

        constexpr float NextSignedFloat() noexcept
        {
            return (NextFloat() * 2.0f) - 1.0f;
        }

        constexpr int RangeInt(int minInclusive, int maxInclusive) noexcept
        {
            if (maxInclusive < minInclusive)
            {
                const int temp = minInclusive;
                minInclusive = maxInclusive;
                maxInclusive = temp;
            }

            if (minInclusive == maxInclusive)
            {
                return minInclusive;
            }

            const std::uint64_t span = static_cast<std::uint64_t>(static_cast<std::int64_t>(maxInclusive) - static_cast<std::int64_t>(minInclusive)) + 1u;
            if (span >= (std::uint64_t{ 1 } << 32u))
            {
                return static_cast<int>(NextUInt());
            }

            const std::uint64_t range = std::uint64_t{ 1 } << 32u;
            const std::uint64_t limit = range - (range % span);
            std::uint32_t value = NextUInt();
            while (static_cast<std::uint64_t>(value) >= limit)
            {
                value = NextUInt();
            }

            return static_cast<int>(static_cast<std::int64_t>(minInclusive) + static_cast<std::int64_t>(static_cast<std::uint64_t>(value) % span));
        }

        constexpr float RangeFloat(float minInclusive, float maxExclusive) noexcept
        {
            if (maxExclusive < minInclusive)
            {
                const float temp = minInclusive;
                minInclusive = maxExclusive;
                maxExclusive = temp;
            }

            if (minInclusive == maxExclusive)
            {
                return minInclusive;
            }

            return Ant::Math::Lerp(minInclusive, maxExclusive, NextFloat());
        }

        constexpr bool Chance(float probability) noexcept
        {
            return NextFloat() < Clamp(probability, 0.0f, 1.0f);
        }

    private:
        static constexpr std::uint64_t Multiplier = 6364136223846793005ull;
        static constexpr std::uint64_t Increment = 1442695040888963407ull;

        std::uint64_t m_Seed = 0;
        std::uint64_t m_State = Increment;
    };
}
