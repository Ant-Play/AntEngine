#pragma once

#include "Math/MathCommon.h"
#include "Math/RealTypes.h"

#include <cmath>
#include <limits>

namespace Ant::Math
{
    template <SupportedReal T>
    class TQuat;

    template <SupportedReal T>
    class TRotator;

    template <SupportedReal T>
    class TPlane;

    template <SupportedReal T>
    class TVector2
    {
    public:
        using RealType = T;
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

        T Size() const noexcept
        {
            return Length();
        }

        constexpr T SizeSquared() const noexcept
        {
            return LengthSquared();
        }

        static T Dist(const TVector2& a, const TVector2& b) noexcept
        {
            return a.DistanceTo(b);
        }

        static constexpr T DistSquared(const TVector2& a, const TVector2& b) noexcept
        {
            return (a - b).LengthSquared();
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

        constexpr bool Equals(const TVector2& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyEqual(other, tolerance);
        }

        constexpr bool IsZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyZero(tolerance);
        }

        constexpr bool IsUnit(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(LengthSquared(), T{ 1 }, tolerance);
        }

        TVector2 GetSafeNormal(T tolerance = RealTraits<T>::SmallNumber, const TVector2& resultIfZero = TVector2()) const noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                return resultIfZero;
            }

            return *this / static_cast<T>(std::sqrt(squareSum));
        }

        bool Normalize(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                m_X = T{};
                m_Y = T{};
                return false;
            }

            const T scale = T{ 1 } / static_cast<T>(std::sqrt(squareSum));
            m_X *= scale;
            m_Y *= scale;
            return true;
        }

        constexpr bool AllComponentsEqual(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, m_Y, tolerance);
        }

        bool ContainsNaN() const noexcept
        {
            return !std::isfinite(m_X) || !std::isfinite(m_Y);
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

        static constexpr TVector2 ZeroVector() noexcept
        {
            return Zero();
        }

        static constexpr TVector2 OneVector() noexcept
        {
            return TVector2(T{ 1 }, T{ 1 });
        }

        static constexpr TVector2 UnitX() noexcept
        {
            return TVector2(T{ 1 }, T{});
        }

        static constexpr TVector2 UnitY() noexcept
        {
            return TVector2(T{}, T{ 1 });
        }

    private:
        T m_X = T{};
        T m_Y = T{};
    };

    template <SupportedReal T>
    class TVector3
    {
    public:
        using RealType = T;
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

        T Size() const noexcept
        {
            return Length();
        }

        constexpr T SizeSquared() const noexcept
        {
            return LengthSquared();
        }

        static T Dist(const TVector3& a, const TVector3& b) noexcept
        {
            return a.DistanceTo(b);
        }

        static constexpr T DistSquared(const TVector3& a, const TVector3& b) noexcept
        {
            return (a - b).LengthSquared();
        }

        TVector3 GridSnap(T gridSize) const noexcept
        {
            return TVector3(
                Ant::Math::GridSnap(m_X, gridSize),
                Ant::Math::GridSnap(m_Y, gridSize),
                Ant::Math::GridSnap(m_Z, gridSize));
        }

        constexpr TVector3 BoundToCube(T radius) const noexcept
        {
            return TVector3(
                Clamp(m_X, -radius, radius),
                Clamp(m_Y, -radius, radius),
                Clamp(m_Z, -radius, radius));
        }

        constexpr TVector3 Reciprocal() const noexcept
        {
            const T bigNumber = std::numeric_limits<T>::max();
            return TVector3(
                m_X != T{} ? T{ 1 } / m_X : bigNumber,
                m_Y != T{} ? T{ 1 } / m_Y : bigNumber,
                m_Z != T{} ? T{ 1 } / m_Z : bigNumber);
        }

        constexpr TVector3 MirrorByVector(const TVector3& mirrorNormal) const noexcept
        {
            return *this - (mirrorNormal * (T{ 2 } * Dot(mirrorNormal)));
        }

        T CosineAngle2D(const TVector3& other) const noexcept
        {
            const TVector3 a(m_X, m_Y, T{});
            const TVector3 b(other.m_X, other.m_Y, T{});
            const TVector3 normalA = a.Normalized();
            const TVector3 normalB = b.Normalized();
            return normalA.Dot(normalB);
        }

        TVector2<T> UnitCartesianToSpherical() const noexcept
        {
            const T size = Length();
            if (Ant::Math::RealNearlyZero(size))
            {
                return TVector2<T>::Zero();
            }

            return TVector2<T>(
                static_cast<T>(std::acos(Clamp(m_Z / size, T{ -1 }, T{ 1 }))),
                static_cast<T>(std::atan2(m_Y, m_X)));
        }

        T HeadingAngle() const noexcept
        {
            const TVector3 planeDir(m_X, m_Y, T{});
            const TVector3 normalized = planeDir.Normalized();
            T angle = static_cast<T>(std::acos(Clamp(normalized.m_X, T{ -1 }, T{ 1 })));
            if (normalized.m_Y < T{})
            {
                angle = -angle;
            }

            return angle;
        }

        TRotator<T> ToOrientationRotator() const noexcept;
        TQuat<T> ToOrientationQuat() const noexcept;

        bool ContainsNaN() const noexcept
        {
            return !std::isfinite(m_X) || !std::isfinite(m_Y) || !std::isfinite(m_Z);
        }

        TVector3 Projection() const noexcept
        {
            if (Ant::Math::RealNearlyZero(m_Z, RealTraits<T>::SmallNumber))
            {
                return Zero();
            }

            const T reciprocalZ = T{ 1 } / m_Z;
            return TVector3(m_X * reciprocalZ, m_Y * reciprocalZ, T{ 1 });
        }

        TVector3 ProjectOnTo(const TVector3& vector) const noexcept
        {
            const T lengthSquared = vector.LengthSquared();
            if (Ant::Math::RealNearlyZero(lengthSquared, RealTraits<T>::SmallNumber))
            {
                return Zero();
            }

            return vector * (Dot(vector) / lengthSquared);
        }

        TVector3 ProjectOnToNormal(const TVector3& normal) const noexcept
        {
            return normal * Dot(normal);
        }

        static TVector3 PointPlaneProject(const TVector3& point, const TPlane<T>& plane) noexcept;

        static TVector3 PointPlaneProject(const TVector3& point, const TVector3& planeBase, const TVector3& planeNormal) noexcept
        {
            const TVector3 normal = planeNormal.Normalized();
            return point - (normal * ((point - planeBase).Dot(normal)));
        }

        static TVector3 PointPlaneProject(const TVector3& point, const TVector3& a, const TVector3& b, const TVector3& c) noexcept
        {
            const TVector3 normal = (b - a).Cross(c - a).Normalized();
            return PointPlaneProject(point, a, normal);
        }

        static TVector3 VectorPlaneProject(const TVector3& vector, const TVector3& planeNormal) noexcept
        {
            const TVector3 normal = planeNormal.Normalized();
            return vector - (normal * vector.Dot(normal));
        }

        TVector3 MirrorByPlane(const TPlane<T>& plane) const noexcept;

        void FindBestAxisVectors(TVector3& outAxis1, TVector3& outAxis2) const noexcept
        {
            const TVector3 normal = Normalized();
            if (normal.IsNearlyZero())
            {
                outAxis1 = UnitX();
                outAxis2 = UnitY();
                return;
            }

            const T absX = Ant::Math::Abs(normal.m_X);
            const T absY = Ant::Math::Abs(normal.m_Y);
            const T absZ = Ant::Math::Abs(normal.m_Z);
            const TVector3 candidate = (absZ > absX && absZ > absY) ? UnitX() : UnitZ();

            outAxis1 = (candidate - (normal * candidate.Dot(normal))).Normalized();
            outAxis2 = outAxis1.Cross(normal).Normalized();
        }

        static void CreateOrthonormalBasis(TVector3& xAxis, TVector3& yAxis, TVector3& zAxis) noexcept
        {
            zAxis = zAxis.Normalized();
            if (zAxis.IsNearlyZero())
            {
                zAxis = UnitZ();
            }

            xAxis = (xAxis - (zAxis * xAxis.Dot(zAxis))).Normalized();
            if (xAxis.IsNearlyZero())
            {
                zAxis.FindBestAxisVectors(xAxis, yAxis);
                return;
            }

            yAxis = (yAxis - (zAxis * yAxis.Dot(zAxis)) - (xAxis * yAxis.Dot(xAxis))).Normalized();
            if (yAxis.IsNearlyZero())
            {
                yAxis = zAxis.Cross(xAxis).Normalized();
            }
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

        constexpr bool Equals(const TVector3& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyEqual(other, tolerance);
        }

        constexpr bool IsZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyZero(tolerance);
        }

        constexpr bool IsUnit(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(LengthSquared(), T{ 1 }, tolerance);
        }

        TVector3 GetSafeNormal(T tolerance = RealTraits<T>::SmallNumber, const TVector3& resultIfZero = TVector3()) const noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                return resultIfZero;
            }

            return *this / static_cast<T>(std::sqrt(squareSum));
        }

        bool Normalize(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                m_X = T{};
                m_Y = T{};
                m_Z = T{};
                return false;
            }

            const T scale = T{ 1 } / static_cast<T>(std::sqrt(squareSum));
            m_X *= scale;
            m_Y *= scale;
            m_Z *= scale;
            return true;
        }

        constexpr bool AllComponentsEqual(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_X, m_Z, tolerance);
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

        static constexpr TVector3 ZeroVector() noexcept
        {
            return Zero();
        }

        static constexpr TVector3 One() noexcept
        {
            return TVector3(T{ 1 }, T{ 1 }, T{ 1 });
        }

        static constexpr TVector3 OneVector() noexcept
        {
            return One();
        }

        static constexpr TVector3 UpVector() noexcept
        {
            return TVector3(T{}, T{}, T{ 1 });
        }

        static constexpr TVector3 DownVector() noexcept
        {
            return TVector3(T{}, T{}, T{ -1 });
        }

        static constexpr TVector3 ForwardVector() noexcept
        {
            return TVector3(T{ 1 }, T{}, T{});
        }

        static constexpr TVector3 BackwardVector() noexcept
        {
            return TVector3(T{ -1 }, T{}, T{});
        }

        static constexpr TVector3 RightVector() noexcept
        {
            return TVector3(T{}, T{ 1 }, T{});
        }

        static constexpr TVector3 LeftVector() noexcept
        {
            return TVector3(T{}, T{ -1 }, T{});
        }

        static constexpr TVector3 XAxisVector() noexcept
        {
            return ForwardVector();
        }

        static constexpr TVector3 YAxisVector() noexcept
        {
            return RightVector();
        }

        static constexpr TVector3 ZAxisVector() noexcept
        {
            return UpVector();
        }

        static constexpr TVector3 UnitX() noexcept
        {
            return XAxisVector();
        }

        static constexpr TVector3 UnitY() noexcept
        {
            return YAxisVector();
        }

        static constexpr TVector3 UnitZ() noexcept
        {
            return ZAxisVector();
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
        using RealType = T;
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

        T Size() const noexcept
        {
            return Length();
        }

        constexpr T SizeSquared() const noexcept
        {
            return LengthSquared();
        }

        static T Dist(const TVector4& a, const TVector4& b) noexcept
        {
            return a.DistanceTo(b);
        }

        static constexpr T DistSquared(const TVector4& a, const TVector4& b) noexcept
        {
            return (a - b).LengthSquared();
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

        constexpr bool Equals(const TVector4& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyEqual(other, tolerance);
        }

        constexpr bool IsZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyZero(tolerance);
        }

        constexpr bool IsUnit(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(LengthSquared(), T{ 1 }, tolerance);
        }

        TVector4 GetSafeNormal(T tolerance = RealTraits<T>::SmallNumber, const TVector4& resultIfZero = TVector4()) const noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                return resultIfZero;
            }

            return *this / static_cast<T>(std::sqrt(squareSum));
        }

        bool Normalize(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            const T squareSum = LengthSquared();
            if (squareSum <= (tolerance * tolerance))
            {
                m_X = T{};
                m_Y = T{};
                m_Z = T{};
                m_W = T{};
                return false;
            }

            const T scale = T{ 1 } / static_cast<T>(std::sqrt(squareSum));
            m_X *= scale;
            m_Y *= scale;
            m_Z *= scale;
            m_W *= scale;
            return true;
        }

        constexpr bool AllComponentsEqual(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_X, m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_X, m_Z, tolerance)
                && Ant::Math::RealNearlyEqual(m_X, m_W, tolerance);
        }

        bool ContainsNaN() const noexcept
        {
            return !std::isfinite(m_X) || !std::isfinite(m_Y) || !std::isfinite(m_Z) || !std::isfinite(m_W);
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

        static constexpr TVector4 ZeroVector() noexcept
        {
            return Zero();
        }

        static constexpr TVector4 OneVector() noexcept
        {
            return TVector4(T{ 1 }, T{ 1 }, T{ 1 }, T{ 1 });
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
