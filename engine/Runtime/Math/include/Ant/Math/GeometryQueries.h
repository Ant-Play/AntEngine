#pragma once

#include <Ant/Math/AdvancedGeometry.h>
#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <limits>

namespace Ant::Math
{
    struct RaycastHit
    {
        bool Hit = false;
        float Time = 0.0f;
        Vector3 Point = Vector3::Zero();
        Vector3 Normal = Vector3::Zero();
    };

    struct DistanceQueryResult
    {
        float DistanceSquared = 0.0f;
        Vector3 ClosestPointA = Vector3::Zero();
        Vector3 ClosestPointB = Vector3::Zero();
    };

    namespace Detail
    {
        constexpr Box NormalizeBox(const Box& box) noexcept
        {
            return Box(
                Vector3(
                    Ant::Math::Min(box.Min().X(), box.Max().X()),
                    Ant::Math::Min(box.Min().Y(), box.Max().Y()),
                    Ant::Math::Min(box.Min().Z(), box.Max().Z())),
                Vector3(
                    Ant::Math::Max(box.Min().X(), box.Max().X()),
                    Ant::Math::Max(box.Min().Y(), box.Max().Y()),
                    Ant::Math::Max(box.Min().Z(), box.Max().Z())));
        }

        constexpr bool ClipSegmentAxis(
            float start,
            float direction,
            float minValue,
            float maxValue,
            float& minTime,
            float& maxTime) noexcept
        {
            if (Ant::Math::IsNearlyZero(direction, SmallNumber))
            {
                return start >= minValue && start <= maxValue;
            }

            float enter = (minValue - start) / direction;
            float exit = (maxValue - start) / direction;
            if (enter > exit)
            {
                const float swap = enter;
                enter = exit;
                exit = swap;
            }

            minTime = Ant::Math::Max(minTime, enter);
            maxTime = Ant::Math::Min(maxTime, exit);
            return minTime <= maxTime;
        }

        constexpr bool PointInTriangle(
            const Vector3& point,
            const Vector3& a,
            const Vector3& b,
            const Vector3& c,
            float tolerance = KindaSmallNumber) noexcept
        {
            const Vector3 v0 = c - a;
            const Vector3 v1 = b - a;
            const Vector3 v2 = point - a;

            const float dot00 = v0.Dot(v0);
            const float dot01 = v0.Dot(v1);
            const float dot02 = v0.Dot(v2);
            const float dot11 = v1.Dot(v1);
            const float dot12 = v1.Dot(v2);
            const float denominator = (dot00 * dot11) - (dot01 * dot01);
            if (Ant::Math::IsNearlyZero(denominator, SmallNumber))
            {
                return false;
            }

            const float inverseDenominator = 1.0f / denominator;
            const float u = ((dot11 * dot02) - (dot01 * dot12)) * inverseDenominator;
            const float v = ((dot00 * dot12) - (dot01 * dot02)) * inverseDenominator;
            return u >= -tolerance && v >= -tolerance && (u + v) <= (1.0f + tolerance);
        }

        constexpr RaycastHit MakeRaycastHit(float time, const Vector3& point, const Vector3& normal) noexcept
        {
            return RaycastHit{ true, time, point, normal };
        }

