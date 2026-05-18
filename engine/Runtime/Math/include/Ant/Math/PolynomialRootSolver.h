#pragma once

#include <Ant/Math/MathCommon.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Ant::Math
{
    namespace Detail
    {
        inline float PositiveTolerance(float tolerance) noexcept
        {
            return tolerance > 0.0f ? tolerance : SmallNumber;
        }

        inline void SortAndCollapseRoots(std::vector<float>& roots, float tolerance)
        {
            const float uniqueTolerance = PositiveTolerance(tolerance);

            std::sort(roots.begin(), roots.end());

            auto newEnd = std::unique(
                roots.begin(),
                roots.end(),
                [uniqueTolerance](float lhs, float rhs)
                {
                    return IsNearlyEqual(lhs, rhs, uniqueTolerance);
                });
            roots.erase(newEnd, roots.end());
        }

        inline void AppendIfFinite(std::vector<float>& roots, double value)
        {
            if (std::isfinite(value))
            {
                roots.push_back(static_cast<float>(value));
            }
        }
    }

    inline std::vector<float> SolveLinear(float a, float b, float tolerance = SmallNumber)
    {
        if (IsNearlyZero(a, Detail::PositiveTolerance(tolerance)))
        {
            return {};
        }

        return { -b / a };
    }

    inline std::vector<float> SolveQuadratic(float a, float b, float c, float tolerance = SmallNumber)
    {
        const float effectiveTolerance = Detail::PositiveTolerance(tolerance);
        if (IsNearlyZero(a, effectiveTolerance))
        {
            return SolveLinear(b, c, effectiveTolerance);
        }

        const double da = static_cast<double>(a);
        const double db = static_cast<double>(b);
        const double dc = static_cast<double>(c);
        const double discriminant = (db * db) - (4.0 * da * dc);

        if (discriminant < 0.0)
        {
            return {};
        }

        std::vector<float> roots;
        if (discriminant == 0.0)
        {
            Detail::AppendIfFinite(roots, -db / (2.0 * da));
        }
        else
        {
            const double sqrtDiscriminant = std::sqrt(discriminant);
            Detail::AppendIfFinite(roots, (-db - sqrtDiscriminant) / (2.0 * da));
            Detail::AppendIfFinite(roots, (-db + sqrtDiscriminant) / (2.0 * da));
        }

        Detail::SortAndCollapseRoots(roots, effectiveTolerance);
        return roots;
    }

    inline std::vector<float> SolveCubic(float a, float b, float c, float d, float tolerance = SmallNumber)
    {
        const float effectiveTolerance = Detail::PositiveTolerance(tolerance);
        if (IsNearlyZero(a, effectiveTolerance))
        {
            return SolveQuadratic(b, c, d, effectiveTolerance);
        }

        const double da = static_cast<double>(a);
        const double normalizedB = static_cast<double>(b) / da;
        const double normalizedC = static_cast<double>(c) / da;
        const double normalizedD = static_cast<double>(d) / da;

        const double thirdB = normalizedB / 3.0;
        const double p = normalizedC - ((normalizedB * normalizedB) / 3.0);
        const double q = ((2.0 * normalizedB * normalizedB * normalizedB) / 27.0)
            - ((normalizedB * normalizedC) / 3.0)
            + normalizedD;
        const double halfQ = q * 0.5;
        const double thirdP = p / 3.0;
        const double discriminant = (halfQ * halfQ) + (thirdP * thirdP * thirdP);

        std::vector<float> roots;
        if (discriminant > 0.0)
        {
            const double sqrtDiscriminant = std::sqrt(discriminant);
            const double u = std::cbrt(-halfQ + sqrtDiscriminant);
            const double v = std::cbrt(-halfQ - sqrtDiscriminant);
            Detail::AppendIfFinite(roots, u + v - thirdB);
        }
        else if (discriminant == 0.0)
        {
            const double u = std::cbrt(-halfQ);
            Detail::AppendIfFinite(roots, (2.0 * u) - thirdB);
            Detail::AppendIfFinite(roots, -u - thirdB);
        }
        else
        {
            const double radius = 2.0 * std::sqrt(-thirdP);
            const double angleDenominator = std::sqrt(-(thirdP * thirdP * thirdP));
            const double angleInput = Clamp(-halfQ / angleDenominator, -1.0, 1.0);
            const double angle = std::acos(angleInput) / 3.0;
            const double twoPi = static_cast<double>(TwoPi);

            Detail::AppendIfFinite(roots, (radius * std::cos(angle)) - thirdB);
            Detail::AppendIfFinite(roots, (radius * std::cos(angle + (twoPi / 3.0))) - thirdB);
            Detail::AppendIfFinite(roots, (radius * std::cos(angle + ((2.0 * twoPi) / 3.0))) - thirdB);
        }

        Detail::SortAndCollapseRoots(roots, effectiveTolerance);
        return roots;
    }
}
