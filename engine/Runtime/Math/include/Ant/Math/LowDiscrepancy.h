#pragma once

#include <Ant/Math/IntVector.h>
#include <Ant/Math/Vector.h>

#include <cstdint>

namespace Ant::Math
{
    inline constexpr std::uint32_t MaxSobolDimension = 15u;
    inline constexpr std::uint32_t MaxSobolCell2DBits = 15u;
    inline constexpr std::uint32_t MaxSobolCell3DBits = 10u;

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

        constexpr std::uint32_t ClampSobolCellBits(std::uint32_t cellBits, std::uint32_t maxCellBits) noexcept
        {
            return cellBits <= maxCellBits ? cellBits : maxCellBits;
        }

        constexpr std::uint32_t SobolCellCoordinateMask(std::uint32_t cellBits) noexcept
        {
            return cellBits == 0u ? 0u : ((1u << cellBits) - 1u);
        }

        constexpr std::uint32_t SobolCellValueMask(std::uint32_t cellBits) noexcept
        {
            const std::uint32_t valueBits = 24u - cellBits;
            return (1u << valueBits) - 1u;
        }

        constexpr std::uint32_t SobolCellScale(std::uint32_t cellBits) noexcept
        {
            return 1u << (24u - cellBits);
        }

        constexpr std::uint32_t CountTrailingZeros32(std::uint32_t value) noexcept
        {
            if (value == 0u)
            {
                return 32u;
            }

            std::uint32_t count = 0u;
            while ((value & 1u) == 0u)
            {
                value >>= 1u;
                ++count;
            }

            return count;
        }

        inline std::uint32_t SobolSpatialDirection(std::uint32_t dimension, std::uint32_t bitIndex, std::uint32_t cellBits) noexcept
        {
            return (SobolDirectionBits(dimension, bitIndex) >> 8u) & SobolCellValueMask(cellBits);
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

    inline Vector2 SobolCell2D(std::uint32_t index, std::uint32_t cellBits, IntPoint cell, IntPoint seed) noexcept
    {
        cellBits = Detail::ClampSobolCellBits(cellBits, MaxSobolCell2DBits);
        const std::uint32_t cellMask = Detail::SobolCellCoordinateMask(cellBits);
        const std::uint32_t valueMask = Detail::SobolCellValueMask(cellBits);

        std::uint32_t cellX = static_cast<std::uint32_t>(cell.X()) & cellMask;
        std::uint32_t cellY = static_cast<std::uint32_t>(cell.Y()) & cellMask;
        std::uint32_t resultX = ((static_cast<std::uint32_t>(seed.X()) & 0x00ffffffu) >> cellBits) & valueMask;
        std::uint32_t resultY = ((static_cast<std::uint32_t>(seed.Y()) & 0x00ffffffu) >> cellBits) & valueMask;

        for (std::uint32_t bit = 0u; bit < cellBits && cellX != 0u; ++bit, cellX >>= 1u)
        {
            if ((cellX & 1u) != 0u)
            {
                resultX ^= Detail::SobolSpatialDirection(0u, bit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, bit, cellBits);
            }
        }

        for (std::uint32_t bit = 0u; bit < cellBits && cellY != 0u; ++bit, cellY >>= 1u)
        {
            if ((cellY & 1u) != 0u)
            {
                const std::uint32_t directionBit = cellBits + bit;
                resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
            }
        }

        std::uint32_t grayIndex = index ^ (index >> 1u);
        for (std::uint32_t bit = 0u; bit + (2u * cellBits) < 32u && grayIndex != 0u; ++bit, grayIndex >>= 1u)
        {
            if ((grayIndex & 1u) != 0u)
            {
                const std::uint32_t directionBit = (2u * cellBits) + bit;
                resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
            }
        }

        const double scale = static_cast<double>(Detail::SobolCellScale(cellBits));
        return Vector2(static_cast<double>(resultX & valueMask) / scale, static_cast<double>(resultY & valueMask) / scale);
    }

    inline Vector2 NextSobolCell2D(std::uint32_t index, std::uint32_t cellBits, Vector2 previousValue) noexcept
    {
        if (index == 0u)
        {
            return previousValue;
        }

        cellBits = Detail::ClampSobolCellBits(cellBits, MaxSobolCell2DBits);
        const std::uint32_t changedBit = Detail::CountTrailingZeros32(index) & 31u;
        const std::uint32_t directionBit = (2u * cellBits) + changedBit;
        const std::uint32_t scale = Detail::SobolCellScale(cellBits);
        const std::uint32_t valueMask = Detail::SobolCellValueMask(cellBits);

        std::uint32_t resultX = static_cast<std::uint32_t>(previousValue.X() * static_cast<double>(scale)) & valueMask;
        std::uint32_t resultY = static_cast<std::uint32_t>(previousValue.Y() * static_cast<double>(scale)) & valueMask;
        resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
        resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);

        const double inverseScale = 1.0 / static_cast<double>(scale);
        return Vector2(static_cast<double>(resultX & valueMask) * inverseScale, static_cast<double>(resultY & valueMask) * inverseScale);
    }

