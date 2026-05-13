#pragma once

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

        constexpr float Dot(const Vector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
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

        constexpr float Dot(const Vector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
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

        constexpr float Dot(const Vector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
        float m_W = 0.0f;
    };
}