        constexpr bool RaycastBoxAxis(
            float origin,
            float direction,
            float minValue,
            float maxValue,
            const Vector3& nearNormal,
            const Vector3& farNormal,
            float& enterTime,
            float& exitTime,
            Vector3& enterNormal,
            Vector3& exitNormal) noexcept
        {
            if (Ant::Math::IsNearlyZero(direction, SmallNumber))
            {
                return origin >= minValue && origin <= maxValue;
            }

            float nearTime = (minValue - origin) / direction;
            float farTime = (maxValue - origin) / direction;
            Vector3 currentNearNormal = nearNormal;
            Vector3 currentFarNormal = farNormal;
            if (nearTime > farTime)
            {
                const float swapTime = nearTime;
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

    constexpr Vector3 ClosestPointOnSegment(const Vector3& point, const Vector3& startPoint, const Vector3& endPoint) noexcept
    {
        return Detail::ClosestPointOnSegment(point, startPoint, endPoint);
    }

    constexpr float PointDistToSegmentSquared(const Vector3& point, const Vector3& startPoint, const Vector3& endPoint) noexcept
    {
        return (point - ClosestPointOnSegment(point, startPoint, endPoint)).LengthSquared();
    }

    inline float PointDistToSegment(const Vector3& point, const Vector3& startPoint, const Vector3& endPoint) noexcept
    {
        return std::sqrt(PointDistToSegmentSquared(point, startPoint, endPoint));
    }

    constexpr Vector3 ClosestPointOnBox(const Vector3& point, const Box& box) noexcept
    {
        const Box normalizedBox = Detail::NormalizeBox(box);
        return Vector3(
            Ant::Math::Clamp(point.X(), normalizedBox.Min().X(), normalizedBox.Max().X()),
            Ant::Math::Clamp(point.Y(), normalizedBox.Min().Y(), normalizedBox.Max().Y()),
            Ant::Math::Clamp(point.Z(), normalizedBox.Min().Z(), normalizedBox.Max().Z()));
    }

    constexpr float PointDistToBoxSquared(const Vector3& point, const Box& box) noexcept
    {
        return (point - ClosestPointOnBox(point, box)).LengthSquared();
    }

    inline float PointDistToBox(const Vector3& point, const Box& box) noexcept
    {
        return std::sqrt(PointDistToBoxSquared(point, box));
    }

    inline float PointDistToLine(
        const Vector3& point,
        const Vector3& direction,
        const Vector3& origin,
        Vector3& outClosestPoint) noexcept
    {
        const Vector3 normalizedDirection = direction.Normalized();
        if (normalizedDirection.IsNearlyZero())
        {
            outClosestPoint = origin;
            return point.DistanceTo(origin);
        }

        const float t = (point - origin).Dot(normalizedDirection);
        outClosestPoint = origin + (normalizedDirection * t);
        return point.DistanceTo(outClosestPoint);
    }

    inline float PointDistToLine(const Vector3& point, const Vector3& direction, const Vector3& origin) noexcept
    {
        Vector3 closestPoint;
        return PointDistToLine(point, direction, origin, closestPoint);
    }

    constexpr float GetTForSegmentPlaneIntersect(const Vector3& startPoint, const Vector3& endPoint, const Plane& plane) noexcept
    {
        const float startDistance = plane.SignedDistanceTo(startPoint);
        const float endDistance = plane.SignedDistanceTo(endPoint);
        const float denominator = startDistance - endDistance;
        if (Ant::Math::IsNearlyZero(denominator, SmallNumber))
        {
            return 0.0f;
        }

        return startDistance / denominator;
    }

    constexpr Vector3 LinePlaneIntersection(const Vector3& point1, const Vector3& point2, const Plane& plane) noexcept
    {
        const float t = GetTForSegmentPlaneIntersect(point1, point2, plane);
        return point1 + ((point2 - point1) * t);
    }

    constexpr Vector3 LinePlaneIntersection(
        const Vector3& point1,
        const Vector3& point2,
        const Vector3& planeOrigin,
        const Vector3& planeNormal) noexcept
    {
        return LinePlaneIntersection(point1, point2, Plane(planeOrigin, planeNormal));
    }

    constexpr bool SegmentPlaneIntersection(
        const Vector3& startPoint,
        const Vector3& endPoint,
        const Plane& plane,
        Vector3& outIntersectionPoint) noexcept
    {
        const float startDistance = plane.SignedDistanceTo(startPoint);
        const float endDistance = plane.SignedDistanceTo(endPoint);
        if ((startDistance > 0.0f && endDistance > 0.0f)
            || (startDistance < 0.0f && endDistance < 0.0f)
            || Ant::Math::IsNearlyEqual(startDistance, endDistance, SmallNumber))
        {
            return false;
        }

        const float t = GetTForSegmentPlaneIntersect(startPoint, endPoint, plane);
        if (t < 0.0f || t > 1.0f)
        {
            return false;
        }

        outIntersectionPoint = startPoint + ((endPoint - startPoint) * t);
        return true;
    }

    constexpr bool SphereAABBIntersection(const Vector3& sphereCenter, float radiusSquared, const Box& box) noexcept
    {
        const Vector3 closestPoint(
            Ant::Math::Clamp(sphereCenter.X(), box.Min().X(), box.Max().X()),
            Ant::Math::Clamp(sphereCenter.Y(), box.Min().Y(), box.Max().Y()),
            Ant::Math::Clamp(sphereCenter.Z(), box.Min().Z(), box.Max().Z()));
        return (sphereCenter - closestPoint).LengthSquared() <= radiusSquared;
    }

    constexpr bool SphereAABBIntersection(const Sphere& sphere, const Box& box) noexcept
    {
        return SphereAABBIntersection(sphere.Center(), sphere.Radius() * sphere.Radius(), box);
    }

    constexpr bool LineBoxIntersection(const Box& box, const Vector3& start, const Vector3& end) noexcept
    {
        float minTime = 0.0f;
        float maxTime = 1.0f;
        const Vector3 direction = end - start;

        return Detail::ClipSegmentAxis(start.X(), direction.X(), box.Min().X(), box.Max().X(), minTime, maxTime)
            && Detail::ClipSegmentAxis(start.Y(), direction.Y(), box.Min().Y(), box.Max().Y(), minTime, maxTime)
            && Detail::ClipSegmentAxis(start.Z(), direction.Z(), box.Min().Z(), box.Max().Z(), minTime, maxTime);
    }

    constexpr bool LineBoxIntersection(const Box& box, const Vector3& start, const Vector3& end, const Vector3&) noexcept
    {
        return LineBoxIntersection(box, start, end);
    }

    inline bool LineSphereIntersection(
        const Vector3& start,
        const Vector3& direction,
        float length,
        const Vector3& origin,
        float radius) noexcept
    {
        const Vector3 normalizedDirection = direction.Normalized();
        if (normalizedDirection.IsNearlyZero() || length < 0.0f)
        {
            return false;
        }

        const Vector3 closestPoint = ClosestPointOnSegment(origin, start, start + (normalizedDirection * length));
        return (origin - closestPoint).LengthSquared() <= (radius * radius);
    }

    inline RaycastHit RaycastPlane(
        const Ray& ray,
        const Plane& plane,
        float maxDistance = std::numeric_limits<float>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < 0.0f)
        {
            return {};
        }

        const float denominator = plane.Normal().Dot(ray.Direction());
        if (Ant::Math::IsNearlyZero(denominator, SmallNumber))
        {
            return {};
        }

        const float time = -plane.SignedDistanceTo(ray.Origin()) / denominator;
        if (time < 0.0f || time > maxDistance)
        {
            return {};
        }

        return Detail::MakeRaycastHit(time, ray.PointAt(time), plane.Normal());
    }

    inline RaycastHit RaycastSphere(
        const Ray& ray,
        const Sphere& sphere,
        float maxDistance = std::numeric_limits<float>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < 0.0f)
        {
            return {};
        }

        const Vector3 toOrigin = ray.Origin() - sphere.Center();
        const float radiusSquared = sphere.Radius() * sphere.Radius();
        const float outsideDistanceSquared = toOrigin.LengthSquared() - radiusSquared;
        if (outsideDistanceSquared <= 0.0f)
        {
            const Vector3 normal = toOrigin.IsNearlyZero() ? Vector3(1.0f, 0.0f, 0.0f) : toOrigin.Normalized();
            return Detail::MakeRaycastHit(0.0f, ray.Origin(), normal);
        }

        const float projectedOrigin = toOrigin.Dot(ray.Direction());
        if (projectedOrigin > 0.0f)
        {
            return {};
        }

        const float discriminant = (projectedOrigin * projectedOrigin) - outsideDistanceSquared;
        if (discriminant < 0.0f)
        {
            return {};
        }

        const float time = -projectedOrigin - std::sqrt(discriminant);
        if (time < 0.0f || time > maxDistance)
        {
            return {};
        }

        const Vector3 point = ray.PointAt(time);
        const Vector3 normal = (point - sphere.Center()).Normalized();
        return Detail::MakeRaycastHit(time, point, normal.IsNearlyZero() ? Vector3(1.0f, 0.0f, 0.0f) : normal);
    }

