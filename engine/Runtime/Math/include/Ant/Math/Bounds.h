#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    class Box2D
    {
    public:
        constexpr Box2D() noexcept = default;

        constexpr Box2D(const Vector2f& first, const Vector2f& second) noexcept
            : m_Min(
                Ant::Math::Min(first.X(), second.X()),
                Ant::Math::Min(first.Y(), second.Y()))
            , m_Max(
                Ant::Math::Max(first.X(), second.X()),
                Ant::Math::Max(first.Y(), second.Y()))
            , m_IsEmpty(false)
        {
        }

        static constexpr Box2D Empty() noexcept
        {
            return Box2D();
        }

        constexpr bool IsEmpty() const noexcept
        {
            return m_IsEmpty;
        }

        constexpr const Vector2f& Min() const noexcept { return m_Min; }
        constexpr const Vector2f& Max() const noexcept { return m_Max; }

        constexpr Vector2f Center() const noexcept
        {
            return m_IsEmpty ? Vector2f::Zero() : ((m_Min + m_Max) * 0.5f);
        }

        constexpr Vector2f Extents() const noexcept
        {
            return m_IsEmpty ? Vector2f::Zero() : ((m_Max - m_Min) * 0.5f);
        }

        constexpr bool Contains(const Vector2f& point) const noexcept
        {
            return !m_IsEmpty
                && point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y();
        }

        constexpr bool Contains(const Box2D& other) const noexcept
        {
            return other.m_IsEmpty || (!m_IsEmpty && Contains(other.m_Min) && Contains(other.m_Max));
        }

        constexpr bool Intersects(const Box2D& other) const noexcept
        {
            return !m_IsEmpty && !other.m_IsEmpty
                && m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y();
        }

        constexpr Box2D Intersected(const Box2D& other) const noexcept
        {
            if (!Intersects(other))
            {
                return Empty();
            }

            return FromOrdered(
                Vector2f(Ant::Math::Max(m_Min.X(), other.m_Min.X()), Ant::Math::Max(m_Min.Y(), other.m_Min.Y())),
                Vector2f(Ant::Math::Min(m_Max.X(), other.m_Max.X()), Ant::Math::Min(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr Box2D Unioned(const Box2D& other) const noexcept
        {
            if (m_IsEmpty)
            {
                return other;
            }

            if (other.m_IsEmpty)
            {
                return *this;
            }

            return FromOrdered(
                Vector2f(Ant::Math::Min(m_Min.X(), other.m_Min.X()), Ant::Math::Min(m_Min.Y(), other.m_Min.Y())),
                Vector2f(Ant::Math::Max(m_Max.X(), other.m_Max.X()), Ant::Math::Max(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr Box2D Expanded(float amount) const noexcept
        {
            if (m_IsEmpty)
            {
                return Empty();
            }

            const Vector2f expansion(amount, amount);
            return FromOrdered(m_Min - expansion, m_Max + expansion);
        }

        constexpr void Include(const Vector2f& point) noexcept
        {
            if (m_IsEmpty)
            {
                m_Min = point;
                m_Max = point;
                m_IsEmpty = false;
                return;
            }

            m_Min = Vector2f(
                Ant::Math::Min(m_Min.X(), point.X()),
                Ant::Math::Min(m_Min.Y(), point.Y()));
            m_Max = Vector2f(
                Ant::Math::Max(m_Max.X(), point.X()),
                Ant::Math::Max(m_Max.Y(), point.Y()));
        }

    private:
        static constexpr Box2D FromOrdered(const Vector2f& min, const Vector2f& max) noexcept
        {
            if (max.X() < min.X() || max.Y() < min.Y())
            {
                return Empty();
            }

            Box2D box;
            box.m_Min = min;
            box.m_Max = max;
            box.m_IsEmpty = false;
            return box;
        }

        Vector2f m_Min = Vector2f::Zero();
        Vector2f m_Max = Vector2f::Zero();
        bool m_IsEmpty = true;
    };

    class BoxSphereBounds
    {
    public:
        constexpr BoxSphereBounds() noexcept = default;

        constexpr BoxSphereBounds(const Vector3f& origin, const Vector3f& boxExtent, float sphereRadius) noexcept
            : m_Origin(origin)
            , m_BoxExtent(
                Ant::Math::Max(0.0f, Ant::Math::Abs(boxExtent.X())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(boxExtent.Y())),
                Ant::Math::Max(0.0f, Ant::Math::Abs(boxExtent.Z())))
            , m_SphereRadius(Ant::Math::Max(0.0f, sphereRadius))
        {
        }

        constexpr const Vector3f& Origin() const noexcept { return m_Origin; }
        constexpr const Vector3f& BoxExtent() const noexcept { return m_BoxExtent; }
        constexpr float SphereRadius() const noexcept { return m_SphereRadius; }

        constexpr Boxf ToBox() const noexcept
        {
            return Boxf::FromCenterExtents(m_Origin, m_BoxExtent);
        }

        constexpr Spheref ToSphere() const noexcept
        {
            return Spheref(m_Origin, m_SphereRadius);
        }

        constexpr bool Contains(const Vector3f& point) const noexcept
        {
            return ToBox().Contains(point) && ToSphere().Contains(point);
        }

        constexpr bool Intersects(const BoxSphereBounds& other) const noexcept
        {
            return ToBox().Intersects(other.ToBox()) || ToSphere().Intersects(other.ToSphere());
        }

        constexpr BoxSphereBounds Expanded(float amount) const noexcept
        {
            const float clampedRadius = Ant::Math::Max(0.0f, m_SphereRadius + amount);
            const Vector3f expandedExtent(
                Ant::Math::Max(0.0f, m_BoxExtent.X() + amount),
                Ant::Math::Max(0.0f, m_BoxExtent.Y() + amount),
                Ant::Math::Max(0.0f, m_BoxExtent.Z() + amount));
            return BoxSphereBounds(m_Origin, expandedExtent, clampedRadius);
        }

        static BoxSphereBounds FromBox(const Boxf& box) noexcept
        {
            const Vector3f extents = box.Extents();
            return BoxSphereBounds(box.Center(), extents, extents.Length());
        }

        static constexpr BoxSphereBounds FromSphere(const Spheref& sphere) noexcept
        {
            const Vector3f extents(sphere.Radius(), sphere.Radius(), sphere.Radius());
            return BoxSphereBounds(sphere.Center(), extents, sphere.Radius());
        }

    private:
        Vector3f m_Origin = Vector3f::Zero();
        Vector3f m_BoxExtent = Vector3f::Zero();
        float m_SphereRadius = 0.0f;
    };
}
