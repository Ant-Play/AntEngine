#pragma once

#include <Ant/Math/MathCommon.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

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
        Color ToRGBE() const noexcept;

        LinearColor LinearRGBToHSV() const noexcept;
        LinearColor HSVToLinearRGB() const noexcept;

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
        static LinearColor MakeFromHSV8(std::uint8_t h, std::uint8_t s, std::uint8_t v) noexcept;
        static LinearColor LerpUsingHSV(const LinearColor& from, const LinearColor& to, float alpha) noexcept;
        static LinearColor MakeFromColorTemperature(float temperatureKelvin) noexcept;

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

        static LinearColor FromRGBE(const Color& color) noexcept;
        static Color FromHex(std::string_view hex) noexcept;
        static Color MakeRandomColor(std::uint32_t seed) noexcept;
        static Color MakeRedToGreenColorFromScalar(float scalar) noexcept;
        static Color MakeRequantizeFrom1010102(std::uint32_t bits) noexcept;

        std::string ToHex(bool includeAlpha = false) const;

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

    inline LinearColor LinearColor::MakeFromHSV8(std::uint8_t h, std::uint8_t s, std::uint8_t v) noexcept
    {
        const float hue = (static_cast<float>(h) / 255.0f) * 360.0f;
        const float saturation = static_cast<float>(s) / 255.0f;
        const float value = static_cast<float>(v) / 255.0f;
        return LinearColor(hue, saturation, value).HSVToLinearRGB();
    }

    inline LinearColor LinearColor::LinearRGBToHSV() const noexcept
    {
        const float rgbMin = Ant::Math::Min(Ant::Math::Min(m_R, m_G), m_B);
        const float rgbMax = Ant::Math::Max(Ant::Math::Max(m_R, m_G), m_B);
        const float chroma = rgbMax - rgbMin;

        float hue = 0.0f;
        if (std::abs(chroma) > KindaSmallNumber)
        {
            if (rgbMax == m_R)
            {
                hue = 60.0f * std::fmod(((m_G - m_B) / chroma), 6.0f);
            }
            else if (rgbMax == m_G)
            {
                hue = 60.0f * (((m_B - m_R) / chroma) + 2.0f);
            }
            else
            {
                hue = 60.0f * (((m_R - m_G) / chroma) + 4.0f);
            }

            if (hue < 0.0f)
            {
                hue += 360.0f;
            }
        }

        const float saturation = std::abs(rgbMax) <= KindaSmallNumber ? 0.0f : chroma / rgbMax;
        return LinearColor(hue, saturation, rgbMax, m_A);
    }

    inline LinearColor LinearColor::HSVToLinearRGB() const noexcept
    {
        const float hue = std::fmod(std::fmod(m_R, 360.0f) + 360.0f, 360.0f);
        const float saturation = ClampUnitChannel(m_G);
        const float value = ClampUnitChannel(m_B);

        if (std::abs(saturation) <= KindaSmallNumber)
        {
            return LinearColor(value, value, value, m_A);
        }

        const float hueSection = hue / 60.0f;
        const int sectionIndex = static_cast<int>(std::floor(hueSection));
        const float fraction = hueSection - static_cast<float>(sectionIndex);
        const float p = value * (1.0f - saturation);
        const float q = value * (1.0f - (saturation * fraction));
        const float t = value * (1.0f - (saturation * (1.0f - fraction)));

        switch (sectionIndex)
        {
        case 0:
            return LinearColor(value, t, p, m_A);
        case 1:
            return LinearColor(q, value, p, m_A);
        case 2:
            return LinearColor(p, value, t, m_A);
        case 3:
            return LinearColor(p, q, value, m_A);
        case 4:
            return LinearColor(t, p, value, m_A);
        default:
            return LinearColor(value, p, q, m_A);
        }
    }

    inline LinearColor LinearColor::LerpUsingHSV(const LinearColor& from, const LinearColor& to, float alpha) noexcept
    {
        LinearColor fromHSV = from.LinearRGBToHSV();
        LinearColor toHSV = to.LinearRGBToHSV();
        float fromHue = fromHSV.R();
        float toHue = toHSV.R();

        if (std::abs(toHue - fromHue) > 180.0f)
        {
            if (toHue > fromHue)
            {
                fromHue += 360.0f;
            }
            else
            {
                toHue += 360.0f;
            }
        }

        const LinearColor hsv(
            std::fmod(Ant::Math::Lerp(fromHue, toHue, alpha) + 360.0f, 360.0f),
            Ant::Math::Lerp(fromHSV.G(), toHSV.G(), alpha),
            Ant::Math::Lerp(fromHSV.B(), toHSV.B(), alpha),
            Ant::Math::Lerp(from.A(), to.A(), alpha));
        return hsv.HSVToLinearRGB();
    }

    inline LinearColor LinearColor::MakeFromColorTemperature(float temperatureKelvin) noexcept
    {
        const float temperature = Clamp(temperatureKelvin, 1000.0f, 40000.0f) / 100.0f;
        float red = 0.0f;
        float green = 0.0f;
        float blue = 0.0f;

        if (temperature <= 66.0f)
        {
            red = 255.0f;
            green = 99.4708025861f * std::log(temperature) - 161.1195681661f;
            blue = temperature <= 19.0f ? 0.0f : 138.5177312231f * std::log(temperature - 10.0f) - 305.0447927307f;
        }
        else
        {
            red = 329.698727446f * std::pow(temperature - 60.0f, -0.1332047592f);
            green = 288.1221695283f * std::pow(temperature - 60.0f, -0.0755148492f);
            blue = 255.0f;
        }

        return LinearColor(
            Clamp(red / 255.0f, 0.0f, 1.0f),
            Clamp(green / 255.0f, 0.0f, 1.0f),
            Clamp(blue / 255.0f, 0.0f, 1.0f),
            1.0f);
    }

    inline Color LinearColor::ToRGBE() const noexcept
    {
        const float primary = Ant::Math::Max(Ant::Math::Max(m_R, m_G), m_B);
        if (!(primary > 1.0e-32f) || !std::isfinite(primary))
        {
            return Color::Transparent();
        }

        int exponent = 0;
        const float mantissa = std::frexp(primary, &exponent);
        const float scale = (mantissa * 256.0f) / primary;
        return Color(
            static_cast<std::uint8_t>(Clamp(std::round(m_R * scale), 0.0f, 255.0f)),
            static_cast<std::uint8_t>(Clamp(std::round(m_G * scale), 0.0f, 255.0f)),
            static_cast<std::uint8_t>(Clamp(std::round(m_B * scale), 0.0f, 255.0f)),
            static_cast<std::uint8_t>(Clamp(exponent + 128, 0, 255)));
    }

    inline LinearColor Color::FromRGBE(const Color& color) noexcept
    {
        if (color.A() == 0)
        {
            return LinearColor::Transparent();
        }

        const float scale = std::ldexp(1.0f, static_cast<int>(color.A()) - (128 + 8));
        return LinearColor(
            static_cast<float>(color.R()) * scale,
            static_cast<float>(color.G()) * scale,
            static_cast<float>(color.B()) * scale,
            1.0f);
    }

    namespace Detail
    {
        constexpr int HexValue(char value) noexcept
        {
            return (value >= '0' && value <= '9') ? value - '0'
                : (value >= 'a' && value <= 'f') ? value - 'a' + 10
                : (value >= 'A' && value <= 'F') ? value - 'A' + 10
                : -1;
        }

        inline std::uint8_t HexByte(std::string_view hex, std::size_t offset) noexcept
        {
            const int high = HexValue(hex[offset]);
            const int low = HexValue(hex[offset + 1]);
            return static_cast<std::uint8_t>((high << 4) | low);
        }
    }

    inline Color Color::FromHex(std::string_view hex) noexcept
    {
        if (!hex.empty() && hex.front() == '#')
        {
            hex.remove_prefix(1);
        }

        if (hex.size() != 6 && hex.size() != 8)
        {
            return Transparent();
        }

        for (const char value : hex)
        {
            if (Detail::HexValue(value) < 0)
            {
                return Transparent();
            }
        }

        return Color(
            Detail::HexByte(hex, 0),
            Detail::HexByte(hex, 2),
            Detail::HexByte(hex, 4),
            hex.size() == 8 ? Detail::HexByte(hex, 6) : 255);
    }

    inline std::string Color::ToHex(bool includeAlpha) const
    {
        constexpr std::array<char, 16> Digits = {
            '0', '1', '2', '3', '4', '5', '6', '7',
            '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
        };

        std::string result;
        result.resize(includeAlpha ? 8u : 6u);
        const std::array<std::uint8_t, 4> values = { m_R, m_G, m_B, m_A };
        for (std::size_t index = 0; index < values.size() && (index < 3u || includeAlpha); ++index)
        {
            result[index * 2u] = Digits[values[index] >> 4u];
            result[(index * 2u) + 1u] = Digits[values[index] & 0x0fu];
        }

        return result;
    }

    inline Color Color::MakeRandomColor(std::uint32_t seed) noexcept
    {
        std::uint32_t value = seed == 0u ? 0x9e3779b9u : seed;
        value ^= value << 13u;
        value ^= value >> 17u;
        value ^= value << 5u;
        const std::uint8_t hue = static_cast<std::uint8_t>((value >> 24u) & 0xffu);
        return LinearColor::MakeFromHSV8(hue, 255, 255).ToColor(false);
    }

    inline Color Color::MakeRedToGreenColorFromScalar(float scalar) noexcept
    {
        const float clamped = ClampUnitChannel(scalar);
        return LinearColor(1.0f - clamped, clamped, 0.0f, 1.0f).ToColor(false);
    }

    inline Color Color::MakeRequantizeFrom1010102(std::uint32_t bits) noexcept
    {
        const std::uint32_t r = bits & 0x3ffu;
        const std::uint32_t g = (bits >> 10u) & 0x3ffu;
        const std::uint32_t b = (bits >> 20u) & 0x3ffu;
        const std::uint32_t a = (bits >> 30u) & 0x3u;
        return Color(
            static_cast<std::uint8_t>(std::round((static_cast<float>(r) / 1023.0f) * 255.0f)),
            static_cast<std::uint8_t>(std::round((static_cast<float>(g) / 1023.0f) * 255.0f)),
            static_cast<std::uint8_t>(std::round((static_cast<float>(b) / 1023.0f) * 255.0f)),
            static_cast<std::uint8_t>(std::round((static_cast<float>(a) / 3.0f) * 255.0f)));
    }
}
