#pragma once

#include <Ant/Math/Interval.h>

#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <vector>

namespace Ant::Math
{
    template <typename T>
        requires std::is_arithmetic_v<T>
    class RangeSet
    {
    public:
        using IntervalType = Interval<T>;

        bool IsEmpty() const noexcept
        {
            return m_Intervals.empty();
        }

        std::size_t Count() const noexcept
        {
            return m_Intervals.size();
        }

        const std::vector<IntervalType>& Intervals() const noexcept
        {
            return m_Intervals;
        }

        bool Contains(T value) const noexcept
        {
            for (const IntervalType& interval : m_Intervals)
            {
                if (interval.Contains(value))
                {
                    return true;
                }
            }

            return false;
        }

        bool Contains(const IntervalType& interval) const noexcept
        {
            if (interval.IsEmpty())
            {
                return true;
            }

            for (const IntervalType& existing : m_Intervals)
            {
                if (ContainsInterval(existing, interval))
                {
                    return true;
                }
            }

            return false;
        }

        void Add(const IntervalType& interval)
        {
            if (interval.IsEmpty())
            {
                return;
            }

            m_Intervals.push_back(interval);
            Normalize();
        }

        void Remove(const IntervalType& interval)
        {
            if (interval.IsEmpty() || m_Intervals.empty())
            {
                return;
            }

            std::vector<IntervalType> result;
            for (const IntervalType& existing : m_Intervals)
            {
                std::vector<IntervalType> pieces = existing.Difference(interval);
                result.insert(result.end(), pieces.begin(), pieces.end());
            }

            m_Intervals = result;
        }

        void Intersect(const IntervalType& interval)
        {
            if (m_Intervals.empty())
            {
                return;
            }

            std::vector<IntervalType> result;
            for (const IntervalType& existing : m_Intervals)
            {
                IntervalType overlap = existing.Intersected(interval);
                if (!overlap.IsEmpty())
                {
                    result.push_back(overlap);
                }
            }

            m_Intervals = result;
        }

        void Intersect(const RangeSet& other)
        {
            if (m_Intervals.empty())
            {
                return;
            }

            std::vector<IntervalType> result;
            for (const IntervalType& existing : m_Intervals)
            {
                for (const IntervalType& otherInterval : other.m_Intervals)
                {
                    IntervalType overlap = existing.Intersected(otherInterval);
                    if (!overlap.IsEmpty())
                    {
                        result.push_back(overlap);
                    }
                }
            }

            m_Intervals = result;
            Normalize();
        }

    private:
        static bool ContainsInterval(const IntervalType& outer, const IntervalType& inner) noexcept
        {
            const bool minInside = (outer.Min() < inner.Min())
                || ((outer.Min() == inner.Min()) && (outer.IsMinInclusive() || !inner.IsMinInclusive()));
            const bool maxInside = (inner.Max() < outer.Max())
                || ((outer.Max() == inner.Max()) && (outer.IsMaxInclusive() || !inner.IsMaxInclusive()));
            return !outer.IsEmpty() && !inner.IsEmpty() && minInside && maxInside;
        }

        static bool StartsBefore(const IntervalType& a, const IntervalType& b) noexcept
        {
            if (a.Min() != b.Min())
            {
                return a.Min() < b.Min();
            }

            if (a.IsMinInclusive() != b.IsMinInclusive())
            {
                return a.IsMinInclusive();
            }

            if (a.Max() != b.Max())
            {
                return a.Max() < b.Max();
            }

            return a.IsMaxInclusive() && !b.IsMaxInclusive();
        }

        static bool CanMerge(const IntervalType& a, const IntervalType& b) noexcept
        {
            if (a.Intersects(b))
            {
                return true;
            }

            return (a.Max() == b.Min()) && (a.IsMaxInclusive() || b.IsMinInclusive());
        }

        void Normalize()
        {
            std::sort(m_Intervals.begin(), m_Intervals.end(), StartsBefore);

            std::vector<IntervalType> normalized;
            for (const IntervalType& interval : m_Intervals)
            {
                if (interval.IsEmpty())
                {
                    continue;
                }

                if (!normalized.empty() && CanMerge(normalized.back(), interval))
                {
                    normalized.back() = normalized.back().Hull(interval);
                }
                else
                {
                    normalized.push_back(interval);
                }
            }

            m_Intervals = normalized;
        }

        std::vector<IntervalType> m_Intervals;
    };

    using FloatRangeSet = RangeSet<float>;
    using IntRangeSet = RangeSet<int>;
}
