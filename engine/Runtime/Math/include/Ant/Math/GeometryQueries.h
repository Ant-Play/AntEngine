#pragma once

#include <Ant/Math/AdvancedGeometry.h>
#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <limits>

namespace Ant::Math
{
    template <SupportedReal T>
    struct TRaycastHit
    {
        bool Hit = false;
        T Time = T{ 0 };
        TVector3<T> Point = TVector3<T>::Zero();
        TVector3<T> Normal = TVector3<T>::Zero();
    };

    using RaycastHit = TRaycastHit<WorldReal>;
    using RaycastHitf = TRaycastHit<RenderReal>;
    using RaycastHitd = TRaycastHit<double>;

    template <SupportedReal T>
    struct TDistanceQueryResult
    {
        T DistanceSquared = T{ 0 };
        TVector3<T> ClosestPointA = TVector3<T>::Zero();
        TVector3<T> ClosestPointB = TVector3<T>::Zero();
    };

    using DistanceQueryResult = TDistanceQueryResult<WorldReal>;
    using DistanceQueryResultf = TDistanceQueryResult<RenderReal>;
    using DistanceQueryResultd = TDistanceQueryResult<double>;

    namespace Detail
    {
        template <SupportedReal T>
        constexpr TBox<T> NormalizeBox(const TBox<T>& box) noexcept
        {
            return TBox<T>(
                TVector3<T>(
                    Ant::Math::Min(box.Min().X(), box.Max().X()),
                    Ant::Math::Min(box.Min().Y(), box.Max().Y()),
                    Ant::Math::Min(box.Min().Z(), box.Max().Z())),
                TVector3<T>(
                    Ant::Math::Max(box.Min().X(), box.Max().X()),
                    Ant::Math::Max(box.Min().Y(), box.Max().Y()),
                    Ant::Math::Max(box.Min().Z(), box.Max().Z())));
        }

        template <SupportedReal T>
        constexpr bool ClipSegmentAxis(
            T start,
            T direction,
            T minValue,
            T maxValue,
            T& minTime,
            T& maxTime) noexcept
        {
            if (Ant::Math::IsNearlyZero(direction, RealTraits<T>::SmallNumber))
            {
                return start >= minValue && start <= maxValue;
            }

            T enter = (minValue - start) / direction;
            T exit = (maxValue - start) / direction;
            if (enter > exit)
            {
                const T swap = enter;
                enter = exit;
                exit = swap;
            }

            minTime = Ant::Math::Max(minTime, enter);
            maxTime = Ant::Math::Min(maxTime, exit);
            return minTime <= maxTime;
        }

        template <SupportedReal T>
        constexpr bool PointInTriangle(
            const TVector3<T>& point,
            const TVector3<T>& a,
            const TVector3<T>& b,
            const TVector3<T>& c,
            T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
        {
            const TVector3<T> v0 = c - a;
            const TVector3<T> v1 = b - a;
            const TVector3<T> v2 = point - a;

            const T dot00 = v0.Dot(v0);
            const T dot01 = v0.Dot(v1);
            const T dot02 = v0.Dot(v2);
            const T dot11 = v1.Dot(v1);
            const T dot12 = v1.Dot(v2);
            const T denominator = (dot00 * dot11) - (dot01 * dot01);
            if (Ant::Math::IsNearlyZero(denominator, RealTraits<T>::SmallNumber))
            {
                return false;
            }

            const T inverseDenominator = T{ 1 } / denominator;
            const T u = ((dot11 * dot02) - (dot01 * dot12)) * inverseDenominator;
            const T v = ((dot00 * dot12) - (dot01 * dot02)) * inverseDenominator;
            return u >= -tolerance && v >= -tolerance && (u + v) <= (T{ 1 } + tolerance);
        }

        template <SupportedReal T>
        constexpr TRaycastHit<T> MakeRaycastHit(T time, const TVector3<T>& point, const TVector3<T>& normal) noexcept
        {
            return TRaycastHit<T>{ true, time, point, normal };
        }

        template <SupportedReal T>
        constexpr bool RaycastBoxAxis(
            T origin,
            T direction,
            T minValue,
            T maxValue,
            const TVector3<T>& nearNormal,
            const TVector3<T>& farNormal,
            T& enterTime,
            T& exitTime,
            TVector3<T>& enterNormal,
            TVector3<T>& exitNormal) noexcept
        {
            if (Ant::Math::IsNearlyZero(direction, RealTraits<T>::SmallNumber))
            {
                return origin >= minValue && origin <= maxValue;
            }

            T nearTime = (minValue - origin) / direction;
            T farTime = (maxValue - origin) / direction;
            TVector3<T> currentNearNormal = nearNormal;
            TVector3<T> currentFarNormal = farNormal;
            if (nearTime > farTime)
            {
                const T swapTime = nearTime;
                nearTime = farTime;
                farTime = swapTime;

                currentNearNormal = farNormal;
                currentFarNormal = nearNormal;
            }

            if (nearTime > enterTime)
            {
                enterTime = nearTime;
                enterNormal = currentNearNormal;
            }

            if (farTime < exitTime)
            {
                exitTime = farTime;
                exitNormal = currentFarNormal;
            }

            return enterTime <= exitTime;
        }
    }

