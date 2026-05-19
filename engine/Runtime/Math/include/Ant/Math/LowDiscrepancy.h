#pragma once

#include <Ant/Math/Vector.h>

#include <cstdint>

namespace Ant::Math
{
    inline constexpr std::uint32_t MaxSobolDimension = 15u;

    namespace Detail
    {
        inline float UnitFloatFromSobolBits(std::uint32_t bits) noexcept
        {
            constexpr float InverseTwoTo24 = 1.0f / 16777216.0f;
            return static_cast<float>(bits >> 8u) * InverseTwoTo24;
        }

        inline std::uint32_t SobolBitsFromUnitFloat(float value) noexcept
        {
            if (value <= 0.0f)
            {
                return 0u;
            }

            if (value >= 1.0f)
            {
                return 0x00ffffffu;
            }

            return static_cast<std::uint32_t>(value * 16777216.0f) & 0x00ffffffu;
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

        constexpr std::uint32_t SobolHash(std::uint32_t value) noexcept
        {
            value ^= value >> 16u;
            value *= 2246822519u;
            value ^= value >> 13u;
            value *= 3266489917u;
            value ^= value >> 16u;
            return value;
        }

        inline std::uint32_t SobolDirectionBits(std::uint32_t dimension, std::uint32_t bitIndex) noexcept
        {
            if (bitIndex >= 32u)
            {
                return 0u;
            }

            if (dimension == 0u)
            {
                return 0x80000000u >> bitIndex;
            }

            if (dimension == 1u)
            {
                std::uint32_t direction = 0x80000000u;
                for (std::uint32_t bit = 0u; bit < bitIndex; ++bit)
                {
                    direction ^= direction >> 1u;
                }

                return direction;
            }

            const std::uint32_t leadingBit = 0x80000000u >> bitIndex;
            const std::uint32_t lowerMask = leadingBit - 1u;
            const std::uint32_t scramble = SobolHash((dimension * 0x9e3779b9u) ^ ((bitIndex + 1u) * 0x85ebca6bu));
            return leadingBit | (scramble & lowerMask);
        }

        inline std::uint32_t SobolBits(std::uint32_t index, std::uint32_t dimension, std::uint32_t seed = 0u) noexcept
        {
            dimension = dimension <= MaxSobolDimension ? dimension : MaxSobolDimension;
            std::uint32_t gray = index ^ (index >> 1u);
            std::uint32_t bits = seed;

            for (std::uint32_t bitIndex = 0u; gray != 0u && bitIndex < 32u; ++bitIndex)
            {
                if ((gray & 1u) != 0u)
                {
                    bits ^= SobolDirectionBits(dimension, bitIndex);
                }

                gray >>= 1u;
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
        return Detail::UnitFloatFromSobolBits(Detail::SobolBits(index, 0u));
    }

    inline float Sobol(std::uint32_t index, std::uint32_t dimension, std::uint32_t seed = 0u) noexcept
    {
        return Detail::UnitFloatFromSobolBits(Detail::SobolBits(index, dimension, seed));
    }

    inline float NextSobol(std::uint32_t index, std::uint32_t dimension, float previousValue) noexcept
    {
        if (index == 0u)
        {
            return previousValue;
        }

        dimension = dimension <= MaxSobolDimension ? dimension : MaxSobolDimension;
        std::uint32_t changedBit = 0u;
        for (std::uint32_t value = index; (value & 1u) == 0u && changedBit < 31u; value >>= 1u)
        {
            ++changedBit;
        }

        const std::uint32_t bits = Detail::SobolBitsFromUnitFloat(previousValue)
            ^ (Detail::SobolDirectionBits(dimension, changedBit) >> 8u);
        return static_cast<float>(bits & 0x00ffffffu) * (1.0f / 16777216.0f);
    }

    inline Vector2 Sobol2D(std::uint32_t index, std::uint32_t seedX = 0u, std::uint32_t seedY = 0u) noexcept
    {
        return Vector2(
            Sobol(index, 0u, seedX),
            Sobol(index, 1u, seedY));
    }

    inline Vector3 Sobol3D(std::uint32_t index, std::uint32_t seedX = 0u, std::uint32_t seedY = 0u, std::uint32_t seedZ = 0u) noexcept
    {
        return Vector3(
            Sobol(index, 0u, seedX),
            Sobol(index, 1u, seedY),
            Sobol(index, 2u, seedZ));
    }
}
