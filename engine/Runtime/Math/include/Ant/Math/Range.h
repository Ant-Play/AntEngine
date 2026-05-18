#pragma once

#include <Ant/Math/MathCommon.h>

#include <cstdint>
#include <limits>
#include <type_traits>

namespace Ant::Math
{
    template <typename T>
        requires std::is_arithmetic_v<T>
    class Range
    {
    public:
        using SizeType = std::conditional_t<std::is_integral_v<T>, std::uint64_t, T>;

        constexpr Range() noexcept = default;

        constexpr Range(T firstInclusive, T secondInclusive) noexcept
        {
            if (!IsValidEndpoint(firstInclusive) || !IsValidEndpoint(secondInclusive))
            {
                return;
            }

            m_Min = Ant::Math::Min(firstInclusive, secondInclusive);
            m_Max = Ant::Math::Max(firstInclusive, secondInclusive);
            m_IsEmpty = false;
        }

        static constexpr Range Empty() noexcept
        {
            return Range();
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

        constexpr SizeType Size() const noexcept
        {
            if (m_IsEmpty)
            {
                return SizeType{};
            }

            if constexpr (std::is_integral_v<T>)
            {
                if constexpr (std::is_signed_v<T>)
                {
                    if (m_Max < T{})
                    {
                        return static_cast<SizeType>(m_Max - m_Min);
                    }

                    if (m_Min < T{})
                    {
                        const SizeType belowZero = static_cast<SizeType>(-(m_Min + 1)) + 1u;
                        return belowZero + static_cast<SizeType>(m_Max);
                    }
                }

                return static_cast<SizeType>(m_Max - m_Min);
            }
            else
            {
                return static_cast<SizeType>(m_Max - m_Min);
            }
        }

        constexpr bool Contains(T value) const noexcept
        {
            return !m_IsEmpty && !(value < m_Min) && !(m_Max < value);
        }

        constexpr bool Contains(const Range& other) const noexcept
        {
            return other.m_IsEmpty || (!m_IsEmpty && Contains(other.m_Min) && Contains(other.m_Max));
        }

        constexpr bool Overlaps(const Range& other) const noexcept
        {
            return !m_IsEmpty && !other.m_IsEmpty && !(m_Max < other.m_Min) && !(other.m_Max < m_Min);
        }

        constexpr T ClampValue(T value) const noexcept
        {
            return m_IsEmpty ? value : Ant::Math::Clamp(value, m_Min, m_Max);
        }

        constexpr Range Expanded(T amount) const noexcept
        {
            if (m_IsEmpty)
            {
                return Empty();
            }

            if constexpr (std::is_integral_v<T>)
            {
                return FromOrdered(SaturatingSubtract(m_Min, amount), SaturatingAdd(m_Max, amount));
            }
            else
            {
                return FromOrdered(static_cast<T>(m_Min - amount), static_cast<T>(m_Max + amount));
            }
        }

        constexpr Range Intersected(const Range& other) const noexcept
        {
            if (!Overlaps(other))
            {
                return Empty();
            }

            return FromOrdered(Ant::Math::Max(m_Min, other.m_Min), Ant::Math::Min(m_Max, other.m_Max));
        }

        constexpr Range Unioned(const Range& other) const noexcept
        {
            if (m_IsEmpty)
            {
                return other;
            }

            if (other.m_IsEmpty)
            {
                return *this;
            }

            return Range(Ant::Math::Min(m_Min, other.m_Min), Ant::Math::Max(m_Max, other.m_Max));
        }

    private:
        static constexpr Range FromOrdered(T minInclusive, T maxInclusive) noexcept
        {
            if (!IsValidEndpoint(minInclusive) || !IsValidEndpoint(maxInclusive) || (maxInclusive < minInclusive))
            {
                return Empty();
            }

            Range range;
            range.m_Min = minInclusive;
            range.m_Max = maxInclusive;
            range.m_IsEmpty = false;
            return range;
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

        static constexpr T SaturatingAdd(T value, T amount) noexcept
        {
            if constexpr (std::is_unsigned_v<T>)
            {
                const T maxValue = std::numeric_limits<T>::max();
                return (amount > static_cast<T>(maxValue - value)) ? maxValue : static_cast<T>(value + amount);
            }
            else
            {
                const T maxValue = std::numeric_limits<T>::max();
                const T minValue = std::numeric_limits<T>::lowest();

                if ((amount > T{}) && (value > static_cast<T>(maxValue - amount)))
                {
                    return maxValue;
                }

                if (amount < T{})
                {
                    if (amount == minValue)
                    {
                        return (value < T{}) ? minValue : static_cast<T>(value + amount);
                    }

                    if (value < static_cast<T>(minValue - amount))
                    {
                        return minValue;
                    }
                }

                return static_cast<T>(value + amount);
            }
        }

        static constexpr T SaturatingSubtract(T value, T amount) noexcept
        {
            if constexpr (std::is_unsigned_v<T>)
            {
                return (value < amount) ? T{} : static_cast<T>(value - amount);
            }
            else
            {
                const T maxValue = std::numeric_limits<T>::max();
                const T minValue = std::numeric_limits<T>::lowest();

                if ((amount > T{}) && (value < static_cast<T>(minValue + amount)))
                {
                    return minValue;
                }

                if (amount < T{})
                {
                    if (amount == minValue)
                    {
                        return (value >= T{}) ? maxValue : static_cast<T>(value - amount);
                    }

                    if (value > static_cast<T>(maxValue + amount))
                    {
                        return maxValue;
                    }
                }

                return static_cast<T>(value - amount);
            }
        }

        T m_Min{};
        T m_Max{};
        bool m_IsEmpty = true;
    };

    using FloatRange = Range<float>;
    using IntRange = Range<int>;
}
