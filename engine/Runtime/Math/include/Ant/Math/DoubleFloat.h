#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/PrecisionCast.h>
#include <Ant/Math/Vector.h>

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

        constexpr DoubleFloat operator-() const noexcept
        {
            return DoubleFloat(-m_High, -m_Low);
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
}
