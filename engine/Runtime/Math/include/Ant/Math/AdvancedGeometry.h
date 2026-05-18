#pragma once

#include <Ant/Math/Bounds.h>
#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    namespace Detail
    {
        constexpr Vector3 VectorMin(const Vector3& a, const Vector3& b) noexcept
        {
            return Vector3(
                Ant::Math::Min(a.X(), b.X()),
                Ant::Math::Min(a.Y(), b.Y()),
                Ant::Math::Min(a.Z(), b.Z()));
        }

        constexpr Vector3 VectorMax(const Vector3& a, const Vector3& b) noexcept
        {
            return Vector3(
                Ant::Math::Max(a.X(), b.X()),
                Ant::Math::Max(a.Y(), b.Y()),
                Ant::Math::Max(a.Z(), b.Z()));
        }

        constexpr Vector3 VectorAbs(const Vector3& value) noexcept
        {
            return Vector3(
                Ant::Math::Abs(value.X()),
                Ant::Math::Abs(value.Y()),
                Ant::Math::Abs(value.Z()));
        }

        constexpr Vector3 ClosestPointOnSegment(const Vector3& point, const Vector3& start, const Vector3& end) noexcept
        {
            const Vector3 segment = end - start;
            const float lengthSquared = segment.LengthSquared();
            if (Ant::Math::IsNearlyZero(lengthSquared, SmallNumber))
            {
                return start;
            }

            const float alpha = Ant::Math::Clamp((point - start).Dot(segment) / lengthSquared, 0.0f, 1.0f);
            return start + (segment * alpha);
        }
    }

    class LineSegment
    {
    public:
        constexpr LineSegment() noexcept = default;
        constexpr LineSegment(const Vector3& start, const Vector3& end) noexcept
            : m_Start(start)
            , m_End(end)
        {
        }

        constexpr const Vector3& Start() const noexcept { return m_Start; }
        constexpr const Vector3& End() const noexcept { return m_End; }

        constexpr Vector3 Delta() const noexcept
        {
            return m_End - m_Start;
        }

        constexpr float LengthSquared() const noexcept
        {
            return Delta().LengthSquared();
        }

        float Length() const noexcept
        {
            return Delta().Length();
        }

        Vector3 Direction() const noexcept
        {
            const float length = Length();
            return Ant::Math::IsNearlyZero(length, SmallNumber) ? Vector3::Zero() : (Delta() / length);
        }

        constexpr Vector3 PointAt(float alpha) const noexcept
        {
            return m_Start + ((m_End - m_Start) * alpha);
        }

        constexpr Vector3 ClosestPointTo(const Vector3& point) const noexcept
        {
            return Detail::ClosestPointOnSegment(point, m_Start, m_End);
        }

        constexpr Box Bounds() const noexcept
        {
            return Box(Detail::VectorMin(m_Start, m_End), Detail::VectorMax(m_Start, m_End));
        }

    private:
        Vector3 m_Start = Vector3::Zero();
        Vector3 m_End = Vector3::Zero();
    };

    class Triangle
    {
    public:
        constexpr Triangle() noexcept = default;
        constexpr Triangle(const Vector3& a, const Vector3& b, const Vector3& c) noexcept
            : m_A(a)
            , m_B(b)
            , m_C(c)
        {
        }

        constexpr const Vector3& A() const noexcept { return m_A; }
        constexpr const Vector3& B() const noexcept { return m_B; }
        constexpr const Vector3& C() const noexcept { return m_C; }

        constexpr Vector3 EdgeAB() const noexcept { return m_B - m_A; }
        constexpr Vector3 EdgeAC() const noexcept { return m_C - m_A; }

        Vector3 Normal() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Normalized();
        }

        float Area() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Length() * 0.5f;
        }

        Ant::Math::Plane ToPlane() const noexcept
        {
            return Ant::Math::Plane(m_A, Normal());
        }

        Ant::Math::Plane Plane() const noexcept
        {
            return ToPlane();
        }

        constexpr Box Bounds() const noexcept
        {
            return Box(
                Detail::VectorMin(Detail::VectorMin(m_A, m_B), m_C),
                Detail::VectorMax(Detail::VectorMax(m_A, m_B), m_C));
        }

    private:
        Vector3 m_A = Vector3::Zero();
        Vector3 m_B = Vector3::Zero();
        Vector3 m_C = Vector3::Zero();
    };

    class Capsule
    {
    public:
        constexpr Capsule() noexcept = default;
        constexpr Capsule(const Vector3& start, const Vector3& end, float radius) noexcept
            : m_Segment(start, end)
            , m_Radius(Ant::Math::Max(0.0f, radius))
        {
        }

        constexpr Capsule(const LineSegment& segment, float radius) noexcept
            : m_Segment(segment)
            , m_Radius(Ant::Math::Max(0.0f, radius))
        {
        }

        constexpr const LineSegment& Segment() const noexcept { return m_Segment; }
        constexpr const Vector3& Start() const noexcept { return m_Segment.Start(); }
        constexpr const Vector3& End() const noexcept { return m_Segment.End(); }
        constexpr float Radius() const noexcept { return m_Radius; }

        constexpr bool Contains(const Vector3& point) const noexcept
        {
            const Vector3 closest = m_Segment.ClosestPointTo(point);
            return (point - closest).LengthSquared() <= (m_Radius * m_Radius);
        }

        constexpr Box Bounds() const noexcept
        {
            return m_Segment.Bounds().Expanded(m_Radius);
        }

    private:
        LineSegment m_Segment;
        float m_Radius = 0.0f;
    };

    class OrientedBox
    {
    public:
        constexpr OrientedBox() noexcept = default;

        OrientedBox(const Vector3& center, const Vector3& extents, const Quaternion& rotation = Quaternion::Identity()) noexcept
            : m_Center(center)
            , m_Extents(
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.X())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.Y())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.Z())))
            , m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Vector3& Center() const noexcept { return m_Center; }
        constexpr const Vector3& Extents() const noexcept { return m_Extents; }
        constexpr const Quaternion& Rotation() const noexcept { return m_Rotation; }

        Vector3 LocalPoint(const Vector3& point) const noexcept
        {
            return m_Rotation.Inversed().RotateVector(point - m_Center);
        }

        Vector3 WorldPoint(const Vector3& localPoint) const noexcept
        {
            return m_Center + m_Rotation.RotateVector(localPoint);
        }

        bool Contains(const Vector3& point, float tolerance = KindaSmallNumber) const noexcept
        {
            const Vector3 local = Detail::VectorAbs(LocalPoint(point));
            return local.X() <= (m_Extents.X() + tolerance)
                && local.Y() <= (m_Extents.Y() + tolerance)
                && local.Z() <= (m_Extents.Z() + tolerance);
        }

        Box Bounds() const noexcept
        {
            const Vector3 first = WorldPoint(Vector3(-m_Extents.X(), -m_Extents.Y(), -m_Extents.Z()));
            Box bounds(first, first);

            bounds.Include(WorldPoint(Vector3(m_Extents.X(), -m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(-m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(-m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(-m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3(m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            return bounds;
        }

    private:
        Vector3 m_Center = Vector3::Zero();
        Vector3 m_Extents = Vector3::Zero();
        Quaternion m_Rotation = Quaternion::Identity();
    };

    class Frustum
    {
    public:
        constexpr Frustum() noexcept = default;

        constexpr Frustum(
            const Plane& left,
            const Plane& right,
            const Plane& bottom,
            const Plane& top,
            const Plane& nearPlane,
            const Plane& farPlane) noexcept
            : m_Left(left)
            , m_Right(right)
            , m_Bottom(bottom)
            , m_Top(top)
            , m_Near(nearPlane)
            , m_Far(farPlane)
        {
        }

        constexpr const Plane& Left() const noexcept { return m_Left; }
        constexpr const Plane& Right() const noexcept { return m_Right; }
        constexpr const Plane& Bottom() const noexcept { return m_Bottom; }
        constexpr const Plane& Top() const noexcept { return m_Top; }
        constexpr const Plane& Near() const noexcept { return m_Near; }
        constexpr const Plane& Far() const noexcept { return m_Far; }

        constexpr bool Contains(const Vector3& point, float tolerance = KindaSmallNumber) const noexcept
        {
            return m_Left.SignedDistanceTo(point) >= -tolerance
                && m_Right.SignedDistanceTo(point) >= -tolerance
                && m_Bottom.SignedDistanceTo(point) >= -tolerance
                && m_Top.SignedDistanceTo(point) >= -tolerance
                && m_Near.SignedDistanceTo(point) >= -tolerance
                && m_Far.SignedDistanceTo(point) >= -tolerance;
        }

        constexpr bool Intersects(const Sphere& sphere, float tolerance = KindaSmallNumber) const noexcept
        {
            const float radius = sphere.Radius() + tolerance;
            return m_Left.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Right.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Bottom.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Top.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Near.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Far.SignedDistanceTo(sphere.Center()) >= -radius;
        }

        constexpr bool Intersects(const Box& box, float tolerance = KindaSmallNumber) const noexcept
        {
            return IntersectsBoxPlane(box, m_Left, tolerance)
                && IntersectsBoxPlane(box, m_Right, tolerance)
                && IntersectsBoxPlane(box, m_Bottom, tolerance)
                && IntersectsBoxPlane(box, m_Top, tolerance)
                && IntersectsBoxPlane(box, m_Near, tolerance)
                && IntersectsBoxPlane(box, m_Far, tolerance);
        }

    private:
        static constexpr bool IntersectsBoxPlane(const Box& box, const Plane& plane, float tolerance) noexcept
        {
            const Vector3& min = box.Min();
            const Vector3& max = box.Max();
            const Vector3 positiveVertex(
                plane.Normal().X() >= 0.0f ? max.X() : min.X(),
                plane.Normal().Y() >= 0.0f ? max.Y() : min.Y(),
                plane.Normal().Z() >= 0.0f ? max.Z() : min.Z());
            return plane.SignedDistanceTo(positiveVertex) >= -tolerance;
        }

        Plane m_Left;
        Plane m_Right;
        Plane m_Bottom;
        Plane m_Top;
        Plane m_Near;
        Plane m_Far;
    };
}
