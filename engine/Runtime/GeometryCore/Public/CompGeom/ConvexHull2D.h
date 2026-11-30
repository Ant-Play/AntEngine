#pragma once

#include "Math/Vector.h"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace Ant::Math
{
    inline WorldReal Cross2D(const Vector2& origin, const Vector2& a, const Vector2& b) noexcept
    {
        const Vector2 oa = a - origin;
        const Vector2 ob = b - origin;
        return (oa.X() * ob.Y()) - (oa.Y() * ob.X());
    }

    inline WorldReal ComputeSignedArea2D(const std::vector<Vector2>& polygon) noexcept
    {
        if (polygon.size() < 3u)
        {
            return 0.0;
        }

        // Work relative to a vertex so translating a small polygon far from the
        // world origin does not cancel its area in the absolute-coordinate products.
        const Vector2& origin = polygon.front();
        WorldReal doubledArea = 0.0;
        for (std::size_t index = 1; index + 1 < polygon.size(); ++index)
        {
            doubledArea += Cross2D(origin, polygon[index], polygon[index + 1]);
        }

        return doubledArea * 0.5;
    }

    inline std::vector<Vector2> ComputeConvexHull2D(
        const std::vector<Vector2>& points,
        float tolerance = KindaSmallNumber)
    {
        if (points.size() <= 1u)
        {
            return points;
        }

        std::vector<Vector2> sorted = points;
        std::sort(sorted.begin(), sorted.end(), [](const Vector2& lhs, const Vector2& rhs) {
            if (lhs.X() == rhs.X())
            {
                return lhs.Y() < rhs.Y();
            }

            return lhs.X() < rhs.X();
        });

        std::vector<Vector2> uniquePoints;
        uniquePoints.reserve(sorted.size());
        for (const Vector2& point : sorted)
        {
            if (uniquePoints.empty() || !uniquePoints.back().IsNearlyEqual(point, tolerance))
            {
                uniquePoints.push_back(point);
            }
        }

        if (uniquePoints.size() <= 2u)
        {
            return uniquePoints;
        }

        auto addHullPoint = [tolerance](std::vector<Vector2>& hull, const Vector2& point) {
            while (hull.size() >= 2u)
            {
                const Vector2& previous = hull[hull.size() - 2u];
                const Vector2& current = hull[hull.size() - 1u];
                if (Cross2D(previous, current, point) > tolerance)
                {
                    break;
                }

                hull.pop_back();
            }

            hull.push_back(point);
        };

        std::vector<Vector2> lower;
        lower.reserve(uniquePoints.size());
        for (const Vector2& point : uniquePoints)
        {
            addHullPoint(lower, point);
        }

        std::vector<Vector2> upper;
        upper.reserve(uniquePoints.size());
        for (auto point = uniquePoints.rbegin(); point != uniquePoints.rend(); ++point)
        {
            addHullPoint(upper, *point);
        }

        lower.pop_back();
        upper.pop_back();
        lower.insert(lower.end(), upper.begin(), upper.end());
        return lower;
    }
}
