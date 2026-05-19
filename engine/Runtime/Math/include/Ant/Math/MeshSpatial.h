#pragma once

#include <Ant/Math/AdvancedGeometry.h>
#include <Ant/Math/GeometryDistance.h>
#include <Ant/Math/GeometryIntersection.h>
#include <Ant/Math/GeometryQueries.h>
#include <Ant/Math/IndexTypes.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

namespace Ant::Math
{
    template <SupportedReal T>
    struct TMeshQueryOptions
    {
        T MaxDistance = std::numeric_limits<T>::max();
        std::function<bool(int)> TriangleFilter;

        bool Allows(int triangleId) const
        {
            return !TriangleFilter || TriangleFilter(triangleId);
        }
    };

    template <SupportedReal T>
    struct TMeshHitResult
    {
        int TriangleId = -1;
        T Distance = T{ 0 };
        TVector3<T> Barycentric = TVector3<T>::Zero();
    };

    template <SupportedReal T>
    class IMeshSpatial
    {
    public:
        virtual ~IMeshSpatial() = default;

        virtual bool SupportsPointContainment() const { return false; }
        virtual bool IsInside(const TVector3<T>&) const { return false; }
        virtual bool SupportsNearestTriangle() const { return false; }
        virtual int FindNearestTriangle(const TVector3<T>& point, T& nearestDistSqrOut, const TMeshQueryOptions<T>& options = {}) const = 0;
        virtual bool SupportsTriangleRayIntersection() const { return false; }
        virtual bool FindNearestHitTriangle(
            const TRay<T>& ray,
            T& nearestT,
            int& triangleId,
            TVector3<T>& barycentric,
            const TMeshQueryOptions<T>& options = {}) const = 0;
        virtual bool FindAllHitTriangles(
            const TRay<T>& ray,
            std::vector<TMeshHitResult<T>>& outHits,
            const TMeshQueryOptions<T>& options = {}) const = 0;
    };

    template <SupportedReal T>
    class IProjectionTarget
    {
    public:
        virtual ~IProjectionTarget() = default;
        virtual TVector3<T> Project(const TVector3<T>& point, int identifier = -1) const = 0;
    };

    template <SupportedReal T>
    class TStaticTriangleMesh
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using TriangleType = TTriangle<T>;

        std::vector<VectorType> Vertices;
        std::vector<FIndex3i> Triangles;

        std::size_t VertexCount() const noexcept { return Vertices.size(); }
        std::size_t TriangleCount() const noexcept { return Triangles.size(); }
        int MaxTriangleID() const noexcept { return static_cast<int>(Triangles.size()); }

        bool IsTriangle(int triangleId) const noexcept
        {
            return triangleId >= 0 && static_cast<std::size_t>(triangleId) < Triangles.size();
        }

        const VectorType& GetVertex(int vertexId) const noexcept
        {
            return Vertices[static_cast<std::size_t>(vertexId)];
        }

        FIndex3i GetTriangle(int triangleId) const noexcept
        {
            return Triangles[static_cast<std::size_t>(triangleId)];
        }

        void GetTriVertices(int triangleId, VectorType& a, VectorType& b, VectorType& c) const noexcept
        {
            const FIndex3i triangle = GetTriangle(triangleId);
            a = GetVertex(triangle.A);
            b = GetVertex(triangle.B);
            c = GetVertex(triangle.C);
        }

        TriangleType GetTriangleGeometry(int triangleId) const noexcept
        {
            VectorType a;
            VectorType b;
            VectorType c;
            GetTriVertices(triangleId, a, b, c);
            return TriangleType(a, b, c);
        }

