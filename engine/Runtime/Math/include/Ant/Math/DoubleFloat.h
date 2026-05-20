#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/PrecisionCast.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    namespace Detail
    {
        struct DoubleFloatParts
        {
            double High = 0.0;
            double Low = 0.0;
        };

        constexpr DoubleFloatParts TwoSum(double a, double b) noexcept
        {
            const double sum = a + b;
            const double bVirtual = sum - a;
            const double aVirtual = sum - bVirtual;
            const double bRoundoff = b - bVirtual;
            const double aRoundoff = a - aVirtual;
            return DoubleFloatParts{ sum, aRoundoff + bRoundoff };
        }

        constexpr DoubleFloatParts QuickTwoSum(double a, double b) noexcept
        {
            const double sum = a + b;
            return DoubleFloatParts{ sum, b - (sum - a) };
        }

        constexpr DoubleFloatParts TwoProduct(double a, double b) noexcept
        {
            constexpr double Splitter = 134217729.0;

            const double product = a * b;
            const double aSplit = Splitter * a;
            const double aHigh = aSplit - (aSplit - a);
            const double aLow = a - aHigh;
            const double bSplit = Splitter * b;
            const double bHigh = bSplit - (bSplit - b);
            const double bLow = b - bHigh;
            const double error = ((aHigh * bHigh - product) + (aHigh * bLow) + (aLow * bHigh)) + (aLow * bLow);

            return DoubleFloatParts{ product, error };
        }
    }

    class DoubleFloat
    {
    public:
        constexpr DoubleFloat() noexcept = default;

        constexpr DoubleFloat(double high, double low = 0.0) noexcept
            : m_High(high)
            , m_Low(low)
        {
        }

        constexpr double High() const noexcept { return m_High; }
        constexpr double Low() const noexcept { return m_Low; }

        static constexpr DoubleFloat FromDouble(double value) noexcept
        {
            return DoubleFloat(value, 0.0);
        }

        constexpr double ToDouble() const noexcept
        {
            return m_High + m_Low;
        }

        constexpr DoubleFloat Normalized() const noexcept
        {
            const Detail::DoubleFloatParts parts = Detail::QuickTwoSum(m_High, m_Low);
            return DoubleFloat(parts.High, parts.Low);
        }

        constexpr DoubleFloat operator+(const DoubleFloat& other) const noexcept
        {
            const Detail::DoubleFloatParts highParts = Detail::TwoSum(m_High, other.m_High);
            const double low = highParts.Low + m_Low + other.m_Low;
            return DoubleFloat(highParts.High, low).Normalized();
        }

        constexpr DoubleFloat operator-(const DoubleFloat& other) const noexcept
        {
            return *this + (-other);
        }

        constexpr DoubleFloat operator*(const DoubleFloat& other) const noexcept
        {
            const Detail::DoubleFloatParts product = Detail::TwoProduct(m_High, other.m_High);
            const double low = product.Low + (m_High * other.m_Low) + (m_Low * other.m_High);
            return DoubleFloat(product.High, low).Normalized();
        }

        constexpr DoubleFloat operator/(const DoubleFloat& other) const noexcept
        {
            return DoubleFloat::FromDouble(ToDouble() / other.ToDouble());
        }

        constexpr DoubleFloat operator-() const noexcept
        {
            return DoubleFloat(-m_High, -m_Low);
        }

        constexpr DoubleFloat Reciprocal() const noexcept
        {
            return DoubleFloat::FromDouble(1.0 / ToDouble());
        }

        constexpr bool IsNearlyEqual(const DoubleFloat& other, double tolerance = 1.0e-12) const noexcept
        {
            const DoubleFloat difference = (*this - other).Normalized();
            return Ant::Math::Abs(difference.m_High) <= tolerance && Ant::Math::Abs(difference.m_Low) <= tolerance;
        }

    private:
        double m_High = 0.0;
        double m_Low = 0.0;
    };

    class DoubleFloatVector2
    {
    public:
        constexpr DoubleFloatVector2() noexcept = default;

        constexpr DoubleFloatVector2(const DoubleFloat& x, const DoubleFloat& y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr const DoubleFloat& X() const noexcept { return m_X; }
        constexpr const DoubleFloat& Y() const noexcept { return m_Y; }

        static constexpr DoubleFloatVector2 FromVector2d(const Vector2d& value) noexcept
        {
            return DoubleFloatVector2(DoubleFloat::FromDouble(value.X()), DoubleFloat::FromDouble(value.Y()));
        }

        static constexpr DoubleFloatVector2 FromVector2f(const Vector2f& value) noexcept
        {
            return FromVector2d(value.template Cast<double>());
        }

        constexpr Vector2d ToVector2d() const noexcept
        {
            return Vector2d(m_X.ToDouble(), m_Y.ToDouble());
        }

        constexpr Vector2f ToVector2f() const noexcept
        {
            return Vector2f(
                Ant::Math::RealToFloatClamped(m_X.ToDouble()),
                Ant::Math::RealToFloatClamped(m_Y.ToDouble()));
        }

        constexpr DoubleFloatVector2 operator+(const DoubleFloatVector2& other) const noexcept
        {
            return DoubleFloatVector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr DoubleFloatVector2 operator-(const DoubleFloatVector2& other) const noexcept
        {
            return DoubleFloatVector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr DoubleFloat Dot(const DoubleFloatVector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        DoubleFloat Length() const noexcept
        {
            return DoubleFloat::FromDouble(std::sqrt(Dot(*this).ToDouble()));
        }

        DoubleFloatVector2 Normalized() const noexcept
        {
            const double length = Length().ToDouble();
            if (Ant::Math::RealNearlyZero(length))
            {
                return DoubleFloatVector2();
            }

            return DoubleFloatVector2(
                DoubleFloat::FromDouble(m_X.ToDouble() / length),
                DoubleFloat::FromDouble(m_Y.ToDouble() / length));
        }

    private:
        DoubleFloat m_X;
        DoubleFloat m_Y;
    };

    class DoubleFloatVector3
    {
    public:
        constexpr DoubleFloatVector3() noexcept = default;

        constexpr DoubleFloatVector3(const DoubleFloat& x, const DoubleFloat& y, const DoubleFloat& z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr const DoubleFloat& X() const noexcept { return m_X; }
        constexpr const DoubleFloat& Y() const noexcept { return m_Y; }
        constexpr const DoubleFloat& Z() const noexcept { return m_Z; }

        static constexpr DoubleFloatVector3 FromVector3d(const Vector3d& value) noexcept
        {
            return DoubleFloatVector3(
                DoubleFloat::FromDouble(value.X()),
                DoubleFloat::FromDouble(value.Y()),
                DoubleFloat::FromDouble(value.Z()));
        }

        static constexpr DoubleFloatVector3 FromVector3f(const Vector3f& value) noexcept
        {
            return FromVector3d(value.template Cast<double>());
        }

        static constexpr DoubleFloatVector3 FromVector3(const Vector3d& value) noexcept
        {
            return FromVector3d(value);
        }

        constexpr Vector3d ToVector3d() const noexcept
        {
            return Vector3d(m_X.ToDouble(), m_Y.ToDouble(), m_Z.ToDouble());
        }

        constexpr Vector3f ToVector3f() const noexcept
        {
            return Vector3f(
                Ant::Math::RealToFloatClamped(m_X.ToDouble()),
                Ant::Math::RealToFloatClamped(m_Y.ToDouble()),
                Ant::Math::RealToFloatClamped(m_Z.ToDouble()));
        }

        constexpr Vector3d ToVector3() const noexcept
        {
            return ToVector3d();
        }

        constexpr DoubleFloatVector3 operator+(const DoubleFloatVector3& other) const noexcept
        {
            return DoubleFloatVector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr DoubleFloatVector3 operator-(const DoubleFloatVector3& other) const noexcept
        {
            return DoubleFloatVector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr DoubleFloat Dot(const DoubleFloatVector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        DoubleFloat Length() const noexcept
        {
            return DoubleFloat::FromDouble(std::sqrt(Dot(*this).ToDouble()));
        }

        DoubleFloatVector3 Normalized() const noexcept
        {
            const double length = Length().ToDouble();
            if (Ant::Math::RealNearlyZero(length))
            {
                return DoubleFloatVector3();
            }

            return DoubleFloatVector3(
                DoubleFloat::FromDouble(m_X.ToDouble() / length),
                DoubleFloat::FromDouble(m_Y.ToDouble() / length),
                DoubleFloat::FromDouble(m_Z.ToDouble() / length));
        }

        constexpr Vector3d OffsetFrom(const DoubleFloatVector3& origin) const noexcept
        {
            return (*this - origin).ToVector3();
        }

        constexpr Vector3f OffsetFromRender(const DoubleFloatVector3& origin) const noexcept
        {
            return (*this - origin).ToVector3f();
        }

    private:
        DoubleFloat m_X;
        DoubleFloat m_Y;
        DoubleFloat m_Z;
    };

    class DoubleFloatVector4
    {
    public:
        constexpr DoubleFloatVector4() noexcept = default;

        constexpr DoubleFloatVector4(const DoubleFloat& x, const DoubleFloat& y, const DoubleFloat& z, const DoubleFloat& w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr const DoubleFloat& X() const noexcept { return m_X; }
        constexpr const DoubleFloat& Y() const noexcept { return m_Y; }
        constexpr const DoubleFloat& Z() const noexcept { return m_Z; }
        constexpr const DoubleFloat& W() const noexcept { return m_W; }

        static constexpr DoubleFloatVector4 FromVector4d(const Vector4d& value) noexcept
        {
            return DoubleFloatVector4(
                DoubleFloat::FromDouble(value.X()),
                DoubleFloat::FromDouble(value.Y()),
                DoubleFloat::FromDouble(value.Z()),
                DoubleFloat::FromDouble(value.W()));
        }

        static constexpr DoubleFloatVector4 FromVector4f(const Vector4f& value) noexcept
        {
            return FromVector4d(value.template Cast<double>());
        }

        constexpr Vector4d ToVector4d() const noexcept
        {
            return Vector4d(m_X.ToDouble(), m_Y.ToDouble(), m_Z.ToDouble(), m_W.ToDouble());
        }

        constexpr Vector4f ToVector4f() const noexcept
        {
            return Vector4f(
                Ant::Math::RealToFloatClamped(m_X.ToDouble()),
                Ant::Math::RealToFloatClamped(m_Y.ToDouble()),
                Ant::Math::RealToFloatClamped(m_Z.ToDouble()),
                Ant::Math::RealToFloatClamped(m_W.ToDouble()));
        }

        constexpr DoubleFloatVector4 operator+(const DoubleFloatVector4& other) const noexcept
        {
            return DoubleFloatVector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr DoubleFloatVector4 operator-(const DoubleFloatVector4& other) const noexcept
        {
            return DoubleFloatVector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr DoubleFloat Dot(const DoubleFloatVector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

    private:
        DoubleFloat m_X;
        DoubleFloat m_Y;
        DoubleFloat m_Z;
        DoubleFloat m_W;
    };

    class DoubleFloatMatrix
    {
    public:
        constexpr DoubleFloatMatrix() noexcept = default;

        explicit constexpr DoubleFloatMatrix(const Matrix4x4d& matrix) noexcept
            : m_Matrix(matrix)
        {
        }

        static constexpr DoubleFloatMatrix FromMatrix4x4d(const Matrix4x4d& matrix) noexcept
        {
            return DoubleFloatMatrix(matrix);
        }

        static constexpr DoubleFloatMatrix FromMatrix4x4f(const Matrix4x4f& matrix) noexcept
        {
            return DoubleFloatMatrix(matrix.template Cast<double>());
        }

        constexpr Matrix4x4d ToMatrix4x4d() const noexcept
        {
            return m_Matrix;
        }

        constexpr Matrix4x4f ToMatrix4x4f() const noexcept
        {
            return m_Matrix.template Cast<float>();
        }

        constexpr DoubleFloat At(int row, int column) const noexcept
        {
            return DoubleFloat::FromDouble(m_Matrix.At(row, column));
        }

        constexpr DoubleFloatVector3 TransformPosition(const DoubleFloatVector3& point) const noexcept
        {
            const DoubleFloat x =
                (point.X() * At(0, 0)) + (point.Y() * At(1, 0)) + (point.Z() * At(2, 0)) + At(3, 0);
            const DoubleFloat y =
                (point.X() * At(0, 1)) + (point.Y() * At(1, 1)) + (point.Z() * At(2, 1)) + At(3, 1);
            const DoubleFloat z =
                (point.X() * At(0, 2)) + (point.Y() * At(1, 2)) + (point.Z() * At(2, 2)) + At(3, 2);
            const DoubleFloat w =
                (point.X() * At(0, 3)) + (point.Y() * At(1, 3)) + (point.Z() * At(2, 3)) + At(3, 3);

            if (!Ant::Math::RealNearlyZero(w.ToDouble()) && !Ant::Math::RealNearlyEqual(w.ToDouble(), 1.0))
            {
                return DoubleFloatVector3(x / w, y / w, z / w);
            }

            return DoubleFloatVector3(x, y, z);
        }

        constexpr DoubleFloatVector3 TransformVector(const DoubleFloatVector3& vector) const noexcept
        {
            return DoubleFloatVector3(
                (vector.X() * At(0, 0)) + (vector.Y() * At(1, 0)) + (vector.Z() * At(2, 0)),
                (vector.X() * At(0, 1)) + (vector.Y() * At(1, 1)) + (vector.Z() * At(2, 1)),
                (vector.X() * At(0, 2)) + (vector.Y() * At(1, 2)) + (vector.Z() * At(2, 2)));
        }

    private:
        Matrix4x4d m_Matrix = Matrix4x4d::Identity();
    };

    class DoubleFloatInverseMatrix
    {
    public:
        constexpr DoubleFloatInverseMatrix() noexcept = default;

        explicit constexpr DoubleFloatInverseMatrix(const Matrix4x4d& matrix) noexcept
            : m_Matrix(DoubleFloatMatrix::FromMatrix4x4d(matrix))
        {
        }

        static constexpr DoubleFloatInverseMatrix FromMatrix4x4d(const Matrix4x4d& matrix) noexcept
        {
            return DoubleFloatInverseMatrix(matrix);
        }

        static constexpr DoubleFloatInverseMatrix FromMatrix4x4f(const Matrix4x4f& matrix) noexcept
        {
            return DoubleFloatInverseMatrix(matrix.template Cast<double>());
        }

        constexpr Matrix4x4d ToMatrix4x4d() const noexcept
        {
            return m_Matrix.ToMatrix4x4d();
        }

        constexpr Matrix4x4f ToMatrix4x4f() const noexcept
        {
            return m_Matrix.ToMatrix4x4f();
        }

        constexpr DoubleFloatVector3 TransformPosition(const DoubleFloatVector3& point) const noexcept
        {
            return m_Matrix.TransformPosition(point);
        }

        constexpr DoubleFloatVector3 TransformVector(const DoubleFloatVector3& vector) const noexcept
        {
            return m_Matrix.TransformVector(vector);
        }

    private:
        DoubleFloatMatrix m_Matrix;
    };
}
