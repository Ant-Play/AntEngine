#pragma once

#include <Ant/Math/Color.h>
#include <Ant/Math/Float16.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <cstdint>

namespace Ant::Math
{
    namespace Detail
    {
        inline float ClampUNorm(float value) noexcept
        {
            if (!(value > 0.0f))
            {
                return 0.0f;
            }

            if (!(value < 1.0f))
            {
                return 1.0f;
            }

            return value;
        }

        inline float ClampSNorm(float value) noexcept
        {
            if (value != value)
            {
                return 0.0f;
            }

            if (value <= -1.0f)
            {
                return -1.0f;
            }

            if (value >= 1.0f)
            {
                return 1.0f;
            }

            return value;
        }

        inline std::uint32_t QuantizeUNormToBits(float value, std::uint32_t maxBits) noexcept
        {
            return static_cast<std::uint32_t>(std::round(ClampUNorm(value) * static_cast<float>(maxBits)));
        }

        constexpr float DequantizeUNormBits(std::uint32_t bits, std::uint32_t maxBits) noexcept
        {
            return static_cast<float>(bits) / static_cast<float>(maxBits);
        }
    }

    class Float16Color
    {
    public:
        constexpr Float16Color() noexcept = default;

        explicit Float16Color(const LinearColor& color) noexcept
            : m_R(color.R())
            , m_G(color.G())
            , m_B(color.B())
            , m_A(color.A())
        {
        }

        Float16Color(float r, float g, float b, float a = 1.0f) noexcept
            : Float16Color(LinearColor(r, g, b, a))
        {
        }

        constexpr const Float16& R() const noexcept { return m_R; }
        constexpr const Float16& G() const noexcept { return m_G; }
        constexpr const Float16& B() const noexcept { return m_B; }
        constexpr const Float16& A() const noexcept { return m_A; }

        LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(m_R.ToFloat(), m_G.ToFloat(), m_B.ToFloat(), m_A.ToFloat());
        }

    private:
        Float16 m_R;
        Float16 m_G;
        Float16 m_B;
        Float16 m_A;
    };

    class PackedUNorm8
    {
    public:
        constexpr PackedUNorm8() noexcept = default;

        explicit PackedUNorm8(float value) noexcept
            : m_Bits(static_cast<std::uint8_t>(std::round(Detail::ClampUNorm(value) * 255.0f)))
        {
        }

        explicit constexpr PackedUNorm8(std::uint8_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint8_t Bits() const noexcept { return m_Bits; }

        constexpr float ToFloat() const noexcept
        {
            return static_cast<float>(m_Bits) / 255.0f;
        }

    private:
        std::uint8_t m_Bits = 0;
    };

    class PackedSNorm8
    {
    public:
        constexpr PackedSNorm8() noexcept = default;

        explicit PackedSNorm8(float value) noexcept
            : m_Bits(static_cast<std::int8_t>(std::round(Detail::ClampSNorm(value) * 127.0f)))
        {
        }

        explicit constexpr PackedSNorm8(std::int8_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::int8_t Bits() const noexcept { return m_Bits; }

        constexpr float ToFloat() const noexcept
        {
            return static_cast<float>(m_Bits) / 127.0f;
        }

    private:
        std::int8_t m_Bits = 0;
    };

    class PackedNormal8
    {
    public:
        constexpr PackedNormal8() noexcept = default;

        explicit PackedNormal8(const Vector3f& normal) noexcept
        {
            const Vector3f unit = normal.Normalized();
            m_X = PackedSNorm8(unit.X());
            m_Y = PackedSNorm8(unit.Y());
            m_Z = PackedSNorm8(unit.Z());
        }

        PackedNormal8(float x, float y, float z) noexcept
            : PackedNormal8(Vector3f(x, y, z))
        {
        }

        constexpr const PackedSNorm8& X() const noexcept { return m_X; }
        constexpr const PackedSNorm8& Y() const noexcept { return m_Y; }
        constexpr const PackedSNorm8& Z() const noexcept { return m_Z; }

        constexpr Vector3f ToVector3() const noexcept
        {
            return Vector3f(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat());
        }

    private:
        PackedSNorm8 m_X;
        PackedSNorm8 m_Y;
        PackedSNorm8 m_Z;
    };

    class PackedRGBA16UNorm
    {
    public:
        constexpr PackedRGBA16UNorm() noexcept = default;

        explicit PackedRGBA16UNorm(const LinearColor& color) noexcept
            : m_R(QuantizeUNormFloatTo16(color.R()))
            , m_G(QuantizeUNormFloatTo16(color.G()))
            , m_B(QuantizeUNormFloatTo16(color.B()))
            , m_A(QuantizeUNormFloatTo16(color.A()))
        {
        }

        constexpr PackedRGBA16UNorm(std::uint16_t r, std::uint16_t g, std::uint16_t b, std::uint16_t a = 65535u) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        constexpr std::uint16_t R() const noexcept { return m_R; }
        constexpr std::uint16_t G() const noexcept { return m_G; }
        constexpr std::uint16_t B() const noexcept { return m_B; }
        constexpr std::uint16_t A() const noexcept { return m_A; }

        constexpr LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(
                DequantizeUNorm16(m_R),
                DequantizeUNorm16(m_G),
                DequantizeUNorm16(m_B),
                DequantizeUNorm16(m_A));
        }

    private:
        std::uint16_t m_R = 0;
        std::uint16_t m_G = 0;
        std::uint16_t m_B = 0;
        std::uint16_t m_A = 0;
    };

    class PackedRGB10A2UNorm
    {
    public:
        constexpr PackedRGB10A2UNorm() noexcept = default;

        explicit PackedRGB10A2UNorm(const LinearColor& color) noexcept
            : m_Bits(
                (Detail::QuantizeUNormToBits(color.R(), 1023u) & 0x3ffu)
                | ((Detail::QuantizeUNormToBits(color.G(), 1023u) & 0x3ffu) << 10u)
                | ((Detail::QuantizeUNormToBits(color.B(), 1023u) & 0x3ffu) << 20u)
                | ((Detail::QuantizeUNormToBits(color.A(), 3u) & 0x3u) << 30u))
        {
        }

        explicit constexpr PackedRGB10A2UNorm(std::uint32_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint32_t Bits() const noexcept { return m_Bits; }
        constexpr std::uint16_t R() const noexcept { return static_cast<std::uint16_t>(m_Bits & 0x3ffu); }
        constexpr std::uint16_t G() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 10u) & 0x3ffu); }
        constexpr std::uint16_t B() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 20u) & 0x3ffu); }
        constexpr std::uint8_t A() const noexcept { return static_cast<std::uint8_t>((m_Bits >> 30u) & 0x3u); }

        constexpr LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(
                Detail::DequantizeUNormBits(R(), 1023u),
                Detail::DequantizeUNormBits(G(), 1023u),
                Detail::DequantizeUNormBits(B(), 1023u),
                Detail::DequantizeUNormBits(A(), 3u));
        }

    private:
        std::uint32_t m_Bits = 0;
    };
}
