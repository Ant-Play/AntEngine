#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/SimdDetection.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace Ant::Math
{
    struct PlatformMathCapabilities
    {
        bool HasSse2;
        bool HasNeon;
        bool HasVectorRegister4f;
        bool HasVectorRegister4d;
    };

    class PlatformMath
    {
    public:
        static constexpr PlatformMathCapabilities GetCapabilities() noexcept
        {
            return PlatformMathCapabilities{
                SimdDetection::HasSse2,
                SimdDetection::HasNeon,
                true,
                true
            };
        }

        static float Sin(float value) noexcept { return std::sin(value); }
        static float Cos(float value) noexcept { return std::cos(value); }
        static float Tan(float value) noexcept { return std::tan(value); }
        static float Asin(float value) noexcept { return std::asin(Clamp(value, -1.0f, 1.0f)); }
        static float Acos(float value) noexcept { return std::acos(Clamp(value, -1.0f, 1.0f)); }
        static float Atan(float value) noexcept { return std::atan(value); }
        static float Atan2(float y, float x) noexcept { return std::atan2(y, x); }
        static float Pow(float base, float exponent) noexcept { return std::pow(base, exponent); }
        static float Exp(float value) noexcept { return std::exp(value); }
        static float Log(float value) noexcept { return std::log(value); }
        static float Sqrt(float value) noexcept { return std::sqrt(value); }

        static void SinCos(float value, float& outSin, float& outCos) noexcept
        {
            outSin = std::sin(value);
            outCos = std::cos(value);
        }

        static float InvSqrt(float value) noexcept
        {
            return 1.0f / std::sqrt(value);
        }

        static int FloorToInt(float value) noexcept { return static_cast<int>(std::floor(value)); }
        static int CeilToInt(float value) noexcept { return static_cast<int>(std::ceil(value)); }
        static int RoundToInt(float value) noexcept { return static_cast<int>(std::round(value)); }
        static int TruncToInt(float value) noexcept { return static_cast<int>(std::trunc(value)); }

        static float FloorToFloat(float value) noexcept { return std::floor(value); }
        static float CeilToFloat(float value) noexcept { return std::ceil(value); }
        static float RoundToFloat(float value) noexcept { return std::round(value); }
        static float TruncToFloat(float value) noexcept { return std::trunc(value); }

        static float Fractional(float value) noexcept
        {
            return value - FloorToFloat(value);
        }

        static float Modulo(float value, float divisor) noexcept
        {
            return std::fmod(value, divisor);
        }

        static bool IsFinite(float value) noexcept
        {
            return std::isfinite(value);
        }

        static bool IsNaN(float value) noexcept
        {
            return std::isnan(value);
        }

        static bool IsNearlyZero(float value, float tolerance = KindaSmallNumber) noexcept
        {
            return Ant::Math::IsNearlyZero(value, tolerance);
        }

        static bool IsNearlyEqual(float a, float b, float tolerance = KindaSmallNumber) noexcept
        {
            return Ant::Math::IsNearlyEqual(a, b, tolerance);
        }

        static constexpr bool IsPowerOfTwo(std::uint32_t value) noexcept
        {
            return value != 0u && (value & (value - 1u)) == 0u;
        }

        static constexpr bool IsPowerOfTwo64(std::uint64_t value) noexcept
        {
            return value != 0u && (value & (value - 1u)) == 0u;
        }

        static constexpr std::uint32_t RoundUpToPowerOfTwo(std::uint32_t value) noexcept
        {
            if (value <= 1u)
            {
                return 1u;
            }

            --value;
            value |= value >> 1u;
            value |= value >> 2u;
            value |= value >> 4u;
            value |= value >> 8u;
            value |= value >> 16u;
            return value + 1u;
        }

        static constexpr std::uint64_t RoundUpToPowerOfTwo64(std::uint64_t value) noexcept
        {
            if (value <= 1ull)
            {
                return 1ull;
            }

            --value;
            value |= value >> 1ull;
            value |= value >> 2ull;
            value |= value >> 4ull;
            value |= value >> 8ull;
            value |= value >> 16ull;
            value |= value >> 32ull;
            return value + 1ull;
        }

        static constexpr int CountLeadingZeros32(std::uint32_t value) noexcept
        {
            if (value == 0u)
            {
                return 32;
            }

            int count = 0;
            for (std::uint32_t bit = 0x80000000u; (value & bit) == 0u; bit >>= 1u)
            {
                ++count;
            }
            return count;
        }

        static constexpr int CountLeadingZeros64(std::uint64_t value) noexcept
        {
            if (value == 0ull)
            {
                return 64;
            }

            int count = 0;
            for (std::uint64_t bit = 0x8000000000000000ull; (value & bit) == 0ull; bit >>= 1ull)
            {
                ++count;
            }
            return count;
        }

        static constexpr int CountTrailingZeros32(std::uint32_t value) noexcept
        {
            if (value == 0u)
            {
                return 32;
            }

            int count = 0;
            for (std::uint32_t bit = 1u; (value & bit) == 0u; bit <<= 1u)
            {
                ++count;
            }
            return count;
        }

        static constexpr int CountTrailingZeros64(std::uint64_t value) noexcept
        {
            if (value == 0ull)
            {
                return 64;
            }

            int count = 0;
            for (std::uint64_t bit = 1ull; (value & bit) == 0ull; bit <<= 1ull)
            {
                ++count;
            }
            return count;
        }

        static constexpr int FloorLog2(std::uint32_t value) noexcept
        {
            return value == 0u ? -1 : 31 - CountLeadingZeros32(value);
        }

        static constexpr int FloorLog2(std::uint64_t value) noexcept
        {
            return value == 0ull ? -1 : 63 - CountLeadingZeros64(value);
        }

        static constexpr int CeilLogTwo(std::uint32_t value) noexcept
        {
            return value <= 1u ? 0 : FloorLog2(value - 1u) + 1;
        }

        static constexpr int CeilLogTwo(std::uint64_t value) noexcept
        {
            return value <= 1ull ? 0 : FloorLog2(value - 1ull) + 1;
        }

        static constexpr std::uint32_t RotateLeft32(std::uint32_t value, unsigned int shift) noexcept
        {
            const unsigned int maskedShift = shift & 31u;
            return maskedShift == 0u ? value : ((value << maskedShift) | (value >> (32u - maskedShift)));
        }

        static constexpr std::uint32_t RotateRight32(std::uint32_t value, unsigned int shift) noexcept
        {
            const unsigned int maskedShift = shift & 31u;
            return maskedShift == 0u ? value : ((value >> maskedShift) | (value << (32u - maskedShift)));
        }
    };
}
