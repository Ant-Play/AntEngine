#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace Ant::Math
{
    enum class InterpCurveMode
    {
        Constant,
        Linear,
        Cubic,
        EaseIn,
        EaseOut,
        EaseInOut
    };

    namespace CurveDetail
    {
        constexpr float EaseAlpha(float alpha, InterpCurveMode mode) noexcept
        {
            const float clampedAlpha = Ant::Math::Clamp(alpha, 0.0f, 1.0f);
            switch (mode)
            {
            case InterpCurveMode::EaseIn:
                return clampedAlpha * clampedAlpha;
            case InterpCurveMode::EaseOut:
            {
                const float inverseAlpha = 1.0f - clampedAlpha;
                return 1.0f - (inverseAlpha * inverseAlpha);
            }
            case InterpCurveMode::EaseInOut:
                return (clampedAlpha * clampedAlpha) * (3.0f - (2.0f * clampedAlpha));
            default:
                return clampedAlpha;
            }
        }

        template <typename ValueT>
        constexpr ValueT LerpValue(const ValueT& a, const ValueT& b, float alpha) noexcept
        {
            return a + ((b - a) * alpha);
        }

        template <typename ValueT>
        constexpr ValueT CubicInterp(
            const ValueT& p0,
            const ValueT& t0,
            const ValueT& p1,
            const ValueT& t1,
            float alpha) noexcept
        {
            const float alpha2 = alpha * alpha;
            const float alpha3 = alpha2 * alpha;
            const float h00 = (2.0f * alpha3) - (3.0f * alpha2) + 1.0f;
            const float h10 = alpha3 - (2.0f * alpha2) + alpha;
            const float h01 = (-2.0f * alpha3) + (3.0f * alpha2);
            const float h11 = alpha3 - alpha2;
            return (p0 * h00) + (t0 * h10) + (p1 * h01) + (t1 * h11);
        }
    }

    template <typename ValueT>
    struct InterpCurvePoint
    {
        float InVal = 0.0f;
        ValueT OutVal{};
        ValueT ArriveTangent{};
        ValueT LeaveTangent{};
        InterpCurveMode Mode = InterpCurveMode::Linear;
    };

    template <typename ValueT>
    class InterpCurve
    {
    public:
        using Point = InterpCurvePoint<ValueT>;

        std::size_t Num() const noexcept { return m_Points.size(); }
        bool IsEmpty() const noexcept { return m_Points.empty(); }
        const std::vector<Point>& Points() const noexcept { return m_Points; }

        void Reset()
        {
            m_Points.clear();
        }

        std::size_t AddPoint(float inVal, const ValueT& outVal, InterpCurveMode mode = InterpCurveMode::Linear)
        {
            m_Points.push_back(Point{ inVal, outVal, ValueT{}, ValueT{}, mode });
            SortPoints();
            return FindPointIndex(inVal);
        }

        ValueT Evaluate(float inVal, const ValueT& defaultValue = ValueT{}) const noexcept
        {
            if (m_Points.empty())
            {
                return defaultValue;
            }

            if (m_Points.size() == 1 || inVal <= m_Points.front().InVal)
            {
                return m_Points.front().OutVal;
            }

            if (inVal >= m_Points.back().InVal)
            {
                return m_Points.back().OutVal;
            }

            const std::size_t segmentIndex = FindSegmentIndex(inVal);
            const Point& start = m_Points[segmentIndex];
            const Point& end = m_Points[segmentIndex + 1];
            const float segmentLength = end.InVal - start.InVal;
            if (Ant::Math::IsNearlyZero(segmentLength, SmallNumber))
            {
                return start.OutVal;
            }

            const float alpha = Ant::Math::Clamp((inVal - start.InVal) / segmentLength, 0.0f, 1.0f);
            switch (start.Mode)
            {
            case InterpCurveMode::Constant:
                return start.OutVal;
            case InterpCurveMode::Cubic:
                return CurveDetail::CubicInterp(
                    start.OutVal,
                    start.LeaveTangent * segmentLength,
                    end.OutVal,
                    end.ArriveTangent * segmentLength,
                    alpha);
            case InterpCurveMode::EaseIn:
            case InterpCurveMode::EaseOut:
            case InterpCurveMode::EaseInOut:
                return CurveDetail::LerpValue(start.OutVal, end.OutVal, CurveDetail::EaseAlpha(alpha, start.Mode));
            case InterpCurveMode::Linear:
            default:
                return CurveDetail::LerpValue(start.OutVal, end.OutVal, alpha);
            }
        }

        void AutoSetTangents(float tension = 0.0f) noexcept
        {
            if (m_Points.empty())
            {
                return;
            }

            const float tangentScale = 1.0f - Ant::Math::Clamp(tension, 0.0f, 1.0f);
            if (m_Points.size() == 1)
            {
                m_Points.front().ArriveTangent = ValueT{};
                m_Points.front().LeaveTangent = ValueT{};
                return;
            }

            for (std::size_t index = 0; index < m_Points.size(); ++index)
            {
                ValueT tangent{};
                if (index == 0)
                {
                    tangent = ComputeSlope(m_Points[index], m_Points[index + 1]) * tangentScale;
                }
                else if (index + 1 == m_Points.size())
                {
                    tangent = ComputeSlope(m_Points[index - 1], m_Points[index]) * tangentScale;
                }
                else
                {
                    const float delta = m_Points[index + 1].InVal - m_Points[index - 1].InVal;
                    if (!Ant::Math::IsNearlyZero(delta, SmallNumber))
                    {
                        tangent = ((m_Points[index + 1].OutVal - m_Points[index - 1].OutVal) / delta) * tangentScale;
                    }
                }

                m_Points[index].ArriveTangent = tangent;
                m_Points[index].LeaveTangent = tangent;
            }
        }

    private:
        static ValueT ComputeSlope(const Point& start, const Point& end) noexcept
        {
            const float delta = end.InVal - start.InVal;
            if (Ant::Math::IsNearlyZero(delta, SmallNumber))
            {
                return ValueT{};
            }

            return (end.OutVal - start.OutVal) / delta;
        }

        void SortPoints()
        {
            std::sort(
                m_Points.begin(),
                m_Points.end(),
                [](const Point& a, const Point& b)
                {
                    return a.InVal < b.InVal;
                });
        }

        std::size_t FindPointIndex(float inVal) const noexcept
        {
            for (std::size_t index = 0; index < m_Points.size(); ++index)
            {
                if (Ant::Math::IsNearlyEqual(m_Points[index].InVal, inVal, SmallNumber))
                {
                    return index;
                }
            }

            return m_Points.empty() ? 0 : (m_Points.size() - 1);
        }

        std::size_t FindSegmentIndex(float inVal) const noexcept
        {
            for (std::size_t index = 0; index + 1 < m_Points.size(); ++index)
            {
                if (inVal >= m_Points[index].InVal && inVal <= m_Points[index + 1].InVal)
                {
                    return index;
                }
            }

            return m_Points.size() - 2;
        }

        std::vector<Point> m_Points;
    };

    using FloatInterpCurve = InterpCurve<float>;
    using VectorInterpCurve = InterpCurve<Vector3>;
}
