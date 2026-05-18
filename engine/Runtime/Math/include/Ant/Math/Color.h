#pragma once

#include <Ant/Math/MathCommon.h>

#include <cmath>
#include <cstdint>

namespace Ant::Math
{
    class Color;

    class LinearColor
    {
    public:
        constexpr LinearColor() noexcept = default;
        constexpr LinearColor(float r, float g, float b, float a = 1.0f) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        constexpr float R() const noexcept { return m_R; }
        constexpr float G() const noexcept { return m_G; }
        constexpr float B() const noexcept { return m_B; }
        constexpr float A() const noexcept { return m_A; }

        constexpr LinearColor Clamp01() const noexcept
        {
            return LinearColor(
                Clamp(m_R, 0.0f, 1.0f),
                Clamp(m_G, 0.0f, 1.0f),
                Clamp(m_B, 0.0f, 1.0f),
                Clamp(m_A, 0.0f, 1.0f));
        }

        constexpr bool IsNearlyEqual(const LinearColor& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_R, other.m_R, tolerance)
                && Ant::Math::IsNearlyEqual(m_G, other.m_G, tolerance)
                && Ant::Math::IsNearlyEqual(m_B, other.m_B, tolerance)
                && Ant::Math::IsNearlyEqual(m_A, other.m_A, tolerance);
        }

        Color QuantizeRound() const noexcept;
        Color QuantizeFloor() const noexcept;
        Color ToColor(bool bSRGB) const noexcept;
        Color ToColorSRGB() const noexcept;

        static constexpr LinearColor Black() noexcept
        {
            return LinearColor(0.0f, 0.0f, 0.0f, 1.0f);
        }

        static constexpr LinearColor White() noexcept
        {
            return LinearColor(1.0f, 1.0f, 1.0f, 1.0f);
        }

        static constexpr LinearColor Transparent() noexcept
        {
            return LinearColor(0.0f, 0.0f, 0.0f, 0.0f);
        }

        static constexpr LinearColor Lerp(const LinearColor& a, const LinearColor& b, float alpha) noexcept
        {
            return LinearColor(
                Ant::Math::Lerp(a.m_R, b.m_R, alpha),
                Ant::Math::Lerp(a.m_G, b.m_G, alpha),
                Ant::Math::Lerp(a.m_B, b.m_B, alpha),
                Ant::Math::Lerp(a.m_A, b.m_A, alpha));
        }

        static LinearColor FromColorSRGB(const Color& color) noexcept;

    private:
        float m_R = 0.0f;
        float m_G = 0.0f;
        float m_B = 0.0f;
        float m_A = 0.0f;
    };

    class Color
    {
    public:
        constexpr Color() noexcept = default;
        constexpr Color(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        constexpr std::uint8_t R() const noexcept { return m_R; }
        constexpr std::uint8_t G() const noexcept { return m_G; }
        constexpr std::uint8_t B() const noexcept { return m_B; }
        constexpr std::uint8_t A() const noexcept { return m_A; }

        LinearColor ReinterpretAsLinear() const noexcept;
        LinearColor ToLinearSRGB() const noexcept;

        static constexpr Color Black() noexcept
        {
            return Color(0, 0, 0, 255);
        }

        static constexpr Color White() noexcept
        {
            return Color(255, 255, 255, 255);
        }

        static constexpr Color Transparent() noexcept
        {
            return Color(0, 0, 0, 0);
        }

        static Color FromLinearSRGB(const LinearColor& color) noexcept
        {
            return color.ToColorSRGB();
        }

    private:
        std::uint8_t m_R = 0;
        std::uint8_t m_G = 0;
        std::uint8_t m_B = 0;
        std::uint8_t m_A = 0;
    };

    inline float ClampUnitChannel(float channel) noexcept
    {
        if (!(channel > 0.0f))
        {
            return 0.0f;
        }

        if (!(channel < 1.0f))
        {
            return 1.0f;
        }

        return channel;
    }

    inline float SRGBToLinear(float channel) noexcept
    {
        const float clamped = ClampUnitChannel(channel);
        if (clamped <= 0.04045f)
        {
            return clamped / 12.92f;
        }

        return std::pow((clamped + 0.055f) / 1.055f, 2.4f);
    }

    inline float LinearToSRGB(float channel) noexcept
    {
        const float clamped = ClampUnitChannel(channel);
        if (clamped <= 0.0031308f)
        {
            return clamped * 12.92f;
        }

        return (1.055f * std::pow(clamped, 1.0f / 2.4f)) - 0.055f;
    }

    inline std::uint8_t PackUnitChannel(float channel) noexcept
    {
        return static_cast<std::uint8_t>(std::round(ClampUnitChannel(channel) * 255.0f));
    }

    inline std::uint8_t QuantizeUNormFloatTo8(float channel) noexcept
    {
        return static_cast<std::uint8_t>(std::round(ClampUnitChannel(channel) * 255.0f));
    }

    inline std::uint8_t QuantizeUNormFloatTo8Floor(float channel) noexcept
    {
        return static_cast<std::uint8_t>(std::floor(ClampUnitChannel(channel) * 255.0f));
    }

    inline std::uint16_t QuantizeUNormFloatTo16(float channel) noexcept
    {
        return static_cast<std::uint16_t>(std::round(ClampUnitChannel(channel) * 65535.0f));
    }

    constexpr float DequantizeUNorm8(std::uint8_t bits) noexcept
    {
        return static_cast<float>(bits) / 255.0f;
    }

    constexpr float DequantizeUNorm16(std::uint16_t bits) noexcept
    {
        return static_cast<float>(bits) / 65535.0f;
    }

    inline Color LinearColor::QuantizeRound() const noexcept
    {
        return Color(
            QuantizeUNormFloatTo8(m_R),
            QuantizeUNormFloatTo8(m_G),
            QuantizeUNormFloatTo8(m_B),
            QuantizeUNormFloatTo8(m_A));
    }

    inline Color LinearColor::QuantizeFloor() const noexcept
    {
        return Color(
            QuantizeUNormFloatTo8Floor(m_R),
            QuantizeUNormFloatTo8Floor(m_G),
            QuantizeUNormFloatTo8Floor(m_B),
            QuantizeUNormFloatTo8Floor(m_A));
    }

    inline Color LinearColor::ToColor(bool bSRGB) const noexcept
    {
        return bSRGB ? ToColorSRGB() : QuantizeRound();
    }

    inline Color LinearColor::ToColorSRGB() const noexcept
    {
        const LinearColor clamped = Clamp01();
        return Color(
            PackUnitChannel(LinearToSRGB(clamped.m_R)),
            PackUnitChannel(LinearToSRGB(clamped.m_G)),
            PackUnitChannel(LinearToSRGB(clamped.m_B)),
            PackUnitChannel(clamped.m_A));
    }

    inline LinearColor Color::ReinterpretAsLinear() const noexcept
    {
        return LinearColor(
            DequantizeUNorm8(m_R),
            DequantizeUNorm8(m_G),
            DequantizeUNorm8(m_B),
            DequantizeUNorm8(m_A));
    }

    inline LinearColor Color::ToLinearSRGB() const noexcept
    {
        return LinearColor(
            SRGBToLinear(static_cast<float>(m_R) / 255.0f),
            SRGBToLinear(static_cast<float>(m_G) / 255.0f),
            SRGBToLinear(static_cast<float>(m_B) / 255.0f),
            static_cast<float>(m_A) / 255.0f);
    }

    inline LinearColor LinearColor::FromColorSRGB(const Color& color) noexcept
    {
        return color.ToLinearSRGB();
    }
}