    inline RaycastHit RaycastBox(
        const Ray& ray,
        const Box& box,
        float maxDistance = std::numeric_limits<float>::max()) noexcept
    {
        if (ray.Direction().IsNearlyZero() || maxDistance < 0.0f)
        {
            return {};
        }

        const Box normalizedBox = Detail::NormalizeBox(box);
        float enterTime = 0.0f;
        float exitTime = maxDistance;
        Vector3 enterNormal = Vector3::Zero();
        Vector3 exitNormal = Vector3::Zero();

        const bool intersects = Detail::RaycastBoxAxis(
                                    ray.Origin().X(),
                                    ray.Direction().X(),
                                    normalizedBox.Min().X(),
                                    normalizedBox.Max().X(),
                                    Vector3(-1.0f, 0.0f, 0.0f),
                                    Vector3(1.0f, 0.0f, 0.0f),
                                    enterTime,
                                    exitTime,
                                    enterNormal,
                                    exitNormal)
            && Detail::RaycastBoxAxis(
                ray.Origin().Y(),
                ray.Direction().Y(),
                normalizedBox.Min().Y(),
                normalizedBox.Max().Y(),
                Vector3(0.0f, -1.0f, 0.0f),
                Vector3(0.0f, 1.0f, 0.0f),
                enterTime,
                exitTime,
                enterNormal,
                exitNormal)
            && Detail::RaycastBoxAxis(
                ray.Origin().Z(),
                ray.Direction().Z(),
                normalizedBox.Min().Z(),
                normalizedBox.Max().Z(),
                Vector3(0.0f, 0.0f, -1.0f),
                Vector3(0.0f, 0.0f, 1.0f),
                enterTime,
                exitTime,
                enterNormal,
                exitNormal);

        if (!intersects || enterTime > maxDistance || exitTime < 0.0f)
        {
            return {};
        }

        if (normalizedBox.Contains(ray.Origin()))
        {
            return Detail::MakeRaycastHit(0.0f, ray.Origin(), exitNormal);
        }

        return Detail::MakeRaycastHit(enterTime, ray.PointAt(enterTime), enterNormal);
    }

    inline RaycastHit RaycastTriangle(
        const Ray& ray,
        const Vector3& a,
        const Vector3& b,
        const Vector3& c,
        float maxDistance = std::numeric_limits<float>::max()) noexcept
    {
        const Vector3 normal = (b - a).Cross(c - a).Normalized();
        if (normal.IsNearlyZero())
        {
            return {};
        }

        RaycastHit planeHit = RaycastPlane(ray, Plane(a, normal), maxDistance);
        if (!planeHit.Hit || !Detail::PointInTriangle(planeHit.Point, a, b, c))
        {
            return {};
        }

        planeHit.Normal = normal;
        return planeHit;
    }

    inline bool SegmentTriangleIntersection(
        const Vector3& startPoint,
        const Vector3& endPoint,
        const Vector3& a,
        const Vector3& b,
        const Vector3& c,
        Vector3& outIntersectPoint,
        Vector3& outTriangleNormal) noexcept
    {
        const Vector3 normal = (b - a).Cross(c - a).Normalized();
        if (normal.IsNearlyZero())
        {
            return false;
        }

        const Plane plane(a, normal);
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