    template <SupportedReal T>
    constexpr TVector3<T> ClosestPointOnSegment(const TVector3<T>& point, const TVector3<T>& startPoint, const TVector3<T>& endPoint) noexcept
    {
        return Detail::ClosestPointOnSegment(point, startPoint, endPoint);
    }

    template <SupportedReal T>
    constexpr T PointDistToSegmentSquared(const TVector3<T>& point, const TVector3<T>& startPoint, const TVector3<T>& endPoint) noexcept
    {
        return (point - ClosestPointOnSegment(point, startPoint, endPoint)).LengthSquared();
    }

    template <SupportedReal T>
    inline T PointDistToSegment(const TVector3<T>& point, const TVector3<T>& startPoint, const TVector3<T>& endPoint) noexcept
    {
        return static_cast<T>(std::sqrt(PointDistToSegmentSquared(point, startPoint, endPoint)));
    }

    template <SupportedReal T>
    constexpr TVector3<T> ClosestPointOnBox(const TVector3<T>& point, const TBox<T>& box) noexcept
    {
        const TBox<T> normalizedBox = Detail::NormalizeBox(box);
        return TVector3<T>(
            Ant::Math::Clamp(point.X(), normalizedBox.Min().X(), normalizedBox.Max().X()),
            Ant::Math::Clamp(point.Y(), normalizedBox.Min().Y(), normalizedBox.Max().Y()),
            Ant::Math::Clamp(point.Z(), normalizedBox.Min().Z(), normalizedBox.Max().Z()));
    }

    template <SupportedReal T>
    constexpr T PointDistToBoxSquared(const TVector3<T>& point, const TBox<T>& box) noexcept
    {
        return (point - ClosestPointOnBox(point, box)).LengthSquared();
    }

    template <SupportedReal T>
    inline T PointDistToBox(const TVector3<T>& point, const TBox<T>& box) noexcept
    {
        return static_cast<T>(std::sqrt(PointDistToBoxSquared(point, box)));
    }

    template <SupportedReal T>
    inline T PointDistToLine(
        const TVector3<T>& point,
        const TVector3<T>& direction,
        const TVector3<T>& origin,
        TVector3<T>& outClosestPoint) noexcept
    {
        const TVector3<T> normalizedDirection = direction.Normalized();
        if (normalizedDirection.IsNearlyZero())
        {
            outClosestPoint = origin;
            return point.DistanceTo(origin);
        }

        const T t = (point - origin).Dot(normalizedDirection);
        outClosestPoint = origin + (normalizedDirection * t);
        return point.DistanceTo(outClosestPoint);
    }

    template <SupportedReal T>
    inline T PointDistToLine(const TVector3<T>& point, const TVector3<T>& direction, const TVector3<T>& origin) noexcept
    {
        TVector3<T> closestPoint;
        return PointDistToLine(point, direction, origin, closestPoint);
    }

    template <SupportedReal T>
    constexpr T GetTForSegmentPlaneIntersect(const TVector3<T>& startPoint, const TVector3<T>& endPoint, const TPlane<T>& plane) noexcept
    {
        const T startDistance = plane.SignedDistanceTo(startPoint);
        const T endDistance = plane.SignedDistanceTo(endPoint);
        const T denominator = startDistance - endDistance;
        if (Ant::Math::IsNearlyZero(denominator, RealTraits<T>::SmallNumber))
        {
            return T{ 0 };
        }

        return startDistance / denominator;
    }

    template <SupportedReal T>
    constexpr TVector3<T> LinePlaneIntersection(const TVector3<T>& point1, const TVector3<T>& point2, const TPlane<T>& plane) noexcept
    {
        const T t = GetTForSegmentPlaneIntersect(point1, point2, plane);
        return point1 + ((point2 - point1) * t);
    }

    template <SupportedReal T>
    constexpr TVector3<T> LinePlaneIntersection(
        const TVector3<T>& point1,
        const TVector3<T>& point2,
        const TVector3<T>& planeOrigin,
        const TVector3<T>& planeNormal) noexcept
    {
        return LinePlaneIntersection(point1, point2, TPlane<T>(planeOrigin, planeNormal));
    }

