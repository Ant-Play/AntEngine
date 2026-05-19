#pragma once

#include <Ant/Math/Bounds.h>
#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    namespace Detail
    {
        template <SupportedReal T>
        constexpr TVector3<T> VectorMin(const TVector3<T>& a, const TVector3<T>& b) noexcept
        {
            return TVector3<T>(
                Ant::Math::Min(a.X(), b.X()),
                Ant::Math::Min(a.Y(), b.Y()),
                Ant::Math::Min(a.Z(), b.Z()));
        }

        template <SupportedReal T>
        constexpr TVector3<T> VectorMax(const TVector3<T>& a, const TVector3<T>& b) noexcept
        {
            return TVector3<T>(
                Ant::Math::Max(a.X(), b.X()),
                Ant::Math::Max(a.Y(), b.Y()),
                Ant::Math::Max(a.Z(), b.Z()));
        }

        template <SupportedReal T>
        constexpr TVector3<T> VectorAbs(const TVector3<T>& value) noexcept
        {
            return TVector3<T>(
                Ant::Math::Abs(value.X()),
                Ant::Math::Abs(value.Y()),
                Ant::Math::Abs(value.Z()));
        }

        template <SupportedReal T>
        constexpr TVector3<T> ClosestPointOnSegment(const TVector3<T>& point, const TVector3<T>& start, const TVector3<T>& end) noexcept
        {
            const TVector3<T> segment = end - start;
            const T lengthSquared = segment.LengthSquared();
            if (Ant::Math::IsNearlyZero(lengthSquared, RealTraits<T>::SmallNumber))
            {
                return start;
            }

            const T alpha = Ant::Math::Clamp((point - start).Dot(segment) / lengthSquared, T{ 0 }, T{ 1 });
            return start + (segment * alpha);
        }
    }

    template <SupportedReal T>
    class TLineSegment
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using BoxType = TBox<T>;

        constexpr TLineSegment() noexcept = default;
        constexpr TLineSegment(const VectorType& start, const VectorType& end) noexcept
            : m_Start(start)
            , m_End(end)
        {
        }

        constexpr const VectorType& Start() const noexcept { return m_Start; }
        constexpr const VectorType& End() const noexcept { return m_End; }

        constexpr VectorType Delta() const noexcept
        {
            return m_End - m_Start;
        }

        constexpr T LengthSquared() const noexcept
        {
            return Delta().LengthSquared();
        }

        T Length() const noexcept
        {
            return Delta().Length();
        }

        VectorType Direction() const noexcept
        {
            const T length = Length();
            return Ant::Math::IsNearlyZero(length, RealTraits<T>::SmallNumber) ? VectorType::Zero() : (Delta() / length);
        }

        constexpr VectorType PointAt(T alpha) const noexcept
        {
            return m_Start + ((m_End - m_Start) * alpha);
        }

        constexpr VectorType ClosestPointTo(const VectorType& point) const noexcept
        {
            return Detail::ClosestPointOnSegment(point, m_Start, m_End);
        }

        constexpr BoxType Bounds() const noexcept
        {
            return BoxType(Detail::VectorMin(m_Start, m_End), Detail::VectorMax(m_Start, m_End));
        }

    private:
        VectorType m_Start = VectorType::Zero();
        VectorType m_End = VectorType::Zero();
    };

    template <SupportedReal T>
    class TTriangle
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using PlaneType = TPlane<T>;
        using BoxType = TBox<T>;

        constexpr TTriangle() noexcept = default;
        constexpr TTriangle(const VectorType& a, const VectorType& b, const VectorType& c) noexcept
            : m_A(a)
            , m_B(b)
            , m_C(c)
        {
        }

        constexpr const VectorType& A() const noexcept { return m_A; }
        constexpr const VectorType& B() const noexcept { return m_B; }
        constexpr const VectorType& C() const noexcept { return m_C; }

        constexpr VectorType EdgeAB() const noexcept { return m_B - m_A; }
        constexpr VectorType EdgeAC() const noexcept { return m_C - m_A; }

        VectorType Normal() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Normalized();
        }

        T Area() const noexcept
        {
            return EdgeAB().Cross(EdgeAC()).Length() * T{ 0.5 };
        }

        PlaneType ToPlane() const noexcept
        {
            return PlaneType(m_A, Normal());
        }

        PlaneType Plane() const noexcept
        {
            return ToPlane();
        }

        constexpr BoxType Bounds() const noexcept
        {
            return BoxType(
                Detail::VectorMin(Detail::VectorMin(m_A, m_B), m_C),
                Detail::VectorMax(Detail::VectorMax(m_A, m_B), m_C));
        }

    private:
        VectorType m_A = VectorType::Zero();
        VectorType m_B = VectorType::Zero();
        VectorType m_C = VectorType::Zero();
    };

    template <SupportedReal T>
    class TCapsule
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using SegmentType = TLineSegment<T>;
        using BoxType = TBox<T>;

        constexpr TCapsule() noexcept = default;
        constexpr TCapsule(const VectorType& start, const VectorType& end, T radius) noexcept
            : m_Segment(start, end)
            , m_Radius(Ant::Math::Max(T{ 0 }, radius))
        {
        }

        constexpr TCapsule(const SegmentType& segment, T radius) noexcept
            : m_Segment(segment)
            , m_Radius(Ant::Math::Max(T{ 0 }, radius))
        {
        }

        constexpr const SegmentType& Segment() const noexcept { return m_Segment; }
        constexpr const VectorType& Start() const noexcept { return m_Segment.Start(); }
        constexpr const VectorType& End() const noexcept { return m_Segment.End(); }
        constexpr T Radius() const noexcept { return m_Radius; }

        constexpr bool Contains(const VectorType& point) const noexcept
        {
            const VectorType closest = m_Segment.ClosestPointTo(point);
            return (point - closest).LengthSquared() <= (m_Radius * m_Radius);
        }

        constexpr BoxType Bounds() const noexcept
        {
            return m_Segment.Bounds().Expanded(m_Radius);
        }

    private:
        SegmentType m_Segment;
        T m_Radius = T{ 0 };
    };

    template <SupportedReal T>
    class TOrientedBox
    {
    public:
        using FReal = T;
        using VectorType = TVector3<T>;
        using QuaternionType = TQuat<T>;
        using BoxType = TBox<T>;

        constexpr TOrientedBox() noexcept = default;

        TOrientedBox(const VectorType& center, const VectorType& extents, const QuaternionType& rotation = QuaternionType::Identity()) noexcept
            : m_Center(center)
            , m_Extents(
                Ant::Math::Max(T{ 0 }, Ant::Math::Abs(extents.X())),
                Ant::Math::Max(T{ 0 }, Ant::Math::Abs(extents.Y())),
                Ant::Math::Max(T{ 0 }, Ant::Math::Abs(extents.Z())))
            , m_Rotation(rotation.Normalized())
        {
        }

        constexpr const VectorType& Center() const noexcept { return m_Center; }
        constexpr const VectorType& Extents() const noexcept { return m_Extents; }
        constexpr const QuaternionType& Rotation() const noexcept { return m_Rotation; }

        VectorType LocalPoint(const VectorType& point) const noexcept
        {
            return m_Rotation.Inversed().RotateVector(point - m_Center);
        }

        VectorType WorldPoint(const VectorType& localPoint) const noexcept
        {
            return m_Center + m_Rotation.RotateVector(localPoint);
        }

        bool Contains(const VectorType& point, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            const VectorType local = Detail::VectorAbs(LocalPoint(point));
            return local.X() <= (m_Extents.X() + tolerance)
                && local.Y() <= (m_Extents.Y() + tolerance)
                && local.Z() <= (m_Extents.Z() + tolerance);
        }

        BoxType Bounds() const noexcept
        {
            const VectorType first = WorldPoint(VectorType(-m_Extents.X(), -m_Extents.Y(), -m_Extents.Z()));
            BoxType bounds(first, first);

            bounds.Include(WorldPoint(VectorType(m_Extents.X(), -m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(-m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(m_Extents.X(), m_Extents.Y(), -m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(-m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(m_Extents.X(), -m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(-m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            bounds.Include(WorldPoint(VectorType(m_Extents.X(), m_Extents.Y(), m_Extents.Z())));
            return bounds;
        }

    private:
        VectorType m_Center = VectorType::Zero();
        VectorType m_Extents = VectorType::Zero();
        QuaternionType m_Rotation = QuaternionType::Identity();
    };

    using LineSegment = TLineSegment<WorldReal>;
    using LineSegmentf = TLineSegment<RenderReal>;
    using LineSegmentd = TLineSegment<double>;

    using Triangle = TTriangle<WorldReal>;
    using Trianglef = TTriangle<RenderReal>;
    using Triangled = TTriangle<double>;

    using Capsule = TCapsule<WorldReal>;
    using Capsulef = TCapsule<RenderReal>;
    using Capsuled = TCapsule<double>;

    using OrientedBox = TOrientedBox<WorldReal>;
    using OrientedBoxf = TOrientedBox<RenderReal>;
    using OrientedBoxd = TOrientedBox<double>;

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
