#pragma once

#include "AdvancedGeometry.h"
#include "Distance/GeometryDistance.h"
#include "Intersection/GeometryIntersection.h"
#include "Intersection/GeometryQueries.h"
#include "IndexTypes.h"
#include "Math/RealTypes.h"
#include "Math/Vector.h"

#include <algorithm>
#include <cstddef>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>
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
        using BoxType = TBox<FReal>;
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
            else
            {
                ClearTree();
            }
        }

        const TriangleMeshType* GetMesh() const noexcept
        {
            return m_Mesh;
        }

        std::size_t GetTriangleCount() const noexcept
        {
            return m_Entries.size();
        }

        std::size_t GetNodeCount() const noexcept
        {
            return m_Nodes.size();
        }

        std::size_t GetLeafCount() const noexcept
        {
            return m_LeafCount;
        }

        std::size_t GetMaxDepth() const noexcept
        {
            return m_MaxDepth;
        }

        void Build()
        {
            ClearTree();
            if (m_Mesh == nullptr)
            {
                return;
            }

            m_Entries.reserve(static_cast<std::size_t>(m_Mesh->MaxTriangleID()));
            for (int triangleId = 0; triangleId < m_Mesh->MaxTriangleID(); ++triangleId)
            {
                if (m_Mesh->IsTriangle(triangleId))
                {
                    const BoxType bounds = NormalizeBounds(m_Mesh->GetTriBounds(triangleId));
                    m_Entries.push_back(Entry{
                        triangleId,
                        bounds,
                        bounds.Center(),
                    });
                }
            }

            if (!m_Entries.empty())
            {
                BuildNode(0u, m_Entries.size(), 0u);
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

            if (!m_Nodes.empty())
            {
                FindNearestTriangleNode(0u, point, options, nearestDistSqrOut, nearestTriangleId);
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

        template <class Visitor>
        bool DoTraversal(const BoxType& bounds, Visitor&& visitor) const
        {
            if (m_Mesh == nullptr || m_Nodes.empty())
            {
                return true;
            }

            Visitor& visitorRef = visitor;
            return VisitBoxNode(0u, NormalizeBounds(bounds), visitorRef);
        }

        template <class Visitor>
        bool DoTraversal(const TRay<FReal>& ray, FReal maxDistance, Visitor&& visitor) const
        {
            if (m_Mesh == nullptr || m_Nodes.empty())
            {
                return true;
            }

            Visitor& visitorRef = visitor;
            return VisitRayNode(0u, ray, maxDistance, visitorRef);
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

            auto visitor = [&](int candidateId, const BoxType&) {
                if (!options.Allows(candidateId))
                {
                    return true;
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

                return true;
            };
            if (!m_Nodes.empty())
            {
                VisitRayNode(0u, ray, nearestT, visitor);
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

            auto visitor = [&](int candidateId, const BoxType&) {
                if (!options.Allows(candidateId))
                {
                    return true;
                }

                const TriangleType triangle = m_Mesh->GetTriangleGeometry(candidateId);
                const TRaycastHit<FReal> hit = RaycastTriangle(ray, triangle.A(), triangle.B(), triangle.C(), options.MaxDistance);
                if (hit.Hit)
                {
                    const TDistPoint3Triangle3<FReal> pointQuery(hit.Point, triangle);
                    outHits.push_back(HitResultType{ candidateId, hit.Time, pointQuery.Barycentric });
                }

                return true;
            };
            if (!m_Nodes.empty())
            {
                VisitRayNode(0u, ray, options.MaxDistance, visitor);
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
        void ClearTree() noexcept
        {
            m_Entries.clear();
            m_Nodes.clear();
            m_LeafCount = 0u;
            m_MaxDepth = 0u;
        }

        struct Entry
        {
            int TriangleId = -1;
            BoxType Bounds;
            VectorType Center = VectorType::Zero();
        };

        struct Node
        {
            BoxType Bounds;
            std::size_t First = 0u;
            std::size_t Count = 0u;
            int Left = -1;
            int Right = -1;

            constexpr bool IsLeaf() const noexcept
            {
                return Left < 0 && Right < 0;
            }
        };

        static constexpr std::size_t LeafSize = 4u;

        static constexpr BoxType NormalizeBounds(const BoxType& bounds) noexcept
        {
            return BoxType(
                VectorType(
                    Ant::Math::Min(bounds.Min().X(), bounds.Max().X()),
                    Ant::Math::Min(bounds.Min().Y(), bounds.Max().Y()),
                    Ant::Math::Min(bounds.Min().Z(), bounds.Max().Z())),
                VectorType(
                    Ant::Math::Max(bounds.Min().X(), bounds.Max().X()),
                    Ant::Math::Max(bounds.Min().Y(), bounds.Max().Y()),
                    Ant::Math::Max(bounds.Min().Z(), bounds.Max().Z())));
        }

        static constexpr FReal AxisValue(const VectorType& value, int axis) noexcept
        {
            return axis == 0 ? value.X() : (axis == 1 ? value.Y() : value.Z());
        }

        static int LargestAxis(const BoxType& bounds) noexcept
        {
            const VectorType extents = bounds.Extents();
            if (extents.X() >= extents.Y() && extents.X() >= extents.Z())
            {
                return 0;
            }

            return extents.Y() >= extents.Z() ? 1 : 2;
        }

        int BuildNode(std::size_t first, std::size_t count, std::size_t depth)
        {
            const int nodeIndex = static_cast<int>(m_Nodes.size());
            m_Nodes.push_back(Node{});
            Node& node = m_Nodes[static_cast<std::size_t>(nodeIndex)];
            node.First = first;
            node.Count = count;
            m_MaxDepth = std::max(m_MaxDepth, depth);

            BoxType aggregate = m_Entries[first].Bounds;
            for (std::size_t index = first + 1u; index < first + count; ++index)
            {
                aggregate.Include(m_Entries[index].Bounds.Min());
                aggregate.Include(m_Entries[index].Bounds.Max());
            }
            node.Bounds = aggregate;

            if (count <= LeafSize)
            {
                ++m_LeafCount;
                return nodeIndex;
            }

            const int axis = LargestAxis(aggregate);
            const std::size_t middle = first + (count / 2u);
            std::sort(
                m_Entries.begin() + static_cast<std::ptrdiff_t>(first),
                m_Entries.begin() + static_cast<std::ptrdiff_t>(first + count),
                [axis](const Entry& a, const Entry& b) {
                    const FReal aAxis = AxisValue(a.Center, axis);
                    const FReal bAxis = AxisValue(b.Center, axis);
                    if (aAxis < bAxis)
                    {
                        return true;
                    }

                    if (bAxis < aAxis)
                    {
                        return false;
                    }

                    return a.TriangleId < b.TriangleId;
                });

            const int left = BuildNode(first, middle - first, depth + 1u);
            const int right = BuildNode(middle, first + count - middle, depth + 1u);
            Node& storedNode = m_Nodes[static_cast<std::size_t>(nodeIndex)];
            storedNode.Left = left;
            storedNode.Right = right;
            storedNode.First = 0u;
            storedNode.Count = 0u;
            return nodeIndex;
        }

        template <class Visitor>
        bool VisitBoxNode(std::size_t nodeIndex, const BoxType& bounds, Visitor& visitor) const
        {
            const Node& node = m_Nodes[nodeIndex];
            if (!node.Bounds.Intersects(bounds))
            {
                return true;
            }

            if (node.IsLeaf())
            {
                for (std::size_t index = node.First; index < node.First + node.Count; ++index)
                {
                    const Entry& entry = m_Entries[index];
                    if (entry.Bounds.Intersects(bounds) && !visitor(entry.TriangleId, entry.Bounds))
                    {
                        return false;
                    }
                }
                return true;
            }

            return VisitBoxNode(static_cast<std::size_t>(node.Left), bounds, visitor)
                && VisitBoxNode(static_cast<std::size_t>(node.Right), bounds, visitor);
        }

        template <class Visitor>
        bool VisitRayNode(std::size_t nodeIndex, const TRay<FReal>& ray, const FReal& maxDistance, Visitor& visitor) const
        {
            const Node& node = m_Nodes[nodeIndex];
            if (!RaycastBox(ray, node.Bounds, maxDistance).Hit)
            {
                return true;
            }

            if (node.IsLeaf())
            {
                for (std::size_t index = node.First; index < node.First + node.Count; ++index)
                {
                    const Entry& entry = m_Entries[index];
                    if (RaycastBox(ray, entry.Bounds, maxDistance).Hit && !visitor(entry.TriangleId, entry.Bounds))
                    {
                        return false;
                    }
                }
                return true;
            }

            return VisitRayNode(static_cast<std::size_t>(node.Left), ray, maxDistance, visitor)
                && VisitRayNode(static_cast<std::size_t>(node.Right), ray, maxDistance, visitor);
        }

        void FindNearestTriangleNode(
            std::size_t nodeIndex,
            const VectorType& point,
            const OptionsType& options,
            FReal& nearestDistSqr,
            int& nearestTriangleId) const
        {
            const Node& node = m_Nodes[nodeIndex];
            if (PointDistToBoxSquared(point, node.Bounds) > nearestDistSqr)
            {
                return;
            }

            if (node.IsLeaf())
            {
                for (std::size_t index = node.First; index < node.First + node.Count; ++index)
                {
                    const Entry& entry = m_Entries[index];
                    if (!options.Allows(entry.TriangleId) || PointDistToBoxSquared(point, entry.Bounds) > nearestDistSqr)
                    {
                        continue;
                    }

                    const TDistPoint3Triangle3<FReal> query(point, m_Mesh->GetTriangleGeometry(entry.TriangleId));
                    if (query.GetSquared() < nearestDistSqr)
                    {
                        nearestDistSqr = query.GetSquared();
                        nearestTriangleId = entry.TriangleId;
                    }
                }
                return;
            }

            std::size_t firstChild = static_cast<std::size_t>(node.Left);
            std::size_t secondChild = static_cast<std::size_t>(node.Right);
            FReal firstDistance = PointDistToBoxSquared(point, m_Nodes[firstChild].Bounds);
            FReal secondDistance = PointDistToBoxSquared(point, m_Nodes[secondChild].Bounds);
            if (secondDistance < firstDistance)
            {
                std::swap(firstChild, secondChild);
                std::swap(firstDistance, secondDistance);
            }

            if (firstDistance <= nearestDistSqr)
            {
                FindNearestTriangleNode(firstChild, point, options, nearestDistSqr, nearestTriangleId);
            }

            if (secondDistance <= nearestDistSqr)
            {
                FindNearestTriangleNode(secondChild, point, options, nearestDistSqr, nearestTriangleId);
            }
        }

        const TriangleMeshType* m_Mesh = nullptr;
        std::vector<Entry> m_Entries;
        std::vector<Node> m_Nodes;
        std::size_t m_LeafCount = 0u;
        std::size_t m_MaxDepth = 0u;
    };
}