        TBox<T> GetTriBounds(int triangleId) const noexcept
        {
            return GetTriangleGeometry(triangleId).Bounds();
        }
    };

    template <class TriangleMeshType>
    class TMeshAABBTree3 : public IMeshSpatial<typename TriangleMeshType::FReal>
    {
    public:
        using MeshType = TriangleMeshType;
        using FReal = typename TriangleMeshType::FReal;
        using VectorType = TVector3<FReal>;
        using TriangleType = TTriangle<FReal>;
        using OptionsType = TMeshQueryOptions<FReal>;
        using HitResultType = TMeshHitResult<FReal>;

        explicit TMeshAABBTree3(const TriangleMeshType* sourceMesh = nullptr, bool bAutoBuild = true)
            : m_Mesh(sourceMesh)
        {
            if (bAutoBuild)
            {
                Build();
            }
        }

        void SetMesh(const TriangleMeshType* sourceMesh, bool bAutoBuild = true)
        {
            m_Mesh = sourceMesh;
            if (bAutoBuild)
            {
                Build();
            }
        }

        const TriangleMeshType* GetMesh() const noexcept
        {
            return m_Mesh;
        }

        void Build()
        {
            m_Bounds.clear();
            if (m_Mesh == nullptr)
            {
                return;
            }

            m_Bounds.reserve(static_cast<std::size_t>(m_Mesh->MaxTriangleID()));
            for (int triangleId = 0; triangleId < m_Mesh->MaxTriangleID(); ++triangleId)
            {
                if (m_Mesh->IsTriangle(triangleId))
                {
                    m_Bounds.push_back(m_Mesh->GetTriBounds(triangleId));
                }
            }
        }

        bool SupportsNearestTriangle() const override
        {
            return true;
        }

        int FindNearestTriangle(const VectorType& point, FReal& nearestDistSqrOut, const OptionsType& options = {}) const override
        {
            int nearestTriangleId = -1;
            nearestDistSqrOut = (options.MaxDistance < std::numeric_limits<FReal>::max())
                ? options.MaxDistance * options.MaxDistance
                : std::numeric_limits<FReal>::max();

            if (m_Mesh == nullptr)
            {
                return nearestTriangleId;
            }

            for (int triangleId = 0; triangleId < m_Mesh->MaxTriangleID(); ++triangleId)
            {
                if (!m_Mesh->IsTriangle(triangleId) || !options.Allows(triangleId))
                {
                    continue;
                }

                const TDistPoint3Triangle3<FReal> query(point, m_Mesh->GetTriangleGeometry(triangleId));
                if (query.GetSquared() < nearestDistSqrOut)
                {
                    nearestDistSqrOut = query.GetSquared();
                    nearestTriangleId = triangleId;
                }
            }

            return nearestTriangleId;
        }

        VectorType FindNearestPoint(const VectorType& point, const OptionsType& options = {}) const
        {
            FReal nearestDistSqr = FReal{ 0 };
            const int triangleId = FindNearestTriangle(point, nearestDistSqr, options);
            if (triangleId < 0 || m_Mesh == nullptr)
            {
                return point;
            }

            const TDistPoint3Triangle3<FReal> query(point, m_Mesh->GetTriangleGeometry(triangleId));
            return query.ClosestTrianglePoint;
        }

        bool IsWithinDistanceSquared(const VectorType& point, FReal thresholdDistanceSqr, int& outTriangleId, const OptionsType& options = {}) const
        {
            FReal nearestDistSqr = thresholdDistanceSqr;
            TMeshQueryOptions<FReal> localOptions = options;
            localOptions.MaxDistance = static_cast<FReal>(std::sqrt(thresholdDistanceSqr));
            outTriangleId = FindNearestTriangle(point, nearestDistSqr, localOptions);
            return outTriangleId >= 0 && nearestDistSqr <= thresholdDistanceSqr;
        }

        bool SupportsTriangleRayIntersection() const override
        {
            return true;
        }

        bool FindNearestHitTriangle(
            const TRay<FReal>& ray,
            FReal& nearestT,
            int& triangleId,
            VectorType& barycentric,
            const OptionsType& options = {}) const override
        {
            nearestT = options.MaxDistance;
            triangleId = -1;
            barycentric = VectorType::Zero();
            if (m_Mesh == nullptr)
            {
                return false;
            }

            for (int candidateId = 0; candidateId < m_Mesh->MaxTriangleID(); ++candidateId)
            {
                if (!m_Mesh->IsTriangle(candidateId) || !options.Allows(candidateId))
                {
                    continue;
                }

                const TriangleType triangle = m_Mesh->GetTriangleGeometry(candidateId);
                const TRaycastHit<FReal> hit = RaycastTriangle(ray, triangle.A(), triangle.B(), triangle.C(), nearestT);
                if (hit.Hit && hit.Time <= nearestT)
                {
                    const TDistPoint3Triangle3<FReal> pointQuery(hit.Point, triangle);
                    nearestT = hit.Time;
                    triangleId = candidateId;
                    barycentric = pointQuery.Barycentric;
                }
            }

            return triangleId >= 0;
        }

        bool FindAllHitTriangles(
            const TRay<FReal>& ray,
            std::vector<HitResultType>& outHits,
            const OptionsType& options = {}) const override
        {
            outHits.clear();
            if (m_Mesh == nullptr)
            {
                return false;
            }

            for (int candidateId = 0; candidateId < m_Mesh->MaxTriangleID(); ++candidateId)
            {
                if (!m_Mesh->IsTriangle(candidateId) || !options.Allows(candidateId))
                {
                    continue;
                }

                const TriangleType triangle = m_Mesh->GetTriangleGeometry(candidateId);
                const TRaycastHit<FReal> hit = RaycastTriangle(ray, triangle.A(), triangle.B(), triangle.C(), options.MaxDistance);
                if (hit.Hit)
                {
                    const TDistPoint3Triangle3<FReal> pointQuery(hit.Point, triangle);
                    outHits.push_back(HitResultType{ candidateId, hit.Time, pointQuery.Barycentric });
                }
            }

            std::sort(outHits.begin(), outHits.end(), [](const HitResultType& a, const HitResultType& b) {
                if (a.Distance == b.Distance)
                {
                    return a.TriangleId < b.TriangleId;
                }

                return a.Distance < b.Distance;
            });
            return !outHits.empty();
        }

    private:
        const TriangleMeshType* m_Mesh = nullptr;
        std::vector<TBox<FReal>> m_Bounds;
    };
}
