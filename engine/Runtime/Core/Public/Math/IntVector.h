#pragma once

#include "Math/MathCommon.h"

#include <concepts>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace Ant::Math
{
    namespace Detail
    {
        template <std::integral IntType>
        constexpr IntType SaturatingAdd(IntType value, IntType amount) noexcept
        {
            if constexpr (std::is_unsigned_v<IntType>)
            {
                if (value > (std::numeric_limits<IntType>::max() - amount))
                {
                    return std::numeric_limits<IntType>::max();
                }

                return value + amount;
            }
            else
            {
                if ((amount > IntType{}) && (value > (std::numeric_limits<IntType>::max() - amount)))
                {
                    return std::numeric_limits<IntType>::max();
                }

                if ((amount < IntType{}) && (value < (std::numeric_limits<IntType>::lowest() - amount)))
                {
                    return std::numeric_limits<IntType>::lowest();
                }

                return value + amount;
            }
        }

        template <std::integral IntType>
        constexpr IntType SaturatingSubtract(IntType value, IntType amount) noexcept
        {
            if constexpr (std::is_unsigned_v<IntType>)
            {
                if (value < amount)
                {
                    return IntType{};
                }

                return value - amount;
            }
            else
            {
                if ((amount > IntType{}) && (value < (std::numeric_limits<IntType>::lowest() + amount)))
                {
                    return std::numeric_limits<IntType>::lowest();
                }

                if ((amount < IntType{}) && (value > (std::numeric_limits<IntType>::max() + amount)))
                {
                    return std::numeric_limits<IntType>::max();
                }

                return value - amount;
            }
        }

        template <std::integral IntType>
        constexpr IntType SaturatingDistance(IntType minValue, IntType maxValue) noexcept
        {
            if (maxValue < minValue)
            {
                return IntType{};
            }

            if constexpr (std::is_unsigned_v<IntType>)
            {
                return maxValue - minValue;
            }
            else
            {
                if ((minValue < IntType{}) && (maxValue > (std::numeric_limits<IntType>::max() + minValue)))
                {
                    return std::numeric_limits<IntType>::max();
                }

                return maxValue - minValue;
            }
        }
    }

    template <std::integral T>
    class TIntPoint
    {
    public:
        using IntType = T;

        constexpr TIntPoint() noexcept = default;
        constexpr TIntPoint(T x, T y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }

        constexpr TIntPoint operator+(const TIntPoint& other) const noexcept
        {
            return TIntPoint(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr TIntPoint operator-(const TIntPoint& other) const noexcept
        {
            return TIntPoint(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr TIntPoint operator*(T scalar) const noexcept
        {
            return TIntPoint(m_X * scalar, m_Y * scalar);
        }

        constexpr TIntPoint operator-() const noexcept
        {
            return TIntPoint(-m_X, -m_Y);
        }

        constexpr T Dot(const TIntPoint& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr TIntPoint Clamp(const TIntPoint& minValue, const TIntPoint& maxValue) const noexcept
        {
            return TIntPoint(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)));
        }

        static constexpr TIntPoint Zero() noexcept
        {
            return TIntPoint(T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
    };

    template <std::integral T>
    class TIntVector2
    {
    public:
        using IntType = T;

        constexpr TIntVector2() noexcept = default;
        constexpr TIntVector2(T x, T y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }

        constexpr TIntVector2 operator+(const TIntVector2& other) const noexcept
        {
            return TIntVector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr TIntVector2 operator-(const TIntVector2& other) const noexcept
        {
            return TIntVector2(m_X - other.m_X, m_Y - other.m_Y);
        }

        constexpr TIntVector2 operator*(T scalar) const noexcept
        {
            return TIntVector2(m_X * scalar, m_Y * scalar);
        }

        constexpr TIntVector2 operator-() const noexcept
        {
            return TIntVector2(-m_X, -m_Y);
        }

        constexpr T Dot(const TIntVector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

        constexpr TIntVector2 Clamp(const TIntVector2& minValue, const TIntVector2& maxValue) const noexcept
        {
            return TIntVector2(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)));
        }

        static constexpr TIntVector2 Zero() noexcept
        {
            return TIntVector2(T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
    };

    template <std::integral T>
    class TIntVector3
    {
    public:
        using IntType = T;

        constexpr TIntVector3() noexcept = default;
        constexpr TIntVector3(T x, T y, T z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }
        constexpr T Z() const noexcept { return m_Z; }

        constexpr TIntVector3 operator+(const TIntVector3& other) const noexcept
        {
            return TIntVector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr TIntVector3 operator-(const TIntVector3& other) const noexcept
        {
            return TIntVector3(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z);
        }

        constexpr TIntVector3 operator*(T scalar) const noexcept
        {
            return TIntVector3(m_X * scalar, m_Y * scalar, m_Z * scalar);
        }

        constexpr TIntVector3 operator-() const noexcept
        {
            return TIntVector3(-m_X, -m_Y, -m_Z);
        }

        constexpr T Dot(const TIntVector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

        constexpr TIntVector3 Cross(const TIntVector3& other) const noexcept
        {
            return TIntVector3(
                (m_Y * other.m_Z) - (m_Z * other.m_Y),
                (m_Z * other.m_X) - (m_X * other.m_Z),
                (m_X * other.m_Y) - (m_Y * other.m_X));
        }

        constexpr TIntVector3 Clamp(const TIntVector3& minValue, const TIntVector3& maxValue) const noexcept
        {
            return TIntVector3(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)),
                Ant::Math::Clamp(m_Z, Ant::Math::Min(minValue.m_Z, maxValue.m_Z), Ant::Math::Max(minValue.m_Z, maxValue.m_Z)));
        }

        static constexpr TIntVector3 Zero() noexcept
        {
            return TIntVector3(T{}, T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
        T m_Z = T{};
    };

    template <std::integral T>
    class TIntVector4
    {
    public:
        using IntType = T;

        constexpr TIntVector4() noexcept = default;
        constexpr TIntVector4(T x, T y, T z, T w) noexcept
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

        constexpr TIntVector4 operator+(const TIntVector4& other) const noexcept
        {
            return TIntVector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr TIntVector4 operator-(const TIntVector4& other) const noexcept
        {
            return TIntVector4(m_X - other.m_X, m_Y - other.m_Y, m_Z - other.m_Z, m_W - other.m_W);
        }

        constexpr TIntVector4 operator*(T scalar) const noexcept
        {
            return TIntVector4(m_X * scalar, m_Y * scalar, m_Z * scalar, m_W * scalar);
        }

        constexpr TIntVector4 operator-() const noexcept
        {
            return TIntVector4(-m_X, -m_Y, -m_Z, -m_W);
        }

        constexpr T Dot(const TIntVector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr TIntVector4 Clamp(const TIntVector4& minValue, const TIntVector4& maxValue) const noexcept
        {
            return TIntVector4(
                Ant::Math::Clamp(m_X, Ant::Math::Min(minValue.m_X, maxValue.m_X), Ant::Math::Max(minValue.m_X, maxValue.m_X)),
                Ant::Math::Clamp(m_Y, Ant::Math::Min(minValue.m_Y, maxValue.m_Y), Ant::Math::Max(minValue.m_Y, maxValue.m_Y)),
                Ant::Math::Clamp(m_Z, Ant::Math::Min(minValue.m_Z, maxValue.m_Z), Ant::Math::Max(minValue.m_Z, maxValue.m_Z)),
                Ant::Math::Clamp(m_W, Ant::Math::Min(minValue.m_W, maxValue.m_W), Ant::Math::Max(minValue.m_W, maxValue.m_W)));
        }

        static constexpr TIntVector4 Zero() noexcept
        {
            return TIntVector4(T{}, T{}, T{}, T{});
        }

    private:
        T m_X = T{};
        T m_Y = T{};
        T m_Z = T{};
        T m_W = T{};
    };

    template <std::integral T>
    class TIntRect
    {
    public:
        using IntType = T;
        using PointType = TIntPoint<T>;

        constexpr TIntRect() noexcept = default;

        constexpr TIntRect(const PointType& first, const PointType& second) noexcept
            : m_Min(Ant::Math::Min(first.X(), second.X()), Ant::Math::Min(first.Y(), second.Y()))
            , m_Max(Ant::Math::Max(first.X(), second.X()), Ant::Math::Max(first.Y(), second.Y()))
            , m_IsEmpty(false)
        {
        }

        static constexpr TIntRect Empty() noexcept
        {
            return TIntRect();
        }

        constexpr bool IsEmpty() const noexcept
        {
            return m_IsEmpty;
        }

        constexpr const PointType& Min() const noexcept { return m_Min; }
        constexpr const PointType& Max() const noexcept { return m_Max; }

        constexpr T Width() const noexcept
        {
            return m_IsEmpty ? T{} : Detail::SaturatingDistance(m_Min.X(), m_Max.X());
        }

        constexpr T Height() const noexcept
        {
            return m_IsEmpty ? T{} : Detail::SaturatingDistance(m_Min.Y(), m_Max.Y());
        }

        constexpr PointType Size() const noexcept
        {
            return PointType(Width(), Height());
        }

        constexpr bool Contains(const PointType& point) const noexcept
        {
            return !m_IsEmpty
                && point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y();
        }

        constexpr bool Contains(const TIntRect& other) const noexcept
        {
            return other.m_IsEmpty || (!m_IsEmpty && Contains(other.m_Min) && Contains(other.m_Max));
        }

        constexpr bool Intersects(const TIntRect& other) const noexcept
        {
            return !m_IsEmpty && !other.m_IsEmpty
                && m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y();
        }

        constexpr TIntRect Intersected(const TIntRect& other) const noexcept
        {
            if (!Intersects(other))
            {
                return Empty();
            }

            return FromOrdered(
                PointType(Ant::Math::Max(m_Min.X(), other.m_Min.X()), Ant::Math::Max(m_Min.Y(), other.m_Min.Y())),
                PointType(Ant::Math::Min(m_Max.X(), other.m_Max.X()), Ant::Math::Min(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr TIntRect Unioned(const TIntRect& other) const noexcept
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
                PointType(Ant::Math::Min(m_Min.X(), other.m_Min.X()), Ant::Math::Min(m_Min.Y(), other.m_Min.Y())),
                PointType(Ant::Math::Max(m_Max.X(), other.m_Max.X()), Ant::Math::Max(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr TIntRect Expanded(T amount) const noexcept
        {
            if (m_IsEmpty)
            {
                return Empty();
            }

            return FromOrdered(
                PointType(Detail::SaturatingSubtract(m_Min.X(), amount), Detail::SaturatingSubtract(m_Min.Y(), amount)),
                PointType(Detail::SaturatingAdd(m_Max.X(), amount), Detail::SaturatingAdd(m_Max.Y(), amount)));
        }

    private:
        static constexpr TIntRect FromOrdered(const PointType& min, const PointType& max) noexcept
        {
            if (max.X() < min.X() || max.Y() < min.Y())
            {
                return Empty();
            }

            TIntRect rect;
            rect.m_Min = min;
            rect.m_Max = max;
            rect.m_IsEmpty = false;
            return rect;
        }

        PointType m_Min = PointType::Zero();
        PointType m_Max = PointType::Zero();
        bool m_IsEmpty = true;
    };

    using Int32Point = TIntPoint<std::int32_t>;
    using Int64Point = TIntPoint<std::int64_t>;
    using Uint32Point = TIntPoint<std::uint32_t>;
    using Uint64Point = TIntPoint<std::uint64_t>;

    using Int32Vector2 = TIntVector2<std::int32_t>;
    using Int32Vector3 = TIntVector3<std::int32_t>;
    using Int32Vector4 = TIntVector4<std::int32_t>;
    using Int32Vector = Int32Vector3;
    using Int64Vector2 = TIntVector2<std::int64_t>;
    using Int64Vector3 = TIntVector3<std::int64_t>;
    using Int64Vector4 = TIntVector4<std::int64_t>;
    using Int64Vector = Int64Vector3;
    using Uint32Vector2 = TIntVector2<std::uint32_t>;
    using Uint32Vector3 = TIntVector3<std::uint32_t>;
    using Uint32Vector4 = TIntVector4<std::uint32_t>;
    using Uint32Vector = Uint32Vector3;
    using Uint64Vector2 = TIntVector2<std::uint64_t>;
    using Uint64Vector3 = TIntVector3<std::uint64_t>;
    using Uint64Vector4 = TIntVector4<std::uint64_t>;
    using Uint64Vector = Uint64Vector3;

    using Int32Rect = TIntRect<std::int32_t>;
    using Int64Rect = TIntRect<std::int64_t>;
    using Uint32Rect = TIntRect<std::uint32_t>;
    using Uint64Rect = TIntRect<std::uint64_t>;

    using IntPoint = Int32Point;
    using IntVector2 = Int32Vector2;
    using IntVector3 = Int32Vector3;
    using IntVector4 = Int32Vector4;
    using IntRect = Int32Rect;
}
