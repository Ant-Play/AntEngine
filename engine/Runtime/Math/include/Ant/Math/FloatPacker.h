#pragma once

#include <Ant/Math/MathCommon.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace Ant::Math
{
    struct FloatInfoIEEE32
    {
        static constexpr int ExponentBits = 8;
        static constexpr int MantissaBits = 23;
        static constexpr int ExponentBias = 127;
    };

    template <int ExponentBits, int MantissaBits, bool Round = true>
    class TFloatPacker
    {
    public:
        static_assert(ExponentBits > 0);
        static_assert(MantissaBits > 0);
        static_assert(ExponentBits + MantissaBits <= 31);

        static constexpr std::uint32_t MantissaMask = (std::uint32_t{ 1 } << MantissaBits) - 1u;
        static constexpr std::uint32_t ExponentMask = (std::uint32_t{ 1 } << ExponentBits) - 1u;
        static constexpr int ExponentBias = (1 << (ExponentBits - 1)) - 1;

        static constexpr std::uint32_t MaxBits() noexcept
        {
            return (ExponentMask << MantissaBits) | MantissaMask;
        }

        static float MaxValue() noexcept
        {
            return Decode(MaxBits());
        }

        static std::uint32_t Encode(float value) noexcept
        {
            if (!(value > 0.0f) || !std::isfinite(value))
            {
                return 0u;
            }

            if (value >= MaxValue())
            {
                return MaxBits();
            }

            const float minNormal = std::ldexp(1.0f, 1 - ExponentBias);
            if (value < minNormal)
            {
                const float scaled = value / std::ldexp(1.0f, 1 - ExponentBias - MantissaBits);
                const std::uint32_t mantissa = ClampMantissa(Round ? std::round(scaled) : std::floor(scaled));
                return mantissa;
            }

            int frexpExponent = 0;
            const float normalized = std::frexp(value, &frexpExponent) * 2.0f;
            std::uint32_t exponent = static_cast<std::uint32_t>((frexpExponent - 1) + ExponentBias);
            if (exponent >= ExponentMask)
            {
                return MaxBits();
            }

            const float scaledMantissa = (normalized - 1.0f) * static_cast<float>(std::uint32_t{ 1 } << MantissaBits);
            const float roundedMantissa = Round ? std::round(scaledMantissa) : std::floor(scaledMantissa);
            std::uint32_t mantissa = roundedMantissa > 0.0f ? static_cast<std::uint32_t>(roundedMantissa) : 0u;
            if (mantissa > MantissaMask)
            {
                mantissa = 0u;
                ++exponent;
                if (exponent >= ExponentMask)
                {
                    return MaxBits();
                }
            }

            return (exponent << MantissaBits) | mantissa;
        }

        static float Decode(std::uint32_t bits) noexcept
        {
            const std::uint32_t exponent = (bits >> MantissaBits) & ExponentMask;
            const std::uint32_t mantissa = bits & MantissaMask;
            if (exponent == 0u)
            {
                return std::ldexp(static_cast<float>(mantissa), 1 - ExponentBias - MantissaBits);
            }

            const float normalized = 1.0f + (static_cast<float>(mantissa) / static_cast<float>(std::uint32_t{ 1 } << MantissaBits));
            return std::ldexp(normalized, static_cast<int>(exponent) - ExponentBias);
        }

    private:
        static std::uint32_t ClampMantissa(float value) noexcept
        {
            if (!(value > 0.0f))
            {
                return 0u;
            }

            if (value >= static_cast<float>(MantissaMask))
            {
                return MantissaMask;
            }

            return static_cast<std::uint32_t>(value);
        }
    };
}