    template <SupportedReal T>
    constexpr bool SegmentPlaneIntersection(
        const TVector3<T>& startPoint,
        const TVector3<T>& endPoint,
        const TPlane<T>& plane,
        TVector3<T>& outIntersectionPoint) noexcept
    {
        const T startDistance = plane.SignedDistanceTo(startPoint);
        const T endDistance = plane.SignedDistanceTo(endPoint);
        if ((startDistance > T{ 0 } && endDistance > T{ 0 })
            || (startDistance < T{ 0 } && endDistance < T{ 0 })
            || Ant::Math::IsNearlyEqual(startDistance, endDistance, RealTraits<T>::SmallNumber))
        {
            return false;
        }

        const T t = GetTForSegmentPlaneIntersect(startPoint, endPoint, plane);
        if (t < T{ 0 } || t > T{ 1 })
        {
            return false;
        }

        outIntersectionPoint = startPoint + ((endPoint - startPoint) * t);
        return true;
    }

    template <SupportedReal T>
    constexpr bool SphereAABBIntersection(const TVector3<T>& sphereCenter, T radiusSquared, const TBox<T>& box) noexcept
    {
        const TVector3<T> closestPoint(
            Ant::Math::Clamp(sphereCenter.X(), box.Min().X(), box.Max().X()),
            Ant::Math::Clamp(sphereCenter.Y(), box.Min().Y(), box.Max().Y()),
            Ant::Math::Clamp(sphereCenter.Z(), box.Min().Z(), box.Max().Z()));
        return (sphereCenter - closestPoint).LengthSquared() <= radiusSquared;
    }

    template <SupportedReal T>
    constexpr bool SphereAABBIntersection(const TSphere<T>& sphere, const TBox<T>& box) noexcept
    {
        return SphereAABBIntersection(sphere.Center(), sphere.Radius() * sphere.Radius(), box);
    }

    template <SupportedReal T>
    constexpr bool LineBoxIntersection(const TBox<T>& box, const TVector3<T>& start, const TVector3<T>& end) noexcept
    {
        T minTime = T{ 0 };
        T maxTime = T{ 1 };
        const TVector3<T> direction = end - start;

        return Detail::ClipSegmentAxis(start.X(), direction.X(), box.Min().X(), box.Max().X(), minTime, maxTime)
            && Detail::ClipSegmentAxis(start.Y(), direction.Y(), box.Min().Y(), box.Max().Y(), minTime, maxTime)
            && Detail::ClipSegmentAxis(start.Z(), direction.Z(), box.Min().Z(), box.Max().Z(), minTime, maxTime);
    }

    template <SupportedReal T>
    constexpr bool LineBoxIntersection(const TBox<T>& box, const TVector3<T>& start, const TVector3<T>& end, const TVector3<T>&) noexcept
    {
        return LineBoxIntersection(box, start, end);
    }

    template <SupportedReal T>
    inline bool LineSphereIntersection(
        const TVector3<T>& start,
        const TVector3<T>& direction,
        T length,
        const TVector3<T>& origin,
        T radius) noexcept
    {
        const TVector3<T> normalizedDirection = direction.Normalized();
        if (normalizedDirection.IsNearlyZero() || length < T{ 0 })
        {
            return false;
        }

        const TVector3<T> closestPoint = ClosestPointOnSegment(origin, start, start + (normalizedDirection * length));
        return (origin - closestPoint).LengthSquared() <= (radius * radius);
    }

    template <SupportedReal T>
    inline TRaycastHit<T> RaycastPlane(
        const TRay<T>& ray,
        const TPlane<T>& plane,
        T maxDistance = std::numeric_limits<T>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < T{ 0 })
        {
            return {};
        }

        const T denominator = plane.Normal().Dot(ray.Direction());
        if (Ant::Math::IsNearlyZero(denominator, RealTraits<T>::SmallNumber))
        {
            return {};
        }

        const T time = -plane.SignedDistanceTo(ray.Origin()) / denominator;
        if (time < T{ 0 } || time > maxDistance)
        {
            return {};
        }

        return Detail::MakeRaycastHit(time, ray.PointAt(time), plane.Normal());
    }

    template <SupportedReal T>
    inline TRaycastHit<T> RaycastSphere(
        const TRay<T>& ray,
        const TSphere<T>& sphere,
        T maxDistance = std::numeric_limits<T>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < T{ 0 })
        {
            return {};
        }

        const TVector3<T> toOrigin = ray.Origin() - sphere.Center();
        const T radiusSquared = sphere.Radius() * sphere.Radius();
        const T outsideDistanceSquared = toOrigin.LengthSquared() - radiusSquared;
        if (outsideDistanceSquared <= T{ 0 })
        {
            const TVector3<T> normal = toOrigin.IsNearlyZero() ? TVector3<T>(T{ 1 }, T{ 0 }, T{ 0 }) : toOrigin.Normalized();
            return Detail::MakeRaycastHit(T{ 0 }, ray.Origin(), normal);
        }

