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
        constexpr Vector3f VectorMin(const Vector3f& a, const Vector3f& b) noexcept
        {
            return Vector3f(
                Ant::Math::Min(a.X(), b.X()),
                Ant::Math::Min(a.Y(), b.Y()),
                Ant::Math::Min(a.Z(), b.Z()));
        }

        constexpr Vector3f VectorMax(const Vector3f& a, const Vector3f& b) noexcept
        {
            return Vector3f(
                Ant::Math::Max(a.X(), b.X()),
                Ant::Math::Max(a.Y(), b.Y()),
                Ant::Math::Max(a.Z(), b.Z()));
        }

        constexpr Vector3f VectorAbs(const Vector3f& value) noexcept
        {
            return Vector3f(
                Ant::Math::Abs(value.X()),
                Ant::Math::Abs(value.Y()),
                Ant::Math::Abs(value.Z()));
        }

        constexpr Vector3f ClosestPointOnSegment(const Vector3f& point, const Vector3f& start, const Vector3f& end) noexcept
        {
            const Vector3f segment = end - start;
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
        constexpr LineSegment(const Vector3f& start, const Vector3f& end) noexcept
            : m_Start(start)
            , m_End(end)
        {
        }

        constexpr const Vector3f& Start() const noexcept { return m_Start; }
        constexpr const Vector3f& End() const noexcept { return m_End; }

        constexpr Vector3f Delta() const noexcept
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

        Vector3f Direction() const noexcept
        {
            const float length = Length();
            return Ant::Math::IsNearlyZero(length, SmallNumber) ? Vector3f::Zero() : (Delta() / length);
        }

        constexpr Vector3f PointAt(float alpha) const noexcept
        {
            return m_Start + ((m_End - m_Start) * alpha);
        }

        constexpr Vector3f ClosestPointTo(const Vector3f& point) const noexcept
        {
            return Detail::ClosestPointOnSegment(point, m_Start, m_End);
        }

        constexpr Boxf Bounds() const noexcept
        {
            return Boxf(Detail::VectorMin(m_Start, m_End), Detail::VectorMax(m_Start, m_End));
        }

    private:
        Vector3f m_Start = Vector3f::Zero();
        Vector3f m_End = Vector3f::Zero();
    };

    class Triangle
    {
    public:
        constexpr Triangle() noexcept = default;
        constexpr Triangle(const Vector3f& a, const Vector3f& b, const Vector3f& c) noexcept
            : m_A(a)
            , m_B(b)
            , m_C(c)
        {
        }

        constexpr const Vector3f& A() const noexcept { return m_A; }
        constexpr const Vector3f& B() const noexcept { return m_B; }
        constexpr const Vector3f& C() const noexcept { return m_C; }

        constexpr Vector3f EdgeAB() const noexcept { return m_B - m_A; }
        constexpr Vector3f EdgeAC() const noexcept { return m_C - m_A; }

        Vector3f Normal() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Normalized();
        }

        float Area() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Length() * 0.5f;
        }

        Ant::Math::Planef ToPlane() const noexcept
        {
            return Ant::Math::Planef(m_A, Normal());
        }

        Ant::Math::Planef Plane() const noexcept
        {
            return ToPlane();
        }

        constexpr Boxf Bounds() const noexcept
        {
            return Boxf(
                Detail::VectorMin(Detail::VectorMin(m_A, m_B), m_C),
                Detail::VectorMax(Detail::VectorMax(m_A, m_B), m_C));
        }

    private:
        Vector3f m_A = Vector3f::Zero();
        Vector3f m_B = Vector3f::Zero();
        Vector3f m_C = Vector3f::Zero();
    };

    class Capsule
    {
    public:
        constexpr Capsule() noexcept = default;
        constexpr Capsule(const Vector3f& start, const Vector3f& end, float radius) noexcept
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
        constexpr const Vector3f& Start() const noexcept { return m_Segment.Start(); }
        constexpr const Vector3f& End() const noexcept { return m_Segment.End(); }
        constexpr float Radius() const noexcept { return m_Radius; }

        constexpr bool Contains(const Vector3f& point) const noexcept
        {
            const Vector3f closest = m_Segment.ClosestPointTo(point);
            return (point - closest).LengthSquared() <= (m_Radius * m_Radius);
        }

        constexpr Boxf Bounds() const noexcept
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

        OrientedBox(const Vector3f& center, const Vector3f& extents, const Quaternionf& rotation = Quaternionf::Identity()) noexcept
            : m_Center(center)
            , m_Extents(
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.X())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.Y())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(extents.Z())))
            , m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Vector3f& Center() const noexcept { return m_Center; }
        constexpr const Vector3f& Extents() const noexcept { return m_Extents; }
        constexpr const Quaternionf& Rotation() const noexcept { return m_Rotation; }

        Vector3f LocalPoint(const Vector3f& point) const noexcept
        {
            return m_Rotation.Inversed().RotateVector(point - m_Center);
        }

        Vector3f WorldPoint(const Vector3f& localPoint) const noexcept
        {
            return m_Center + m_Rotation.RotateVector(localPoint);
        }

        bool Contains(const Vector3f& point, float tolerance = KindaSmallNumber) const noexcept
        {
            const Vector3f local = Detail::VectorAbs(LocalPoint(point));
            return local.X() <= (m_Extents.X() + tolerance)
                && local.Y() <= (m_Extents.Y() + tolerance)
                && local.Z() <= (m_Extents.Z() + tolerance);
        }

        Boxf Bounds() const noexcept
        {
            const Vector3f first = WorldPoint(Vector3f(-m_Extents.X(), -m_Extents.Y(), -m_Extents.Z()));
            Boxf bounds(first, first);

            bounds.Include(WorldPoint(Vector3f(m_Extents.X(), -m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(-m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(-m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(-m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(Vector3f(m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            return bounds;
        }

    private:
        Vector3f m_Center = Vector3f::Zero();
        Vector3f m_Extents = Vector3f::Zero();
        Quaternionf m_Rotation = Quaternionf::Identity();
    };

    class Frustum
    {
    public:
        constexpr Frustum() noexcept = default;

        constexpr Frustum(
            const Planef& left,
            const Planef& right,
            const Planef& bottom,
            const Planef& top,
            const Planef& nearPlane,
            const Planef& farPlane) noexcept
            : m_Left(left)
            , m_Right(right)
            , m_Bottom(bottom)
            , m_Top(top)
            , m_Near(nearPlane)
            , m_Far(farPlane)
        {
        }

        constexpr const Planef& Left() const noexcept { return m_Left; }
        constexpr const Planef& Right() const noexcept { return m_Right; }
        constexpr const Planef& Bottom() const noexcept { return m_Bottom; }
        constexpr const Planef& Top() const noexcept { return m_Top; }
        constexpr const Planef& Near() const noexcept { return m_Near; }
        constexpr const Planef& Far() const noexcept { return m_Far; }

        constexpr bool Contains(const Vector3f& point, float tolerance = KindaSmallNumber) const noexcept
        {
            return m_Left.SignedDistanceTo(point) >= -tolerance
                && m_Right.SignedDistanceTo(point) >= -tolerance
                && m_Bottom.SignedDistanceTo(point) >= -tolerance
                && m_Top.SignedDistanceTo(point) >= -tolerance
                && m_Near.SignedDistanceTo(point) >= -tolerance
                && m_Far.SignedDistanceTo(point) >= -tolerance;
        }

        constexpr bool Intersects(const Spheref& sphere, float tolerance = KindaSmallNumber) const noexcept
        {
            const float radius = sphere.Radius() + tolerance;
            return m_Left.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Right.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Bottom.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Top.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Near.SignedDistanceTo(sphere.Center()) >= -radius
                && m_Far.SignedDistanceTo(sphere.Center()) >= -radius;
        }

        constexpr bool Intersects(const Boxf& box, float tolerance = KindaSmallNumber) const noexcept
        {
            return IntersectsBoxPlane(box, m_Left, tolerance)
                && IntersectsBoxPlane(box, m_Right, tolerance)
                && IntersectsBoxPlane(box, m_Bottom, tolerance)
                && IntersectsBoxPlane(box, m_Top, tolerance)
                && IntersectsBoxPlane(box, m_Near, tolerance)
                && IntersectsBoxPlane(box, m_Far, tolerance);
        }

    private:
        static constexpr bool IntersectsBoxPlane(const Boxf& box, const Planef& plane, float tolerance) noexcept
        {
            const Vector3f& min = box.Min();
            const Vector3f& max = box.Max();
            const Vector3f positiveVertex(
                plane.Normal().X() >= 0.0f ? max.X() : min.X(),
                plane.Normal().Y() >= 0.0f ? max.Y() : min.Y(),
                plane.Normal().Z() >= 0.0f ? max.Z() : min.Z());
            return plane.SignedDistanceTo(positiveVertex) >= -tolerance;
        }

        Planef m_Left;
        Planef m_Right;
        Planef m_Bottom;
        Planef m_Top;
        Planef m_Near;
        Planef m_Far;
    };
}
