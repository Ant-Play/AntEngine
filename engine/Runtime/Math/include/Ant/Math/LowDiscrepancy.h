#pragma once

#include <Ant/Math/Vector.h>

#include <cstdint>

namespace Ant::Math
{
    namespace Detail
    {
        inline float UnitFloatFromSobolBits(std::uint32_t bits) noexcept
        {
            constexpr double InverseTwoTo32 = 1.0 / 4294967296.0;
            const float sample = static_cast<float>(static_cast<double>(bits) * InverseTwoTo32);
            return sample < 1.0f ? sample : 0.9999999403953552f;
        }

        inline std::uint32_t SobolFirstDimensionBits(std::uint32_t index) noexcept
        {
            std::uint32_t gray = index ^ (index >> 1u);
            std::uint32_t bits = 0u;
            std::uint32_t direction = 0x80000000u;

            while (gray != 0u)
            {
                if ((gray & 1u) != 0u)
                {
                    bits ^= direction;
                }

                gray >>= 1u;
                direction >>= 1u;
            }

            return bits;
        }

        inline std::uint32_t SobolSecondDimensionBits(std::uint32_t index) noexcept
        {
            std::uint32_t gray = index ^ (index >> 1u);
            std::uint32_t bits = 0u;
            std::uint32_t direction = 0x80000000u;

            while (gray != 0u)
            {
                if ((gray & 1u) != 0u)
                {
                    bits ^= direction;
                }

                gray >>= 1u;
                direction ^= direction >> 1u;
            }

            return bits;
        }
    }

    inline float VanDerCorput(std::uint32_t index, std::uint32_t base) noexcept
    {
        if (base < 2u)
        {
            return 0.0f;
        }

        const double inverseBase = 1.0 / static_cast<double>(base);
        double denominator = inverseBase;
        double result = 0.0;

        while (index > 0u)
        {
            const std::uint32_t digit = index % base;
            result += static_cast<double>(digit) * denominator;
            index /= base;
            denominator *= inverseBase;
        }

        return static_cast<float>(result);
    }

    inline float Halton(std::uint32_t index, std::uint32_t base) noexcept
    {
        return VanDerCorput(index, base);
    }

    inline Vector2 Halton2D(std::uint32_t index) noexcept
    {
        return Vector2(Halton(index, 2u), Halton(index, 3u));
    }

    inline float Sobol1D(std::uint32_t index) noexcept
    {
        return Detail::UnitFloatFromSobolBits(Detail::SobolFirstDimensionBits(index));
    }

    inline Vector2 Sobol2D(std::uint32_t index) noexcept
    {
        return Vector2(
            Detail::UnitFloatFromSobolBits(Detail::SobolFirstDimensionBits(index)),
            Detail::UnitFloatFromSobolBits(Detail::SobolSecondDimensionBits(index)));
    }
}
