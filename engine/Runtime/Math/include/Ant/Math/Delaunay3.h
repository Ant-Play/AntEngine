#pragma once

#include <Ant/Math/ExactPredicates.h>
#include <Ant/Math/IndexTypes.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <vector>

namespace Ant::Math
{
    class FDelaunay3
    {
    public:
        bool Triangulate(const std::vector<TVector3<double>>& vertices)
        {
            m_Tetrahedra.clear();
            if (vertices.size() < 4u)
            {
                return false;
            }

            constexpr double tolerance = DoubleKindaSmallNumber;
            for (std::size_t i = 0; i < vertices.size(); ++i)
            {
                for (std::size_t j = i + 1u; j < vertices.size(); ++j)
                {
                    for (std::size_t k = j + 1u; k < vertices.size(); ++k)
                    {
                        for (std::size_t l = k + 1u; l < vertices.size(); ++l)
                        {
                            const double orientation = ExactPredicates::Orient3(vertices[i], vertices[j], vertices[k], vertices[l]);
                            if (Ant::Math::IsNearlyZero(orientation, tolerance))
                            {
                                continue;
                            }

                            TVector3<double> center;
                            double radiusSquared = 0.0;
                            if (!ComputeCircumsphere(vertices[i], vertices[j], vertices[k], vertices[l], center, radiusSquared))
                            {
                                continue;
                            }

                            bool hasInteriorPoint = false;
                            for (std::size_t pointIndex = 0; pointIndex < vertices.size(); ++pointIndex)
                            {
                                if (pointIndex == i || pointIndex == j || pointIndex == k || pointIndex == l)
                                {
                                    continue;
                                }

                                if ((vertices[pointIndex] - center).LengthSquared() < radiusSquared - tolerance)
                                {
                                    hasInteriorPoint = true;
                                    break;
                                }
                            }

                            if (!hasInteriorPoint)
                            {
                                if (orientation > 0.0)
                                {
                                    m_Tetrahedra.push_back(FIndex4i(static_cast<int>(i), static_cast<int>(j), static_cast<int>(k), static_cast<int>(l)));
                                }
                                else
                                {
                                    m_Tetrahedra.push_back(FIndex4i(static_cast<int>(i), static_cast<int>(k), static_cast<int>(j), static_cast<int>(l)));
                                }
                            }
                        }
                    }
                }
            }

            return !m_Tetrahedra.empty();
        }

        bool Triangulate(const std::vector<TVector3<float>>& vertices)
        {
            std::vector<TVector3<double>> converted;
            converted.reserve(vertices.size());
            for (const TVector3<float>& vertex : vertices)
            {
                converted.push_back(vertex.Cast<double>());
            }

            return Triangulate(converted);
        }

        const std::vector<FIndex4i>& GetTetrahedra() const noexcept
        {
            return m_Tetrahedra;
        }

        std::vector<FIndex4i> GetTetrahedraAsFIndex4i(bool bReverseOrientation = false) const
        {
            if (!bReverseOrientation)
            {
                return m_Tetrahedra;
            }

            std::vector<FIndex4i> reversed;
            reversed.reserve(m_Tetrahedra.size());
            for (const FIndex4i& tetrahedron : m_Tetrahedra)
            {
                reversed.push_back(FIndex4i(tetrahedron.A, tetrahedron.C, tetrahedron.B, tetrahedron.D));
            }

            return reversed;
        }

        bool IsDelaunay(const std::vector<TVector3<double>>& vertices) const
        {
            constexpr double tolerance = DoubleKindaSmallNumber;
            for (const FIndex4i& tetrahedron : m_Tetrahedra)
            {
                TVector3<double> center;
                double radiusSquared = 0.0;
                if (!ComputeCircumsphere(
                        vertices[static_cast<std::size_t>(tetrahedron.A)],
                        vertices[static_cast<std::size_t>(tetrahedron.B)],
                        vertices[static_cast<std::size_t>(tetrahedron.C)],
                        vertices[static_cast<std::size_t>(tetrahedron.D)],
                        center,
                        radiusSquared))
                {
                    return false;
                }

                for (std::size_t pointIndex = 0; pointIndex < vertices.size(); ++pointIndex)
                {
                    if (pointIndex == static_cast<std::size_t>(tetrahedron.A)
                        || pointIndex == static_cast<std::size_t>(tetrahedron.B)
                        || pointIndex == static_cast<std::size_t>(tetrahedron.C)
                        || pointIndex == static_cast<std::size_t>(tetrahedron.D))
                    {
                        continue;
                    }

                    if ((vertices[pointIndex] - center).LengthSquared() < radiusSquared - tolerance)
                    {
                        return false;
                    }
                }
            }

            return !m_Tetrahedra.empty();
        }

        bool IsDelaunay(const std::vector<TVector3<float>>& vertices) const
        {
            std::vector<TVector3<double>> converted;
            converted.reserve(vertices.size());
            for (const TVector3<float>& vertex : vertices)
            {
                converted.push_back(vertex.Cast<double>());
            }

            return IsDelaunay(converted);
        }

    private:
        static bool ComputeCircumsphere(
            const TVector3<double>& a,
            const TVector3<double>& b,
            const TVector3<double>& c,
            const TVector3<double>& d,
            TVector3<double>& outCenter,
            double& outRadiusSquared)
        {
            double matrix[3][4] = {
                {
                    2.0 * (b.X() - a.X()),
                    2.0 * (b.Y() - a.Y()),
                    2.0 * (b.Z() - a.Z()),
                    b.LengthSquared() - a.LengthSquared(),
                },
                {
                    2.0 * (c.X() - a.X()),
                    2.0 * (c.Y() - a.Y()),
                    2.0 * (c.Z() - a.Z()),
                    c.LengthSquared() - a.LengthSquared(),
                },
                {
                    2.0 * (d.X() - a.X()),
                    2.0 * (d.Y() - a.Y()),
                    2.0 * (d.Z() - a.Z()),
                    d.LengthSquared() - a.LengthSquared(),
                },
            };

            for (int pivot = 0; pivot < 3; ++pivot)
            {
                int pivotRow = pivot;
                for (int row = pivot + 1; row < 3; ++row)
                {
                    if (std::abs(matrix[row][pivot]) > std::abs(matrix[pivotRow][pivot]))
                    {
                        pivotRow = row;
                    }
                }

                if (std::abs(matrix[pivotRow][pivot]) <= DoubleSmallNumber)
                {
                    return false;
                }

                if (pivotRow != pivot)
                {
                    for (int column = pivot; column < 4; ++column)
                    {
                        const double temp = matrix[pivot][column];
                        matrix[pivot][column] = matrix[pivotRow][column];
                        matrix[pivotRow][column] = temp;
                    }
                }

                const double pivotValue = matrix[pivot][pivot];
                for (int column = pivot; column < 4; ++column)
                {
                    matrix[pivot][column] /= pivotValue;
                }

                for (int row = 0; row < 3; ++row)
                {
                    if (row == pivot)
                    {
                        continue;
                    }

                    const double factor = matrix[row][pivot];
                    for (int column = pivot; column < 4; ++column)
                    {
                        matrix[row][column] -= factor * matrix[pivot][column];
                    }
                }
            }

            outCenter = TVector3<double>(matrix[0][3], matrix[1][3], matrix[2][3]);
            outRadiusSquared = (outCenter - a).LengthSquared();
            return true;
        }

        std::vector<FIndex4i> m_Tetrahedra;
    };
}
