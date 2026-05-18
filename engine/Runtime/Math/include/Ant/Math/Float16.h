#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace Ant::Math
{
    class Float16
    {
    public:
        constexpr Float16() noexcept = default;

        explicit Float16(float value) noexcept
            : m_Bits(FloatToHalfBits(value))
        {
        }

        constexpr std::uint16_t Bits() const noexcept
        {
            return m_Bits;
        }

        float ToFloat() const noexcept
        {
            return HalfBitsToFloat(m_Bits);
        }

        static constexpr Float16 FromBits(std::uint16_t bits) noexcept
        {
            Float16 value;
            value.m_Bits = bits;
            return value;
        }

    private:
        static std::uint32_t FloatToBits(float value) noexcept
        {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        static float BitsToFloat(std::uint32_t bits) noexcept
        {
            float value = 0.0f;
            std::memcpy(&value, &bits, sizeof(value));
            return value;
        }

        static std::uint32_t RoundShiftRightToNearestEven(std::uint32_t value, int shift) noexcept
        {
            const std::uint32_t mask = (1u << shift) - 1u;
            const std::uint32_t halfway = 1u << (shift - 1);
            const std::uint32_t remainder = value & mask;
            std::uint32_t rounded = value >> shift;

            if ((remainder > halfway) || ((remainder == halfway) && ((rounded & 1u) != 0)))
            {
                ++rounded;
            }

            return rounded;
        }

        static std::uint16_t FloatToHalfBits(float value) noexcept
        {
            const std::uint32_t bits = FloatToBits(value);
            const std::uint32_t sign = (bits >> 16) & 0x8000u;
            const std::uint32_t exponent = (bits >> 23) & 0xffu;
            const std::uint32_t mantissa = bits & 0x007fffffu;

            if (exponent == 0xffu)
            {
                if (mantissa == 0)
                {
                    return static_cast<std::uint16_t>(sign | 0x7c00u);
                }

                std::uint32_t nanMantissa = mantissa >> 13;
                if (nanMantissa == 0)
                {
                    nanMantissa = 1;
                }

                return static_cast<std::uint16_t>(sign | 0x7c00u | nanMantissa);
            }

            const int halfExponent = static_cast<int>(exponent) - 127 + 15;
            if (halfExponent >= 31)
            {
                return static_cast<std::uint16_t>(sign | 0x7c00u);
            }

            if (halfExponent <= 0)
            {
                if (halfExponent < -10)
                {
                    return static_cast<std::uint16_t>(sign);
                }

                const std::uint32_t mantissaWithHiddenBit = mantissa | 0x00800000u;
                const int shift = 14 - halfExponent;
                const std::uint32_t rounded = RoundShiftRightToNearestEven(mantissaWithHiddenBit, shift);
                return static_cast<std::uint16_t>(sign | rounded);
            }

            std::uint32_t roundedMantissa = RoundShiftRightToNearestEven(mantissa, 13);
            int roundedExponent = halfExponent;
            if (roundedMantissa == 0x0400u)
            {
                roundedMantissa = 0;
                ++roundedExponent;
            }

            if (roundedExponent >= 31)
            {
                return static_cast<std::uint16_t>(sign | 0x7c00u);
            }

            return static_cast<std::uint16_t>(sign | (static_cast<std::uint32_t>(roundedExponent) << 10) | roundedMantissa);
        }

        static float HalfBitsToFloat(std::uint16_t bits) noexcept
        {
            const std::uint32_t sign = (static_cast<std::uint32_t>(bits & 0x8000u)) << 16;
            const std::uint32_t exponent = (bits >> 10) & 0x1fu;
            const std::uint32_t mantissa = bits & 0x03ffu;

            if (exponent == 0)
            {
                if (mantissa == 0)
                {
                    return BitsToFloat(sign);
                }

                float value = static_cast<float>(mantissa) / 1024.0f;
                value = std::ldexp(value, -14);
                return (sign != 0) ? -value : value;
            }

            if (exponent == 0x1fu)
            {
                if (mantissa == 0)
                {
                    return BitsToFloat(sign | 0x7f800000u);
                }

                return BitsToFloat(sign | 0x7f800000u | (mantissa << 13));
            }

            const std::uint32_t floatExponent = exponent + (127 - 15);
            return BitsToFloat(sign | (floatExponent << 23) | (mantissa << 13));
        }

        std::uint16_t m_Bits = 0;
    };
}
