#pragma once

#include <Ant/Math/AdvancedGeometry.h>
#include <Ant/Math/GeometryDistance.h>
#include <Ant/Math/GeometryQueries.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <array>
#include <limits>

namespace Ant::Math
{
    template <SupportedReal T>
    struct TTriangleTriangleIntersection
    {
        bool Intersects = false;
        int PointCount = 0;
        std::array<TVector3<T>, 6> Points{};
    };

    namespace Detail
    {
        template <SupportedReal T>
        inline void AddUniqueIntersectionPoint(TTriangleTriangleIntersection<T>& result, const TVector3<T>& point) noexcept
        {
            for (int index = 0; index < result.PointCount; ++index)
            {
                if (result.Points[static_cast<std::size_t>(index)].IsNearlyEqual(point, RealTraits<T>::KindaSmallNumber))
                {
                    return;
                }
            }

            if (result.PointCount < static_cast<int>(result.Points.size()))
            {
                result.Points[static_cast<std::size_t>(result.PointCount)] = point;
                ++result.PointCount;
                result.Intersects = true;
            }
        }
    }

    template <SupportedReal T>
    inline TTriangleTriangleIntersection<T> TriangleTriangleIntersection(const TTriangle<T>& a, const TTriangle<T>& b) noexcept
    {
        TTriangleTriangleIntersection<T> result;
        const TLineSegment<T> edgesA[3] = {
            TLineSegment<T>(a.A(), a.B()),
            TLineSegment<T>(a.B(), a.C()),
            TLineSegment<T>(a.C(), a.A()),
        };
        const TLineSegment<T> edgesB[3] = {
            TLineSegment<T>(b.A(), b.B()),
            TLineSegment<T>(b.B(), b.C()),
            TLineSegment<T>(b.C(), b.A()),
        };

        for (const TLineSegment<T>& edge : edgesA)
        {
            TVector3<T> point;
            TVector3<T> normal;
            if (SegmentTriangleIntersection(edge.Start(), edge.End(), b.A(), b.B(), b.C(), point, normal))
            {
                Detail::AddUniqueIntersectionPoint(result, point);
            }
        }

        for (const TLineSegment<T>& edge : edgesB)
        {
            TVector3<T> point;
            TVector3<T> normal;
            if (SegmentTriangleIntersection(edge.Start(), edge.End(), a.A(), a.B(), a.C(), point, normal))
            {
                Detail::AddUniqueIntersectionPoint(result, point);
            }
        }

        const TVector3<T> verticesA[3] = { a.A(), a.B(), a.C() };
        const TVector3<T> verticesB[3] = { b.A(), b.B(), b.C() };
        for (const TVector3<T>& point : verticesA)
        {
            const TDistPoint3Triangle3<T> query(point, b);
            if (Ant::Math::IsNearlyZero(query.GetSquared(), RealTraits<T>::KindaSmallNumber))
            {
                Detail::AddUniqueIntersectionPoint(result, point);
            }
        }

        for (const TVector3<T>& point : verticesB)
        {
            const TDistPoint3Triangle3<T> query(point, a);
            if (Ant::Math::IsNearlyZero(query.GetSquared(), RealTraits<T>::KindaSmallNumber))
            {
                Detail::AddUniqueIntersectionPoint(result, point);
            }
        }

        return result;
    }

    template <SupportedReal T>
    inline TRaycastHit<T> RaycastOrientedBox(
        const TRay<T>& ray,
        const TOrientedBox<T>& box,
        T maxDistance = std::numeric_limits<T>::max()) noexcept
    {
        const TQuat<T> inverseRotation = box.Rotation().Inversed();
        const TVector3<T> localOrigin = inverseRotation.RotateVector(ray.Origin() - box.Center());
        const TVector3<T> localDirection = inverseRotation.RotateVector(ray.Direction());
        const TBox<T> localBox(-box.Extents(), box.Extents());
        const TRaycastHit<T> localHit = RaycastBox(TRay<T>(localOrigin, localDirection), localBox, maxDistance);
        if (!localHit.Hit)
        {
            return {};
        }

        return TRaycastHit<T>{
            true,
            localHit.Time,
            box.WorldPoint(localHit.Point),
            box.Rotation().RotateVector(localHit.Normal).Normalized(),
        };
    }

    template <SupportedReal T>
    inline bool TestIntersection(const TPlane<T>& plane, const TSphere<T>& sphere) noexcept
    {
        return Ant::Math::Abs(plane.SignedDistanceTo(sphere.Center())) <= sphere.Radius();
    }

    template <SupportedReal T>
    inline bool TestIntersection(const TPlane<T>& plane, const TCapsule<T>& capsule) noexcept
    {
        const T startDistance = plane.SignedDistanceTo(capsule.Start());
        const T endDistance = plane.SignedDistanceTo(capsule.End());
        if ((startDistance <= T{ 0 } && endDistance >= T{ 0 }) || (startDistance >= T{ 0 } && endDistance <= T{ 0 }))
        {
            return true;
        }

        return Ant::Math::Min(Ant::Math::Abs(startDistance), Ant::Math::Abs(endDistance)) <= capsule.Radius();
    }

    template <SupportedReal T>
    inline bool TestIntersection(const TPlane<T>& plane, const TOrientedBox<T>& box) noexcept
    {
        const TVector3<T> localNormal = box.Rotation().Inversed().RotateVector(plane.Normal());
        const T projectedRadius =
            (Ant::Math::Abs(localNormal.X()) * box.Extents().X())
            + (Ant::Math::Abs(localNormal.Y()) * box.Extents().Y())
            + (Ant::Math::Abs(localNormal.Z()) * box.Extents().Z());
        return Ant::Math::Abs(plane.SignedDistanceTo(box.Center())) <= projectedRadius;
    }
}
