#pragma once

#include "Math/Geometry.h"
#include "Math/MathCommon.h"
#include "Math/Vector.h"

namespace Ant::Math
{
    template <SupportedReal T>
    class TBox2
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector2<T>;

        constexpr TBox2() noexcept = default;

        constexpr TBox2(const VectorType& first, const VectorType& second) noexcept
            : m_Min(
                Ant::Math::Min(first.X(), second.X()),
                Ant::Math::Min(first.Y(), second.Y()))
            , m_Max(
                Ant::Math::Max(first.X(), second.X()),
                Ant::Math::Max(first.Y(), second.Y()))
            , m_IsEmpty(false)
        {
        }

        static constexpr TBox2 Empty() noexcept
        {
            return TBox2();
        }

        constexpr bool IsEmpty() const noexcept
        {
            return m_IsEmpty;
        }

        constexpr const VectorType& Min() const noexcept { return m_Min; }
        constexpr const VectorType& Max() const noexcept { return m_Max; }

        constexpr VectorType Center() const noexcept
        {
            return m_IsEmpty ? VectorType::Zero() : ((m_Min + m_Max) * T{ 0.5 });
        }

        constexpr VectorType Extents() const noexcept
        {
            return m_IsEmpty ? VectorType::Zero() : ((m_Max - m_Min) * T{ 0.5 });
        }

        constexpr bool Contains(const VectorType& point) const noexcept
        {
            return !m_IsEmpty
                && point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y();
        }

        constexpr bool Contains(const TBox2& other) const noexcept
        {
            return other.m_IsEmpty || (!m_IsEmpty && Contains(other.m_Min) && Contains(other.m_Max));
        }

        constexpr bool Intersects(const TBox2& other) const noexcept
        {
            return !m_IsEmpty && !other.m_IsEmpty
                && m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y();
        }

