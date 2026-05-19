#pragma once

#include <Ant/Math/RealTypes.h>

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TVector2
    {
    public:
        using FReal = T;
        using ValueType = T;

        constexpr TVector2() noexcept = default;
        constexpr TVector2(T x, T y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }

        constexpr TVector2 operator+(const TVector2& other) const noexcept
        {
            return TVector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr TVector2 operator-(const TVector2& other) const noexcept
        {
            return TVector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr TVector2 operator*(T scalar) const noexcept
        {
            return TVector2(m_X * scalar, m_Y * scalar);
        }

        constexpr TVector2 operator/(T scalar) const noexcept
        {
            return TVector2(m_X / scalar, m_Y / scalar);
        }

        constexpr TVector2 operator-() const noexcept
        {
            return TVector2(-m_X, -m_Y);
        }

        constexpr T Dot(const TVector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr T LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        T Length() const noexcept
        {
            return static_cast<T>(std::sqrt(LengthSquared()));
        }

        TVector2 Normalized() const noexcept
        {
            const T length = Length();
            if (Ant::Math::RealNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        T DistanceTo(const TVector2& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyZero(m_X, tolerance) && Ant::Math::RealNearlyZero(m_Y, tolerance);
        }

        constexpr bool IsNearlyEqual(const TVector2& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::RealNearlyEqual(m_Y, other.m_Y, tolerance);
        }

        template <SupportedReal U>
        constexpr TVector2<U> Cast() const noexcept
        {
            return TVector2<U>(static_cast<U>(m_X), static_cast<U>(m_Y));
        }

        static constexpr TVector2 Zero() noexcept
        {
            return TVector2(T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
    };

    template <SupportedReal T>
    class TVector3
    {
    public:
        using FReal = T;
        using ValueType = T;

        constexpr TVector3() noexcept = default;
        constexpr TVector3(T x, T y, T z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }
        constexpr T Z() const noexcept { return m_Z; }

        constexpr TVector3 operator+(const TVector3& other) const noexcept
        {
            return TVector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr TVector3 operator-(const TVector3& other) const noexcept
        {
            return TVector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr TVector3 operator*(T scalar) const noexcept
        {
            return TVector3(m_X * scalar, m_Y * scalar, m_Z * scalar);
        }

        constexpr TVector3 operator/(T scalar) const noexcept
        {
            return TVector3(m_X / scalar, m_Y / scalar, m_Z / scalar);
        }

        constexpr TVector3 operator-() const noexcept
        {
            return TVector3(-m_X, -m_Y, -m_Z);
        }

        constexpr T Dot(const TVector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        constexpr TVector3 Cross(const TVector3& other) const noexcept
        {
            return TVector3(
                (m_Y * other.m_Z) - (m_Z * other.m_Y),
                (m_Z * other.m_X) - (m_X * other.m_Z),
                (m_X * other.m_Y) - (m_Y * other.m_X));
        }

        constexpr T LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        T Length() const noexcept
        {
            return static_cast<T>(std::sqrt(LengthSquared()));
        }

        TVector3 Normalized() const noexcept
        {
            const T length = Length();
            if (Ant::Math::RealNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        T DistanceTo(const TVector3& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyZero(m_X, tolerance)
                && Ant::Math::RealNearlyZero(m_Y, tolerance)
                && Ant::Math::RealNearlyZero(m_Z, tolerance);
        }

        constexpr bool IsNearlyEqual(const TVector3& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::RealNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_Z, other.m_Z, tolerance);
        }

        template <SupportedReal U>
        constexpr TVector3<U> Cast() const noexcept
        {
            return TVector3<U>(static_cast<U>(m_X), static_cast<U>(m_Y), static_cast<U>(m_Z));
        }

        static constexpr TVector3 Zero() noexcept
        {
            return TVector3(T{}, T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
        T m_Z = T{};
    };

    template <SupportedReal T>
    class TVector4
    {
    public:
        using FReal = T;
        using ValueType = T;

        constexpr TVector4() noexcept = default;
        constexpr TVector4(T x, T y, T z, T w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }
        constexpr T Z() const noexcept { return m_Z; }
        constexpr T W() const noexcept { return m_W; }

        constexpr TVector4 operator+(const TVector4& other) const noexcept
        {
            return TVector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr TVector4 operator-(const TVector4& other) const noexcept
        {
            return TVector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr TVector4 operator*(T scalar) const noexcept
        {
            return TVector4(m_X * scalar, m_Y * scalar, m_Z * scalar, m_W * scalar);
        }

        constexpr TVector4 operator/(T scalar) const noexcept
        {
            return TVector4(m_X / scalar, m_Y / scalar, m_Z / scalar, m_W / scalar);
        }

        constexpr TVector4 operator-() const noexcept
        {
            return TVector4(-m_X, -m_Y, -m_Z, -m_W);
        }

        constexpr T Dot(const TVector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr T LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        T Length() const noexcept
        {
            return static_cast<T>(std::sqrt(LengthSquared()));
        }

        TVector4 Normalized() const noexcept
        {
            const T length = Length();
            if (Ant::Math::RealNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        T DistanceTo(const TVector4& other) const noexcept
        {
            return (*this - other).Length();
        }

        constexpr bool IsNearlyZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyZero(m_X, tolerance)
                && Ant::Math::RealNearlyZero(m_Y, tolerance)
                && Ant::Math::RealNearlyZero(m_Z, tolerance)
                && Ant::Math::RealNearlyZero(m_W, tolerance);
        }

        constexpr bool IsNearlyEqual(const TVector4& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::RealNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_Z, other.m_Z, tolerance)
                && Ant::Math::RealNearlyEqual(m_W, other.m_W, tolerance);
        }

        template <SupportedReal U>
        constexpr TVector4<U> Cast() const noexcept
        {
            return TVector4<U>(
                static_cast<U>(m_X),
                static_cast<U>(m_Y),
                static_cast<U>(m_Z),
                static_cast<U>(m_W));
        }

        static constexpr TVector4 Zero() noexcept
        {
            return TVector4(T{}, T{}, T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
        T m_Z = T{};
        T m_W = T{};
    };

    template <SupportedReal T>
    using TVector = TVector3<T>;

    using Vector2 = TVector2<WorldReal>;
    using Vector3 = TVector3<WorldReal>;
    using Vector4 = TVector4<WorldReal>;

    using Vector2f = TVector2<RenderReal>;
    using Vector3f = TVector3<RenderReal>;
    using Vector4f = TVector4<RenderReal>;

    using Vector2d = TVector2<double>;
    using Vector3d = TVector3<double>;
    using Vector4d = TVector4<double>;
}
