#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    inline constexpr double DoubleSmallNumber = 1.0e-12;
    inline constexpr double DoubleKindaSmallNumber = 1.0e-8;

    constexpr bool IsNearlyEqual(double a, double b, double tolerance = DoubleKindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(a - b) <= tolerance;
    }

    constexpr bool IsNearlyZero(double value, double tolerance = DoubleKindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(value) <= tolerance;
    }

    class DoubleVector2
    {
    public:
        constexpr DoubleVector2() noexcept = default;
        constexpr DoubleVector2(double x, double y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr double X() const noexcept { return m_X; }
        constexpr double Y() const noexcept { return m_Y; }

        constexpr DoubleVector2 operator+(const DoubleVector2& other) const noexcept
        {
            return DoubleVector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr DoubleVector2 operator-(const DoubleVector2& other) const noexcept
        {
            return DoubleVector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr DoubleVector2 operator*(double scalar) const noexcept
        {
            return DoubleVector2(m_X * scalar, m_Y * scalar);
        }

        constexpr DoubleVector2 operator/(double scalar) const noexcept
        {
            return DoubleVector2(m_X / scalar, m_Y / scalar);
        }

        constexpr DoubleVector2 operator-() const noexcept
        {
            return DoubleVector2(-m_X, -m_Y);
        }

        constexpr double Dot(const DoubleVector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr double LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        double Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        DoubleVector2 Normalized() const noexcept
        {
            const double length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        constexpr bool IsNearlyZero(double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance) && Ant::Math::IsNearlyZero(m_Y, tolerance);
        }

        constexpr bool IsNearlyEqual(const DoubleVector2& other, double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance);
        }

        constexpr Vector2 ToVector2() const noexcept
        {
            return Vector2(static_cast<float>(m_X), static_cast<float>(m_Y));
        }

        static constexpr DoubleVector2 FromVector2(const Vector2& value) noexcept
        {
            return DoubleVector2(value.X(), value.Y());
        }

        static constexpr DoubleVector2 Zero() noexcept
        {
            return DoubleVector2(0.0, 0.0);
        }

    private:
        double m_X = 0.0;
        double m_Y = 0.0;
    };

    class DoubleVector3
    {
    public:
        constexpr DoubleVector3() noexcept = default;
        constexpr DoubleVector3(double x, double y, double z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr double X() const noexcept { return m_X; }
        constexpr double Y() const noexcept { return m_Y; }
        constexpr double Z() const noexcept { return m_Z; }

        constexpr DoubleVector3 operator+(const DoubleVector3& other) const noexcept
        {
            return DoubleVector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr DoubleVector3 operator-(const DoubleVector3& other) const noexcept
        {
            return DoubleVector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr DoubleVector3 operator*(double scalar) const noexcept
        {
            return DoubleVector3(m_X * scalar, m_Y * scalar, m_Z * scalar);
        }

        constexpr DoubleVector3 operator/(double scalar) const noexcept
        {
            return DoubleVector3(m_X / scalar, m_Y / scalar, m_Z / scalar);
        }

        constexpr DoubleVector3 operator-() const noexcept
        {
            return DoubleVector3(-m_X, -m_Y, -m_Z);
        }

        constexpr double Dot(const DoubleVector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        constexpr DoubleVector3 Cross(const DoubleVector3& other) const noexcept
        {
            return DoubleVector3(
                (m_Y * other.m_Z) - (m_Z * other.m_Y),
                (m_Z * other.m_X) - (m_X * other.m_Z),
                (m_X * other.m_Y) - (m_Y * other.m_X));
        }

        constexpr double LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        double Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        DoubleVector3 Normalized() const noexcept
        {
            const double length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        constexpr bool IsNearlyZero(double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance)
                && Ant::Math::IsNearlyZero(m_Y, tolerance)
                && Ant::Math::IsNearlyZero(m_Z, tolerance);
        }

        constexpr bool IsNearlyEqual(const DoubleVector3& other, double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, other.m_Z, tolerance);
        }

        constexpr Vector3 ToVector3() const noexcept
        {
            return Vector3(static_cast<float>(m_X), static_cast<float>(m_Y), static_cast<float>(m_Z));
        }

        static constexpr DoubleVector3 FromVector3(const Vector3& value) noexcept
        {
            return DoubleVector3(value.X(), value.Y(), value.Z());
        }

        static constexpr DoubleVector3 Zero() noexcept
        {
            return DoubleVector3(0.0, 0.0, 0.0);
        }

    private:
        double m_X = 0.0;
        double m_Y = 0.0;
        double m_Z = 0.0;
    };

    class DoubleVector4
    {
    public:
        constexpr DoubleVector4() noexcept = default;
        constexpr DoubleVector4(double x, double y, double z, double w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr double X() const noexcept { return m_X; }
        constexpr double Y() const noexcept { return m_Y; }
        constexpr double Z() const noexcept { return m_Z; }
        constexpr double W() const noexcept { return m_W; }

        constexpr DoubleVector4 operator+(const DoubleVector4& other) const noexcept
        {
            return DoubleVector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr DoubleVector4 operator-(const DoubleVector4& other) const noexcept
        {
            return DoubleVector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr DoubleVector4 operator*(double scalar) const noexcept
        {
            return DoubleVector4(m_X * scalar, m_Y * scalar, m_Z * scalar, m_W * scalar);
        }

        constexpr DoubleVector4 operator/(double scalar) const noexcept
        {
            return DoubleVector4(m_X / scalar, m_Y / scalar, m_Z / scalar, m_W / scalar);
        }

        constexpr DoubleVector4 operator-() const noexcept
        {
            return DoubleVector4(-m_X, -m_Y, -m_Z, -m_W);
        }

        constexpr double Dot(const DoubleVector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr double LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        double Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        DoubleVector4 Normalized() const noexcept
        {
            const double length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Zero();
            }

            return *this / length;
        }

        constexpr bool IsNearlyZero(double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_X, tolerance)
                && Ant::Math::IsNearlyZero(m_Y, tolerance)
                && Ant::Math::IsNearlyZero(m_Z, tolerance)
                && Ant::Math::IsNearlyZero(m_W, tolerance);
        }

        constexpr bool IsNearlyEqual(const DoubleVector4& other, double tolerance = DoubleKindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, other.m_Z, tolerance)
                && Ant::Math::IsNearlyEqual(m_W, other.m_W, tolerance);
        }

        constexpr Vector4 ToVector4() const noexcept
        {
            return Vector4(static_cast<float>(m_X), static_cast<float>(m_Y), static_cast<float>(m_Z), static_cast<float>(m_W));
        }

        static constexpr DoubleVector4 FromVector4(const Vector4& value) noexcept
        {
            return DoubleVector4(value.X(), value.Y(), value.Z(), value.W());
        }

        static constexpr DoubleVector4 Zero() noexcept
        {
            return DoubleVector4(0.0, 0.0, 0.0, 0.0);
        }

    private:
        double m_X = 0.0;
        double m_Y = 0.0;
        double m_Z = 0.0;
        double m_W = 0.0;
    };

    class DoubleMatrix4x4
    {
    public:
        constexpr DoubleMatrix4x4() noexcept = default;

        constexpr DoubleMatrix4x4(
            double m00, double m01, double m02, double m03,
            double m10, double m11, double m12, double m13,
            double m20, double m21, double m22, double m23,
            double m30, double m31, double m32, double m33) noexcept
            : m_Values{
                { m00, m01, m02, m03 },
                { m10, m11, m12, m13 },
                { m20, m21, m22, m23 },
                { m30, m31, m32, m33 },
            }
        {
        }

        static constexpr DoubleMatrix4x4 Identity() noexcept
        {
            return DoubleMatrix4x4(
                1.0, 0.0, 0.0, 0.0,
                0.0, 1.0, 0.0, 0.0,
                0.0, 0.0, 1.0, 0.0,
                0.0, 0.0, 0.0, 1.0);
        }

        static constexpr DoubleMatrix4x4 Translation(const DoubleVector3& translation) noexcept
        {
            return DoubleMatrix4x4(
                1.0, 0.0, 0.0, 0.0,
                0.0, 1.0, 0.0, 0.0,
                0.0, 0.0, 1.0, 0.0,
                translation.X(), translation.Y(), translation.Z(), 1.0);
        }

        static constexpr DoubleMatrix4x4 Scale(const DoubleVector3& scale) noexcept
        {
            return DoubleMatrix4x4(
                scale.X(), 0.0, 0.0, 0.0,
                0.0, scale.Y(), 0.0, 0.0,
                0.0, 0.0, scale.Z(), 0.0,
                0.0, 0.0, 0.0, 1.0);
        }

        constexpr double At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr DoubleMatrix4x4 operator*(const DoubleMatrix4x4& other) const noexcept
        {
            DoubleMatrix4x4 result;
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    result.m_Values[row][column] =
                        (m_Values[row][0] * other.m_Values[0][column])
                        + (m_Values[row][1] * other.m_Values[1][column])
                        + (m_Values[row][2] * other.m_Values[2][column])
                        + (m_Values[row][3] * other.m_Values[3][column]);
                }
            }

            return result;
        }

        constexpr DoubleVector3 TransformPoint(const DoubleVector3& point) const noexcept
        {
            const double x = (point.X() * m_Values[0][0]) + (point.Y() * m_Values[1][0]) + (point.Z() * m_Values[2][0]) + m_Values[3][0];
            const double y = (point.X() * m_Values[0][1]) + (point.Y() * m_Values[1][1]) + (point.Z() * m_Values[2][1]) + m_Values[3][1];
            const double z = (point.X() * m_Values[0][2]) + (point.Y() * m_Values[1][2]) + (point.Z() * m_Values[2][2]) + m_Values[3][2];
            const double w = (point.X() * m_Values[0][3]) + (point.Y() * m_Values[1][3]) + (point.Z() * m_Values[2][3]) + m_Values[3][3];

            if (!Ant::Math::IsNearlyZero(w, DoubleSmallNumber) && !Ant::Math::IsNearlyEqual(w, 1.0))
            {
                return DoubleVector3(x / w, y / w, z / w);
            }

            return DoubleVector3(x, y, z);
        }

        constexpr DoubleVector3 TransformVector(const DoubleVector3& vector) const noexcept
        {
            return DoubleVector3(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]) + (vector.Z() * m_Values[2][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]) + (vector.Z() * m_Values[2][1]),
                (vector.X() * m_Values[0][2]) + (vector.Y() * m_Values[1][2]) + (vector.Z() * m_Values[2][2]));
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept
        {
            return Matrix4x4(
                static_cast<float>(m_Values[0][0]), static_cast<float>(m_Values[0][1]), static_cast<float>(m_Values[0][2]), static_cast<float>(m_Values[0][3]),
                static_cast<float>(m_Values[1][0]), static_cast<float>(m_Values[1][1]), static_cast<float>(m_Values[1][2]), static_cast<float>(m_Values[1][3]),
                static_cast<float>(m_Values[2][0]), static_cast<float>(m_Values[2][1]), static_cast<float>(m_Values[2][2]), static_cast<float>(m_Values[2][3]),
                static_cast<float>(m_Values[3][0]), static_cast<float>(m_Values[3][1]), static_cast<float>(m_Values[3][2]), static_cast<float>(m_Values[3][3]));
        }

    private:
        double m_Values[4][4] = {};
    };
}