    inline Vector3 SobolCell3D(std::uint32_t index, std::uint32_t cellBits, IntVector3 cell, IntVector3 seed) noexcept
    {
        cellBits = Detail::ClampSobolCellBits(cellBits, MaxSobolCell3DBits);
        const std::uint32_t cellMask = Detail::SobolCellCoordinateMask(cellBits);
        const std::uint32_t valueMask = Detail::SobolCellValueMask(cellBits);

        std::uint32_t cellX = static_cast<std::uint32_t>(cell.X()) & cellMask;
        std::uint32_t cellY = static_cast<std::uint32_t>(cell.Y()) & cellMask;
        std::uint32_t cellZ = static_cast<std::uint32_t>(cell.Z()) & cellMask;
        std::uint32_t resultX = ((static_cast<std::uint32_t>(seed.X()) & 0x00ffffffu) >> cellBits) & valueMask;
        std::uint32_t resultY = ((static_cast<std::uint32_t>(seed.Y()) & 0x00ffffffu) >> cellBits) & valueMask;
        std::uint32_t resultZ = ((static_cast<std::uint32_t>(seed.Z()) & 0x00ffffffu) >> cellBits) & valueMask;

        for (std::uint32_t bit = 0u; bit < cellBits && cellX != 0u; ++bit, cellX >>= 1u)
        {
            if ((cellX & 1u) != 0u)
            {
                resultX ^= Detail::SobolSpatialDirection(0u, bit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, bit, cellBits);
                resultZ ^= Detail::SobolSpatialDirection(2u, bit, cellBits);
            }
        }

        for (std::uint32_t bit = 0u; bit < cellBits && cellY != 0u; ++bit, cellY >>= 1u)
        {
            if ((cellY & 1u) != 0u)
            {
                const std::uint32_t directionBit = cellBits + bit;
                resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
                resultZ ^= Detail::SobolSpatialDirection(2u, directionBit, cellBits);
            }
        }

        for (std::uint32_t bit = 0u; bit < cellBits && cellZ != 0u; ++bit, cellZ >>= 1u)
        {
            if ((cellZ & 1u) != 0u)
            {
                const std::uint32_t directionBit = (2u * cellBits) + bit;
                resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
                resultZ ^= Detail::SobolSpatialDirection(2u, directionBit, cellBits);
            }
        }

        std::uint32_t grayIndex = index ^ (index >> 1u);
        for (std::uint32_t bit = 0u; bit + (3u * cellBits) < 32u && grayIndex != 0u; ++bit, grayIndex >>= 1u)
        {
            if ((grayIndex & 1u) != 0u)
            {
                const std::uint32_t directionBit = (3u * cellBits) + bit;
                resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
                resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
                resultZ ^= Detail::SobolSpatialDirection(2u, directionBit, cellBits);
            }
        }

        const double scale = static_cast<double>(Detail::SobolCellScale(cellBits));
        return Vector3(
            static_cast<double>(resultX & valueMask) / scale,
            static_cast<double>(resultY & valueMask) / scale,
            static_cast<double>(resultZ & valueMask) / scale);
    }

    inline Vector3 NextSobolCell3D(std::uint32_t index, std::uint32_t cellBits, Vector3 previousValue) noexcept
    {
        if (index == 0u)
        {
            return previousValue;
        }

        cellBits = Detail::ClampSobolCellBits(cellBits, MaxSobolCell3DBits);
        const std::uint32_t changedBit = Detail::CountTrailingZeros32(index) & 31u;
        const std::uint32_t directionBit = (3u * cellBits) + changedBit;
        const std::uint32_t scale = Detail::SobolCellScale(cellBits);
        const std::uint32_t valueMask = Detail::SobolCellValueMask(cellBits);

        std::uint32_t resultX = static_cast<std::uint32_t>(previousValue.X() * static_cast<double>(scale)) & valueMask;
        std::uint32_t resultY = static_cast<std::uint32_t>(previousValue.Y() * static_cast<double>(scale)) & valueMask;
        std::uint32_t resultZ = static_cast<std::uint32_t>(previousValue.Z() * static_cast<double>(scale)) & valueMask;
        resultX ^= Detail::SobolSpatialDirection(0u, directionBit, cellBits);
        resultY ^= Detail::SobolSpatialDirection(1u, directionBit, cellBits);
        resultZ ^= Detail::SobolSpatialDirection(2u, directionBit, cellBits);

        const double inverseScale = 1.0 / static_cast<double>(scale);
        return Vector3(
            static_cast<double>(resultX & valueMask) * inverseScale,
            static_cast<double>(resultY & valueMask) * inverseScale,
            static_cast<double>(resultZ & valueMask) * inverseScale);
    }

    constexpr std::uint16_t ComputeSobolGPUSpatialSeed(int x, int y, std::uint32_t index) noexcept
    {
        const std::uint32_t ux = static_cast<std::uint32_t>(x) & 0x0fu;
        const std::uint32_t uy = static_cast<std::uint32_t>(y) & 0x0fu;
        std::uint16_t result = 0u;

        if (index == 0u)
        {
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x001u) != 0u ? 0xf68eu : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x002u) != 0u ? 0x8e56u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x004u) != 0u ? 0x1135u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x008u) != 0u ? 0x220au : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x001u) != 0u ? 0x94c4u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x002u) != 0u ? 0x4ac2u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x004u) != 0u ? 0xfb57u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x008u) != 0u ? 0x0454u : 0u));
            return result;
        }

        if (index == 1u)
        {
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x001u) != 0u ? 0x4414u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x002u) != 0u ? 0x8828u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x004u) != 0u ? 0xe69eu : 0u));
            result = static_cast<std::uint16_t>(result ^ ((ux & 0x008u) != 0u ? 0xae76u : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x001u) != 0u ? 0xa28au : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x002u) != 0u ? 0x265eu : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x004u) != 0u ? 0xe69eu : 0u));
            result = static_cast<std::uint16_t>(result ^ ((uy & 0x008u) != 0u ? 0xae76u : 0u));
        }

        return result;
    }
}