        const T projectedOrigin = toOrigin.Dot(ray.Direction());
        if (projectedOrigin > T{ 0 })
        {
            return {};
        }

        const T discriminant = (projectedOrigin * projectedOrigin) - outsideDistanceSquared;
        if (discriminant < T{ 0 })
        {
            return {};
        }

        const T time = -projectedOrigin - static_cast<T>(std::sqrt(discriminant));
        if (time < T{ 0 } || time > maxDistance)
        {
            return {};
        }

        const TVector3<T> point = ray.PointAt(time);
        const TVector3<T> normal = (point - sphere.Center()).Normalized();
        return Detail::MakeRaycastHit(time, point, normal.IsNearlyZero() ? TVector3<T>(T{ 1 }, T{ 0 }, T{ 0 }) : normal);
    }

    template <SupportedReal T>
    inline TRaycastHit<T> RaycastBox(
        const TRay<T>& ray,
        const TBox<T>& box,
        T maxDistance = std::numeric_limits<T>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < T{ 0 })
        {
            return {};
        }

        const TBox<T> normalizedBox = Detail::NormalizeBox(box);
        T enterTime = T{ 0 };
        T exitTime = maxDistance;
        TVector3<T> enterNormal = TVector3<T>::Zero();
        TVector3<T> exitNormal = TVector3<T>::Zero();

        const bool intersects = Detail::RaycastBoxAxis(
                                    ray.Origin().X(),
                                    ray.Direction().X(),
                                    normalizedBox.Min().X(),
                                    normalizedBox.Max().X(),
                                    TVector3<T>(T{ -1 }, T{ 0 }, T{ 0 }),
                                    TVector3<T>(T{ 1 }, T{ 0 }, T{ 0 }),
                                    enterTime,
                                    exitTime,
                                    enterNormal,
                                    exitNormal)
            && Detail::RaycastBoxAxis(
                ray.Origin().Y(),
                ray.Direction().Y(),
                normalizedBox.Min().Y(),
                normalizedBox.Max().Y(),
                TVector3<T>(T{ 0 }, T{ -1 }, T{ 0 }),
                TVector3<T>(T{ 0 }, T{ 1 }, T{ 0 }),
                enterTime,
                exitTime,
                enterNormal,
                exitNormal)
            && Detail::RaycastBoxAxis(
                ray.Origin().Z(),
                ray.Direction().Z(),
                normalizedBox.Min().Z(),
                normalizedBox.Max().Z(),
                TVector3<T>(T{ 0 }, T{ 0 }, T{ -1 }),
                TVector3<T>(T{ 0 }, T{ 0 }, T{ 1 }),
                enterTime,
                exitTime,
                enterNormal,
                exitNormal);

        if (!intersects || enterTime > maxDistance || exitTime < T{ 0 })
        {
            return {};
        }

        if (normalizedBox.Contains(ray.Origin()))
        {
            return Detail::MakeRaycastHit(T{ 0 }, ray.Origin(), exitNormal);
        }

        return Detail::MakeRaycastHit(enterTime, ray.PointAt(enterTime), enterNormal);
    }

    template <SupportedReal T>
    inline TRaycastHit<T> RaycastTriangle(
        const TRay<T>& ray,
        const TVector3<T>& a,
        const TVector3<T>& b,
        const TVector3<T>& c,
        T maxDistance = std::numeric_limits<T>::max()) noexcept
    {
        const TVector3<T> normal = (b - a).Cross(c - a).Normalized();
        if (normal.IsNearlyZero())
        {
            return {};
        }

        TRaycastHit<T> planeHit = RaycastPlane(ray, TPlane<T>(a, normal), maxDistance);
        if (!planeHit.Hit || !Detail::PointInTriangle(planeHit.Point, a, b, c))
        {
            return {};
        }

        planeHit.Normal = normal;
        return planeHit;
    }

    template <SupportedReal T>
    inline bool SegmentTriangleIntersection(
        const TVector3<T>& startPoint,
        const TVector3<T>& endPoint,
        const TVector3<T>& a,
        const TVector3<T>& b,
        const TVector3<T>& c,
        TVector3<T>& outIntersectPoint,
        TVector3<T>& outTriangleNormal) noexcept
    {
        const TVector3<T> normal = (b - a).Cross(c - a).Normalized();
        if (normal.IsNearlyZero())
        {
            return false;
        }

        const TPlane<T> plane(a, normal);
        if (!SegmentPlaneIntersection(startPoint, endPoint, plane, outIntersectPoint))
        {
            return false;
        }

        if (!Detail::PointInTriangle(outIntersectPoint, a, b, c))
        {
            return false;
        }

        outTriangleNormal = normal;
        return true;
    }
}
