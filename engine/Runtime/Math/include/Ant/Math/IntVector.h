#pragma once

#include <Ant/Math/MathCommon.h>

#include <limits>

namespace Ant::Math
{
    namespace Detail
    {
        constexpr int SaturatingAdd(int value, int amount) noexcept
        {
            if ((amount > 0) && (value > (std::numeric_limits<int>::max() - amount)))
            {
                return std::numeric_limits<int>::max();
            }

            if ((amount < 0) && (value < (std::numeric_limits<int>::lowest() - amount)))
            {
                return std::numeric_limits<int>::lowest();
            }

            return value + amount;
        }

        constexpr int SaturatingSubtract(int value, int amount) noexcept
        {
            if ((amount > 0) && (value < (std::numeric_limits<int>::lowest() + amount)))
            {
                return std::numeric_limits<int>::lowest();
            }

            if ((amount < 0) && (value > (std::numeric_limits<int>::max() + amount)))
            {
                return std::numeric_limits<int>::max();
            }

            return value - amount;
        }

        constexpr int SaturatingDistance(int minValue, int maxValue) noexcept
        {
            if (maxValue < minValue)
            {
                return 0;
            }

            if ((minValue < 0) && (maxValue > (std::numeric_limits<int>::max() + minValue)))
            {
                return std::numeric_limits<int>::max();
            }

            return maxValue - minValue;
        }
    }

