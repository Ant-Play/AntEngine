#pragma once

#include <Ant/Math/ExactPredicates.h>
#include <Ant/Math/IndexTypes.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Ant::Math
{
    template <SupportedReal T>
    class TConvexHull3
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;

        bool Solve(const std::vector<VectorType>& points)
        {
            m_Triangles.clear();
            m_NumHullPoints = 0;
            if (points.size() < 4u)
            {
                return false;
            }

            const T tolerance = RealTraits<T>::KindaSmallNumber;
            for (std::size_t i = 0; i < points.size(); ++i)
            {
                for (std::size_t j = i + 1u; j < points.size(); ++j)
                {
                    for (std::size_t k = j + 1u; k < points.size(); ++k)
                    {
                        const VectorType normal = (points[j] - points[i]).Cross(points[k] - points[i]);
                        if (normal.LengthSquared() <= tolerance)
                        {
                            continue;
                        }

                        bool hasPositive = false;
                        bool hasNegative = false;
                        for (std::size_t pointIndex = 0; pointIndex < points.size(); ++pointIndex)
                        {
                            if (pointIndex == i || pointIndex == j || pointIndex == k)
                            {
                                continue;
                            }

                            const T signedDistance = normal.Dot(points[pointIndex] - points[i]);
                            hasPositive = hasPositive || signedDistance > tolerance;
                            hasNegative = hasNegative || signedDistance < -tolerance;
                            if (hasPositive && hasNegative)
                            {
                                break;
                            }
                        }

                        if (hasPositive && hasNegative)
                        {
                            continue;
                        }

                        FIndex3i face(
                            static_cast<int>(i),
                            hasPositive ? static_cast<int>(k) : static_cast<int>(j),
                            hasPositive ? static_cast<int>(j) : static_cast<int>(k));
                        AddUniqueFace(face);
                    }
                }
            }

            std::vector<int> uniquePoints;
            for (const FIndex3i& triangle : m_Triangles)
            {
                AddUniqueIndex(uniquePoints, triangle.A);
                AddUniqueIndex(uniquePoints, triangle.B);
                AddUniqueIndex(uniquePoints, triangle.C);
            }

            m_NumHullPoints = static_cast<int>(uniquePoints.size());
            return !m_Triangles.empty() && m_NumHullPoints >= 4;
        }

        const std::vector<FIndex3i>& GetTriangles() const noexcept
        {
            return m_Triangles;
        }

        int GetNumHullPoints() const noexcept
        {
            return m_NumHullPoints;
        }

        static double ComputeVolume(const std::vector<VectorType>& points)
        {
            TConvexHull3 hull;
            if (!hull.Solve(points))
            {
                return 0.0;
            }

            long double volume = 0.0L;
            for (const FIndex3i& triangle : hull.GetTriangles())
            {
                const VectorType& a = points[static_cast<std::size_t>(triangle.A)];
                const VectorType& b = points[static_cast<std::size_t>(triangle.B)];
                const VectorType& c = points[static_cast<std::size_t>(triangle.C)];
                volume += static_cast<long double>(a.Dot(b.Cross(c))) / 6.0L;
            }

            return static_cast<double>(std::abs(volume));
        }

    private:
        static void AddUniqueIndex(std::vector<int>& indices, int value)
        {
            if (std::find(indices.begin(), indices.end(), value) == indices.end())
            {
                indices.push_back(value);
            }
        }

        void AddUniqueFace(const FIndex3i& face)
        {
            for (const FIndex3i& existing : m_Triangles)
            {
                const bool same =
                    Contains(existing, face.A)
                    && Contains(existing, face.B)
                    && Contains(existing, face.C);
                if (same)
                {
                    return;
                }
            }

            m_Triangles.push_back(face);
        }

        static constexpr bool Contains(const FIndex3i& face, int value) noexcept
        {
            return face.A == value || face.B == value || face.C == value;
        }

        std::vector<FIndex3i> m_Triangles;
        int m_NumHullPoints = 0;
    };

    using ConvexHull3 = TConvexHull3<WorldReal>;
    using ConvexHull3f = TConvexHull3<RenderReal>;
    using ConvexHull3d = TConvexHull3<double>;
}
