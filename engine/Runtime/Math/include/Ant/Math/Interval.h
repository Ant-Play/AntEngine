#pragma once

#include <Ant/Math/MathCommon.h>

#include <type_traits>
#include <vector>

namespace Ant::Math
{
    template <typename T>
        requires std::is_arithmetic_v<T>
    class Interval
    {
    public:
        constexpr Interval() noexcept = default;

        static constexpr Interval Empty() noexcept
        {
            return Interval();
        }

        static constexpr Interval Closed(T minValue, T maxValue) noexcept
        {
            return FromOrdered(minValue, maxValue, true, true);
        }

        static constexpr Interval Open(T minValue, T maxValue) noexcept
        {
            return FromOrdered(minValue, maxValue, false, false);
        }

        static constexpr Interval LeftOpen(T minValue, T maxValue) noexcept
        {
            return FromOrdered(minValue, maxValue, false, true);
        }

        static constexpr Interval RightOpen(T minValue, T maxValue) noexcept
        {
            return FromOrdered(minValue, maxValue, true, false);
        }

        constexpr bool IsEmpty() const noexcept
        {
            return m_IsEmpty;
        }

        constexpr T Min() const noexcept
        {
            return m_Min;
        }

        constexpr T Max() const noexcept
        {
            return m_Max;
        }

        constexpr bool IsMinInclusive() const noexcept
        {
            return !m_IsEmpty && m_IsMinInclusive;
        }

        constexpr bool IsMaxInclusive() const noexcept
        {
            return !m_IsEmpty && m_IsMaxInclusive;
        }

        constexpr bool Contains(T value) const noexcept
        {
            if (m_IsEmpty || !IsValidEndpoint(value))
            {
                return false;
            }

            const bool aboveMin = (m_Min < value) || ((value == m_Min) && m_IsMinInclusive);
            const bool belowMax = (value < m_Max) || ((value == m_Max) && m_IsMaxInclusive);
            return aboveMin && belowMax;
        }

        constexpr bool Intersects(const Interval& other) const noexcept
        {
            return !Intersected(other).IsEmpty();
        }

        constexpr Interval Intersected(const Interval& other) const noexcept
        {
            if (m_IsEmpty || other.m_IsEmpty)
            {
                return Empty();
            }

            const T minValue = Ant::Math::Max(m_Min, other.m_Min);
            const T maxValue = Ant::Math::Min(m_Max, other.m_Max);
            const bool minInclusive = EndpointMinInclusiveAt(minValue, other);
            const bool maxInclusive = EndpointMaxInclusiveAt(maxValue, other);
            return FromOrdered(minValue, maxValue, minInclusive, maxInclusive);
        }

        constexpr Interval Hull(const Interval& other) const noexcept
        {
            if (m_IsEmpty)
            {
                return other;
            }

            if (other.m_IsEmpty)
            {
                return *this;
            }

            T minValue = m_Min;
            bool minInclusive = m_IsMinInclusive;
            if ((other.m_Min < m_Min) || ((other.m_Min == m_Min) && other.m_IsMinInclusive))
            {
                minValue = other.m_Min;
                minInclusive = (other.m_Min == m_Min) ? (m_IsMinInclusive || other.m_IsMinInclusive) : other.m_IsMinInclusive;
            }

            T maxValue = m_Max;
            bool maxInclusive = m_IsMaxInclusive;
            if ((m_Max < other.m_Max) || ((other.m_Max == m_Max) && other.m_IsMaxInclusive))
            {
                maxValue = other.m_Max;
                maxInclusive = (other.m_Max == m_Max) ? (m_IsMaxInclusive || other.m_IsMaxInclusive) : other.m_IsMaxInclusive;
            }

            return FromOrdered(minValue, maxValue, minInclusive, maxInclusive);
        }

        std::vector<Interval> Difference(const Interval& other) const
        {
            std::vector<Interval> result;
            if (m_IsEmpty)
            {
                return result;
            }

            const Interval overlap = Intersected(other);
            if (overlap.IsEmpty())
            {
                result.push_back(*this);
                return result;
            }

            const Interval left = FromOrdered(m_Min, overlap.m_Min, m_IsMinInclusive, !overlap.m_IsMinInclusive);
            if (!left.IsEmpty())
            {
                result.push_back(left);
            }

            const Interval right = FromOrdered(overlap.m_Max, m_Max, !overlap.m_IsMaxInclusive, m_IsMaxInclusive);
            if (!right.IsEmpty())
            {
                result.push_back(right);
            }

            return result;
        }

    private:
        static constexpr Interval FromOrdered(T minValue, T maxValue, bool minInclusive, bool maxInclusive) noexcept
        {
            if (!IsValidEndpoint(minValue) || !IsValidEndpoint(maxValue) || (maxValue < minValue))
            {
                return Empty();
            }

            if ((minValue == maxValue) && !(minInclusive && maxInclusive))
            {
                return Empty();
            }

            Interval interval;
            interval.m_Min = minValue;
            interval.m_Max = maxValue;
            interval.m_IsMinInclusive = minInclusive;
            interval.m_IsMaxInclusive = maxInclusive;
            interval.m_IsEmpty = false;
            return interval;
        }

        static constexpr bool IsValidEndpoint(T value) noexcept
        {
            if constexpr (std::is_floating_point_v<T>)
            {
                return value == value;
            }
            else
            {
                return true;
            }
        }

        constexpr bool EndpointMinInclusiveAt(T value, const Interval& other) const noexcept
        {
            bool inclusive = true;
            if (value == m_Min)
            {
                inclusive = inclusive && m_IsMinInclusive;
            }

            if (value == other.m_Min)
            {
                inclusive = inclusive && other.m_IsMinInclusive;
            }

            return inclusive;
        }

        constexpr bool EndpointMaxInclusiveAt(T value, const Interval& other) const noexcept
        {
            bool inclusive = true;
            if (value == m_Max)
            {
                inclusive = inclusive && m_IsMaxInclusive;
            }

            if (value == other.m_Max)
            {
                inclusive = inclusive && other.m_IsMaxInclusive;
            }

            return inclusive;
        }

        T m_Min{};
        T m_Max{};
        bool m_IsMinInclusive = false;
        bool m_IsMaxInclusive = false;
        bool m_IsEmpty = true;
    };

    using FloatInterval = Interval<float>;
    using IntInterval = Interval<int>;
}