    class IntPoint
    {
    public:
        constexpr IntPoint() noexcept = default;
        constexpr IntPoint(int x, int y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr int X() const noexcept { return m_X; }
        constexpr int Y() const noexcept { return m_Y; }

        constexpr IntPoint operator+(const IntPoint& other) const noexcept
        {
            return IntPoint(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr IntPoint operator-(const IntPoint& other) const noexcept
        {
            return IntPoint(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr IntPoint operator*(int scalar) const noexcept
        {
            return IntPoint(m_X * scalar, m_Y * scalar);
        }

        constexpr IntPoint operator-() const noexcept
        {
            return IntPoint(-m_X, -m_Y);
        }

        constexpr int Dot(const IntPoint& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr IntPoint Clamp(const IntPoint& minValue, const IntPoint& maxValue) const noexcept
        {
            return IntPoint(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)));
        }

        static constexpr IntPoint Zero() noexcept
        {
            return IntPoint(0, 0);
        }

    private:
        int m_X = 0;
        int m_Y = 0;
    };

    class IntVector2
    {
    public:
        constexpr IntVector2() noexcept = default;
        constexpr IntVector2(int x, int y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr int X() const noexcept { return m_X; }
        constexpr int Y() const noexcept { return m_Y; }

        constexpr IntVector2 operator+(const IntVector2& other) const noexcept
        {
            return IntVector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr IntVector2 operator-(const IntVector2& other) const noexcept
        {
            return IntVector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr IntVector2 operator*(int scalar) const noexcept
        {
            return IntVector2(m_X * scalar, m_Y * scalar);
        }

        constexpr IntVector2 operator-() const noexcept
        {
            return IntVector2(-m_X, -m_Y);
        }

        constexpr int Dot(const IntVector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr IntVector2 Clamp(const IntVector2& minValue, const IntVector2& maxValue) const noexcept
        {
            return IntVector2(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)));
        }

        static constexpr IntVector2 Zero() noexcept
        {
            return IntVector2(0, 0);
        }

    private:
        int m_X = 0;
        int m_Y = 0;
    };

    class IntVector3
    {
    public:
        constexpr IntVector3() noexcept = default;
        constexpr IntVector3(int x, int y, int z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr int X() const noexcept { return m_X; }
        constexpr int Y() const noexcept { return m_Y; }
        constexpr int Z() const noexcept { return m_Z; }

        constexpr IntVector3 operator+(const IntVector3& other) const noexcept
        {
            return IntVector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr IntVector3 operator-(const IntVector3& other) const noexcept
        {
            return IntVector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr IntVector3 operator*(int scalar) const noexcept
        {
            return IntVector3(m_X * scalar, m_Y * scalar, m_Z * scalar);
        }

        constexpr IntVector3 operator-() const noexcept
        {
            return IntVector3(-m_X, -m_Y, -m_Z);
        }

        constexpr int Dot(const IntVector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        constexpr IntVector3 Cross(const IntVector3& other) const noexcept
        {
            return IntVector3(
                (m_Y * other.m_Z) - (m_Z * other.m_Y),
                (m_Z * other.m_X) - (m_X * other.m_Z),
                (m_X * other.m_Y) - (m_Y * other.m_X));
        }

        constexpr IntVector3 Clamp(const IntVector3& minValue, const IntVector3& maxValue) const noexcept
        {
            return IntVector3(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)),
                Ant::Math::Clamp(m_Z, Ant::Math::Min(minValue.m_Z, maxValue.m_Z), Ant::Math::Max(minValue.m_Z, maxValue.m_Z)));
        }

        static constexpr IntVector3 Zero() noexcept
        {
            return IntVector3(0, 0, 0);
        }

    private:
        int m_X = 0;
        int m_Y = 0;
        int m_Z = 0;
    };

    class IntVector4
    {
    public:
        constexpr IntVector4() noexcept = default;
        constexpr IntVector4(int x, int y, int z, int w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr int X() const noexcept { return m_X; }
        constexpr int Y() const noexcept { return m_Y; }
        constexpr int Z() const noexcept { return m_Z; }
        constexpr int W() const noexcept { return m_W; }

        constexpr IntVector4 operator+(const IntVector4& other) const noexcept
        {
            return IntVector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr IntVector4 operator-(const IntVector4& other) const noexcept
        {
            return IntVector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr IntVector4 operator*(int scalar) const noexcept
        {
            return IntVector4(m_X * scalar, m_Y * scalar, m_Z * scalar, m_W * scalar);
        }

        constexpr IntVector4 operator-() const noexcept
        {
            return IntVector4(-m_X, -m_Y, -m_Z, -m_W);
        }

        constexpr int Dot(const IntVector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr IntVector4 Clamp(const IntVector4& minValue, const IntVector4& maxValue) const noexcept
        {
            return IntVector4(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)),
                Ant::Math::Clamp(m_Z, Ant::Math::Min(minValue.m_Z, maxValue.m_Z), Ant::Math::Max(minValue.m_Z, maxValue.m_Z)),
                Ant::Math::Clamp(m_W, Ant::Math::Min(minValue.m_W, maxValue.m_W), Ant::Math::Max(minValue.m_W, maxValue.m_W)));
        }

        static constexpr IntVector4 Zero() noexcept
        {
            return IntVector4(0, 0, 0, 0);
        }

    private:
        int m_X = 0;
        int m_Y = 0;
        int m_Z = 0;
        int m_W = 0;
    };

    class IntRect
    {
    public:
        constexpr IntRect() noexcept = default;

        constexpr IntRect(const IntPoint& first, const IntPoint& second) noexcept
            : m_Min(Ant::Math::Min(first.X(), second.X()), Ant::Math::Min(first.Y(), second.Y()))
            , m_Max(Ant::Math::Max(first.X(), second.X()), Ant::Math::Max(first.Y(), second.Y()))
            , m_IsEmpty(false)
        {
        }

        static constexpr IntRect Empty() noexcept
        {
            return IntRect();
        }

        constexpr bool IsEmpty() const noexcept
        {
            return m_IsEmpty;
        }

        constexpr const IntPoint& Min() const noexcept { return m_Min; }
        constexpr const IntPoint& Max() const noexcept { return m_Max; }

        constexpr int Width() const noexcept
        {
            return m_IsEmpty ? 0 : Detail::SaturatingDistance(m_Min.X(), m_Max.X());
        }

        constexpr int Height() const noexcept
        {
            return m_IsEmpty ? 0 : Detail::SaturatingDistance(m_Min.Y(), m_Max.Y());
        }

        constexpr IntPoint Size() const noexcept
        {
            return IntPoint(Width(), Height());
        }

        constexpr bool Contains(const IntPoint& point) const noexcept
        {
            return !m_IsEmpty
                && point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y();
        }

        constexpr bool Contains(const IntRect& other) const noexcept
        {
            return other.m_IsEmpty || (!m_IsEmpty && Contains(other.m_Min) && Contains(other.m_Max));
        }

        constexpr bool Intersects(const IntRect& other) const noexcept
        {
            return !m_IsEmpty && !other.m_IsEmpty
                && m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y();
        }

        constexpr IntRect Intersected(const IntRect& other) const noexcept
        {
            if (!Intersects(other))
            {
                return Empty();
            }

            return FromOrdered(
                IntPoint(Ant::Math::Max(m_Min.X(), other.m_Min.X()), Ant::Math::Max(m_Min.Y(), other.m_Min.Y())),
                IntPoint(Ant::Math::Min(m_Max.X(), other.m_Max.X()), Ant::Math::Min(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr IntRect Unioned(const IntRect& other) const noexcept
        {
            if (m_IsEmpty)
            {
                return other;
            }

            if (other.m_IsEmpty)
            {
                return *this;
            }

            return FromOrdered(
                IntPoint(Ant::Math::Min(m_Min.X(), other.m_Min.X()), Ant::Math::Min(m_Min.Y(), other.m_Min.Y())),
                IntPoint(Ant::Math::Max(m_Max.X(), other.m_Max.X()), Ant::Math::Max(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr IntRect Expanded(int amount) const noexcept
        {
            if (m_IsEmpty)
            {
                return Empty();
            }

            return FromOrdered(
                IntPoint(Detail::SaturatingSubtract(m_Min.X(), amount), Detail::SaturatingSubtract(m_Min.Y(), amount)),
                IntPoint(Detail::SaturatingAdd(m_Max.X(), amount), Detail::SaturatingAdd(m_Max.Y(), amount)));
        }

    private:
        static constexpr IntRect FromOrdered(const IntPoint& min, const IntPoint& max) noexcept
        {
            if (max.X() < min.X() || max.Y() < min.Y())
            {
                return Empty();
            }

            IntRect rect;
            rect.m_Min = min;
            rect.m_Max = max;
            rect.m_IsEmpty = false;
            return rect;
        }

        IntPoint m_Min = IntPoint::Zero();
        IntPoint m_Max = IntPoint::Zero();
        bool m_IsEmpty = true;
    };
}
