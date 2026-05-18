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

        explicit PackedNormal8(const Vector3& normal) noexcept
        {
            const Vector3 unit = normal.Normalized();
            m_X = PackedSNorm8(unit.X());
            m_Y = PackedSNorm8(unit.Y());
            m_Z = PackedSNorm8(unit.Z());
        }

        PackedNormal8(float x, float y, float z) noexcept
            : PackedNormal8(Vector3(x, y, z))
        {
        }

        constexpr const PackedSNorm8& X() const noexcept { return m_X; }
        constexpr const PackedSNorm8& Y() const noexcept { return m_Y; }
        constexpr const PackedSNorm8& Z() const noexcept { return m_Z; }

        constexpr Vector3 ToVector3() const noexcept
        {
            return Vector3(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat());
        }

    private:
        PackedSNorm8 m_X;
        PackedSNorm8 m_Y;
        PackedSNorm8 m_Z;
    };
}
