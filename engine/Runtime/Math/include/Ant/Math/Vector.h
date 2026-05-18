#pragma once

#include <Ant/Math/MathCommon.h>

#include <cmath>

namespace Ant::Math
{
    class Vector2
    {
    public:
        constexpr Vector2() noexcept = default;
        constexpr Vector2(float x, float y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }

        constexpr Vector2 operator+(const Vector2& other) const noexcept
        {
            return Vector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr Vector2 operator-(const Vector2& other) const noexcept
        {
            return Vector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr Vector2 operator*(float scalar) const noexcept
        {
            return Vector2(m_X * scalar, m_Y * scalar);
        }

        constexpr Vector2 operator/(float scalar) const noexcept
        {
            return Vector2(m_X / scalar, m_Y / scalar);
        }

        constexpr Vector2 operator-() const noexcept
        {
            return Vector2(-m_X, -m_Y);
        }

        constexpr float Dot(const Vector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr float LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        float Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        Vector2 Normalized() const noexcept
        {
            const float length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        float DistanceTo(const Vector2& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance) && Ant::Math::IsNearlyZero(m_Y, tolerance);
        }

        constexpr bool IsNearlyEqual(const Vector2& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance);
        }

        static constexpr Vector2 Zero() noexcept
        {
            return Vector2(0.0f, 0.0f);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
    };

    class Vector3
    {
    public:
        constexpr Vector3() noexcept = default;
        constexpr Vector3(float x, float y, float z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }

        constexpr Vector3 operator+(const Vector3& other) const noexcept
        {
            return Vector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr Vector3 operator-(const Vector3& other) const noexcept
        {
            return Vector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr Vector3 operator*(float scalar) const noexcept
        {
            return Vector3(m_X * scalar, m_Y * scalar, m_Z * scalar);
        }

        constexpr Vector3 operator/(float scalar) const noexcept
        {
            return Vector3(m_X / scalar, m_Y / scalar, m_Z / scalar);
        }

        constexpr Vector3 operator-() const noexcept
        {
            return Vector3(-m_X, -m_Y, -m_Z);
        }

        constexpr float Dot(const Vector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        constexpr Vector3 Cross(const Vector3& other) const noexcept
        {
            return Vector3(
                (m_Y * other.m_Z) - (m_Z * other.m_Y),
                (m_Z * other.m_X) - (m_X * other.m_Z),
                (m_X * other.m_Y) - (m_Y * other.m_X));
        }

        constexpr float LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        float Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        Vector3 Normalized() const noexcept
        {
            const float length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        float DistanceTo(const Vector3& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance)
                && Ant::Math::IsNearlyZero(m_Y, tolerance)
                && Ant::Math::IsNearlyZero(m_Z, tolerance);
        }

        constexpr bool IsNearlyEqual(const Vector3& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, other.m_Z, tolerance);
        }

        static constexpr Vector3 Zero() noexcept
        {
            return Vector3(0.0f, 0.0f, 0.0f);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
    };

    class Vector4
    {
    public:
        constexpr Vector4() noexcept = default;
        constexpr Vector4(float x, float y, float z, float w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }
        constexpr float W() const noexcept { return m_W; }

        constexpr Vector4 operator+(const Vector4& other) const noexcept
        {
            return Vector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr Vector4 operator-(const Vector4& other) const noexcept
        {
            return Vector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr Vector4 operator*(float scalar) const noexcept
        {
            return Vector4(m_X * scalar, m_Y * scalar, m_Z * scalar, m_W * scalar);
        }

        constexpr Vector4 operator/(float scalar) const noexcept
        {
            return Vector4(m_X / scalar, m_Y / scalar, m_Z / scalar, m_W / scalar);
        }

        constexpr Vector4 operator-() const noexcept
        {
            return Vector4(-m_X, -m_Y, -m_Z, -m_W);
        }

        constexpr float Dot(const Vector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr float LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        float Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        Vector4 Normalized() const noexcept
        {
            const float length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        float DistanceTo(const Vector4& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance)
                && Ant::Math::IsNearlyZero(m_Y, tolerance)
                && Ant::Math::IsNearlyZero(m_Z, tolerance)
                && Ant::Math::IsNearlyZero(m_W, tolerance);
        }

        constexpr bool IsNearlyEqual(const Vector4& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, other.m_Z, tolerance)
                && Ant::Math::IsNearlyEqual(m_W, other.m_W, tolerance);
        }

        static constexpr Vector4 Zero() noexcept
        {
            return Vector4(0.0f, 0.0f, 0.0f, 0.0f);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
        float m_W = 0.0f;
    };
}