        constexpr TBox2 Intersected(const TBox2& other) const noexcept
        {
            if (!Intersects(other))
            {
                return Empty();
            }

            return FromOrdered(
                VectorType(Ant::Math::Max(m_Min.X(), other.m_Min.X()), Ant::Math::Max(m_Min.Y(), other.m_Min.Y())),
                VectorType(Ant::Math::Min(m_Max.X(), other.m_Max.X()), Ant::Math::Min(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr TBox2 Unioned(const TBox2& other) const noexcept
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
                VectorType(Ant::Math::Min(m_Min.X(), other.m_Min.X()), Ant::Math::Min(m_Min.Y(), other.m_Min.Y())),
                VectorType(Ant::Math::Max(m_Max.X(), other.m_Max.X()), Ant::Math::Max(m_Max.Y(), other.m_Max.Y())));
        }

        constexpr TBox2 Expanded(T amount) const noexcept
        {
            if (m_IsEmpty)
            {
                return Empty();
            }

            const VectorType expansion(amount, amount);
            return FromOrdered(m_Min - expansion, m_Max + expansion);
        }

        constexpr void Include(const VectorType& point) noexcept
        {
            if (m_IsEmpty)
            {
                m_Min = point;
                m_Max = point;
                m_IsEmpty = false;
                return;
            }

            m_Min = VectorType(
                Ant::Math::Min(m_Min.X(), point.X()),
                Ant::Math::Min(m_Min.Y(), point.Y()));
            m_Max = VectorType(
                Ant::Math::Max(m_Max.X(), point.X()),
                Ant::Math::Max(m_Max.Y(), point.Y()));
        }

    private:
        static constexpr TBox2 FromOrdered(const VectorType& min, const VectorType& max) noexcept
        {
            if (max.X() < min.X() || max.Y() < min.Y())
            {
                return Empty();
            }

            TBox2 box;
            box.m_Min = min;
            box.m_Max = max;
            box.m_IsEmpty = false;
            return box;
        }

        VectorType m_Min = VectorType::Zero();
        VectorType m_Max = VectorType::Zero();
        bool m_IsEmpty = true;
    };

    template <SupportedReal T, SupportedReal TExtent = T>
    class TBoxSphereBounds
    {
    public:
        using RealType = T;
        using ExtentRealType = TExtent;
        using ValueType = T;
        using ExtentValueType = TExtent;
        using VectorType = TVector3<T>;
        using ExtentVectorType = TVector3<TExtent>;

        constexpr TBoxSphereBounds() noexcept = default;

        constexpr TBoxSphereBounds(const VectorType& origin, const ExtentVectorType& boxExtent, TExtent sphereRadius) noexcept
            : m_Origin(origin)
            , m_BoxExtent(
                Ant::Math::Max(TExtent{}, Ant::Math::Abs(boxExtent.X())),
                Ant::Math::Max(TExtent{}, Ant::Math::Abs(boxExtent.Y())),
                Ant::Math::Max(TExtent{}, Ant::Math::Abs(boxExtent.Z())))
            , m_SphereRadius(Ant::Math::Max(TExtent{}, sphereRadius))
        {
        }

        constexpr const VectorType& Origin() const noexcept { return m_Origin; }
        constexpr const ExtentVectorType& BoxExtent() const noexcept { return m_BoxExtent; }
        constexpr TExtent SphereRadius() const noexcept { return m_SphereRadius; }

        constexpr TBox<T> ToBox() const noexcept
        {
            return TBox<T>::FromCenterExtents(m_Origin, m_BoxExtent.template Cast<T>());
        }

        constexpr TSphere<T> ToSphere() const noexcept
        {
            return TSphere<T>(m_Origin, static_cast<T>(m_SphereRadius));
        }

        constexpr bool Contains(const VectorType& point) const noexcept
        {
            return ToBox().Contains(point) && ToSphere().Contains(point);
        }

        constexpr bool Intersects(const TBoxSphereBounds& other) const noexcept
        {
            return ToBox().Intersects(other.ToBox()) || ToSphere().Intersects(other.ToSphere());
        }

        constexpr TBoxSphereBounds Expanded(TExtent amount) const noexcept
        {
            const TExtent clampedRadius = Ant::Math::Max(TExtent{}, m_SphereRadius + amount);
            const ExtentVectorType expandedExtent(
                Ant::Math::Max(TExtent{}, m_BoxExtent.X() + amount),
                Ant::Math::Max(TExtent{}, m_BoxExtent.Y() + amount),
                Ant::Math::Max(TExtent{}, m_BoxExtent.Z() + amount));
            return TBoxSphereBounds(m_Origin, expandedExtent, clampedRadius);
        }

        static constexpr TBoxSphereBounds FromBox(const TBox<T>& box) noexcept
        {
            const ExtentVectorType extents = box.Extents().template Cast<TExtent>();
            return TBoxSphereBounds(box.Center(), extents, extents.Length());
        }

        static constexpr TBoxSphereBounds FromSphere(const TSphere<T>& sphere) noexcept
        {
            const TExtent radius = static_cast<TExtent>(sphere.Radius());
            const ExtentVectorType extents(radius, radius, radius);
            return TBoxSphereBounds(sphere.Center(), extents, radius);
        }

    private:
        VectorType m_Origin = VectorType::Zero();
        ExtentVectorType m_BoxExtent = ExtentVectorType::Zero();
        TExtent m_SphereRadius = TExtent{};
    };

    template <SupportedReal T, SupportedReal TExtent = T>
    using TBounds = TBoxSphereBounds<T, TExtent>;

    using Box2D = TBox2<WorldReal>;
    using Box2Df = TBox2<RenderReal>;
    using Box2Dd = TBox2<double>;

    using BoxSphereBounds = TBoxSphereBounds<WorldReal>;
    using BoxSphereBounds3f = TBoxSphereBounds<RenderReal>;
    using BoxSphereBounds3d = TBoxSphereBounds<double>;
    using CompactBoxSphereBounds3d = TBoxSphereBounds<double, float>;

    using Bounds = TBounds<WorldReal>;
    using Bounds3f = TBounds<RenderReal>;
    using Bounds3d = TBounds<double>;
    using CompactBounds3d = TBounds<double, float>;
}
