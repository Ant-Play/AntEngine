#pragma once

#include <Ant/Math/GeometryDistance.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    enum class EMeshOccupancy
    {
        Outside,
        Inside,
        Boundary,
    };

    template <SupportedReal T>
    struct TMeshOccupancyOptions
    {
        T WindingThreshold = T{ 0.5 };
        T BoundaryDistanceTolerance = RealTraits<T>::KindaSmallNumber;
    };

    template <class TriangleMeshType>
    class TMeshWindingQuery
    {
    public:
        using MeshType = TriangleMeshType;
        using FReal = typename TriangleMeshType::FReal;
        using VectorType = TVector3<FReal>;
        using TriangleType = typename TriangleMeshType::TriangleType;
        using OptionsType = TMeshOccupancyOptions<FReal>;

        explicit TMeshWindingQuery(const TriangleMeshType* sourceMesh = nullptr) noexcept
            : m_Mesh(sourceMesh)
        {
        }

        void SetMesh(const TriangleMeshType* sourceMesh) noexcept
        {
            m_Mesh = sourceMesh;
        }

        const TriangleMeshType* GetMesh() const noexcept
        {
            return m_Mesh;
        }

        FReal ComputeWindingNumber(const VectorType& point) const
        {
            if (m_Mesh == nullptr)
            {
                return FReal{ 0 };
            }

            FReal solidAngle = FReal{ 0 };
            for (int triangleId = 0; triangleId < m_Mesh->MaxTriangleID(); ++triangleId)
            {
                if (m_Mesh->IsTriangle(triangleId))
                {
                    const TriangleType triangle = m_Mesh->GetTriangleGeometry(triangleId);
                    solidAngle += ComputeTriangleSolidAngle(point, triangle.A(), triangle.B(), triangle.C());
                }
            }

            return Ant::Math::Abs(solidAngle) / (FReal{ 4 } * RealTraits<FReal>::Pi);
        }

        EMeshOccupancy ClassifyPoint(const VectorType& point, const OptionsType& options = {}) const
        {
            if (m_Mesh == nullptr)
            {
                return EMeshOccupancy::Outside;
            }

            const FReal toleranceSquared = options.BoundaryDistanceTolerance * options.BoundaryDistanceTolerance;
            for (int triangleId = 0; triangleId < m_Mesh->MaxTriangleID(); ++triangleId)
            {
                if (!m_Mesh->IsTriangle(triangleId))
                {
                    continue;
                }

                const TDistPoint3Triangle3<FReal> query(point, m_Mesh->GetTriangleGeometry(triangleId));
                if (query.GetSquared() <= toleranceSquared)
                {
                    return EMeshOccupancy::Boundary;
                }
            }

            return ComputeWindingNumber(point) >= options.WindingThreshold ? EMeshOccupancy::Inside : EMeshOccupancy::Outside;
        }

        bool IsInside(const VectorType& point, const OptionsType& options = {}) const
        {
            return ClassifyPoint(point, options) == EMeshOccupancy::Inside;
        }

    private:
        static FReal ComputeTriangleSolidAngle(
            const VectorType& point,
            const VectorType& a,
            const VectorType& b,
            const VectorType& c) noexcept
        {
            const VectorType pa = a - point;
            const VectorType pb = b - point;
            const VectorType pc = c - point;
            const FReal la = pa.Length();
            const FReal lb = pb.Length();
            const FReal lc = pc.Length();
            if (Ant::Math::IsNearlyZero(la * lb * lc, RealTraits<FReal>::SmallNumber))
            {
                return FReal{ 0 };
            }

            const FReal numerator = pa.Dot(pb.Cross(pc));
            const FReal denominator =
                (la * lb * lc)
                + (pa.Dot(pb) * lc)
                + (pb.Dot(pc) * la)
                + (pc.Dot(pa) * lb);
            return FReal{ 2 } * static_cast<FReal>(std::atan2(numerator, denominator));
        }

        const TriangleMeshType* m_Mesh = nullptr;
    };
}
