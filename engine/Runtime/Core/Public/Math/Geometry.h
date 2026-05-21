#pragma once

#include "Math/RealTypes.h"
#include "Math/Vector.h"

namespace Ant::Math
{
    template <SupportedReal T>
    class TRay
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TRay() noexcept = default;
        TRay(const TVector3<T>& origin, const TVector3<T>& direction) noexcept
            : m_Origin(origin)
        {
            const T length = direction.Length();
            m_Direction = RealNearlyZero(length, RealTraits<T>::SmallNumber) ? TVector3<T>::Zero() : (direction / length);
        }

        constexpr const TVector3<T>& Origin() const noexcept { return m_Origin; }
        constexpr const TVector3<T>& Direction() const noexcept { return m_Direction; }

        constexpr TVector3<T> PointAt(T distance) const noexcept
        {
            return m_Origin + (m_Direction * distance);
        }

        template <SupportedReal U>
        TRay<U> Cast() const noexcept
        {
            return TRay<U>(m_Origin.template Cast<U>(), m_Direction.template Cast<U>());
        }

    private:
        TVector3<T> m_Origin = TVector3<T>::Zero();
        TVector3<T> m_Direction = TVector3<T>::Zero();
    };

    template <SupportedReal T>
    class TPlane
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TPlane() noexcept = default;

        TPlane(const TVector3<T>& normal, T distance) noexcept
        {
            const T length = normal.Length();
            if (RealNearlyZero(length, RealTraits<T>::SmallNumber))
            {
                m_Normal = TVector3<T>::Zero();
                m_Distance = T{};
                return;
            }

            m_Normal = normal / length;
            m_Distance = distance / length;
        }

        TPlane(const TVector3<T>& point, const TVector3<T>& normal) noexcept
            : TPlane(normal, -normal.Dot(point))
        {
        }

        constexpr const TVector3<T>& Normal() const noexcept { return m_Normal; }
        constexpr T Distance() const noexcept { return m_Distance; }

        constexpr T SignedDistanceTo(const TVector3<T>& point) const noexcept
        {
            return m_Normal.Dot(point) + m_Distance;
        }

        constexpr TVector3<T> ProjectPoint(const TVector3<T>& point) const noexcept
        {
            return point - (m_Normal * SignedDistanceTo(point));
        }

        constexpr bool IsNearlyEqual(const TPlane& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return m_Normal.IsNearlyEqual(other.m_Normal, tolerance)
                && Ant::Math::RealNearlyEqual(m_Distance, other.m_Distance, tolerance);
        }

        template <SupportedReal U>
        TPlane<U> Cast() const noexcept
        {
            return TPlane<U>(m_Normal.template Cast<U>(), static_cast<U>(m_Distance));
        }

    private:
        TVector3<T> m_Normal = TVector3<T>::Zero();
        T m_Distance = T{};
    };

    template <SupportedReal T>
    class TSphere
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TSphere() noexcept = default;
        constexpr TSphere(const TVector3<T>& center, T radius) noexcept
            : m_Center(center)
            , m_Radius(Max(T{}, radius))
        {
        }

        constexpr const TVector3<T>& Center() const noexcept { return m_Center; }
        constexpr T Radius() const noexcept { return m_Radius; }

        constexpr bool Contains(const TVector3<T>& point) const noexcept
        {
            return (point - m_Center).LengthSquared() <= (m_Radius * m_Radius);
        }

        constexpr bool Intersects(const TSphere& other) const noexcept
        {
            const T radiusSum = m_Radius + other.m_Radius;
            return (other.m_Center - m_Center).LengthSquared() <= (radiusSum * radiusSum);
        }

        T DistanceTo(const TVector3<T>& point) const noexcept
        {
            return Max(T{}, m_Center.DistanceTo(point) - m_Radius);
        }

        constexpr TSphere Expanded(T amount) const noexcept
        {
            return TSphere(m_Center, Max(T{}, m_Radius + amount));
        }

        template <SupportedReal U>
        constexpr TSphere<U> Cast() const noexcept
        {
            return TSphere<U>(m_Center.template Cast<U>(), static_cast<U>(m_Radius));
        }

    private:
        TVector3<T> m_Center = TVector3<T>::Zero();
        T m_Radius = T{};
    };

    template <SupportedReal T>
    class TBox
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TBox() noexcept = default;
        constexpr TBox(const TVector3<T>& min, const TVector3<T>& max) noexcept
            : m_Min(min)
            , m_Max(max)
        {
        }

        constexpr const TVector3<T>& Min() const noexcept { return m_Min; }
        constexpr const TVector3<T>& Max() const noexcept { return m_Max; }

        constexpr TVector3<T> Center() const noexcept
        {
            return (m_Min + m_Max) * T{ 0.5 };
        }

        constexpr TVector3<T> Extents() const noexcept
        {
            return (m_Max - m_Min) * T{ 0.5 };
        }

        constexpr bool Contains(const TVector3<T>& point) const noexcept
        {
            return point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y()
                && point.Z() >= m_Min.Z() && point.Z() <= m_Max.Z();
        }

        constexpr bool Contains(const TBox& other) const noexcept
        {
            return Contains(other.m_Min) && Contains(other.m_Max);
        }

        constexpr bool Intersects(const TBox& other) const noexcept
        {
            return m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y()
                && m_Min.Z() <= other.m_Max.Z() && m_Max.Z() >= other.m_Min.Z();
        }

        constexpr TBox Expanded(T amount) const noexcept
        {
            const TVector3<T> expansion(amount, amount, amount);
            return TBox(m_Min - expansion, m_Max + expansion);
        }

        constexpr void Include(const TVector3<T>& point) noexcept
        {
            m_Min = TVector3<T>(
                Ant::Math::Min(m_Min.X(), point.X()),
                Ant::Math::Min(m_Min.Y(), point.Y()),
                Ant::Math::Min(m_Min.Z(), point.Z()));
            m_Max = TVector3<T>(
                Ant::Math::Max(m_Max.X(), point.X()),
                Ant::Math::Max(m_Max.Y(), point.Y()),
                Ant::Math::Max(m_Max.Z(), point.Z()));
        }

        template <SupportedReal U>
        constexpr TBox<U> Cast() const noexcept
        {
            return TBox<U>(m_Min.template Cast<U>(), m_Max.template Cast<U>());
        }

        static constexpr TBox FromCenterExtents(const TVector3<T>& center, const TVector3<T>& extents) noexcept
        {
            return TBox(center - extents, center + extents);
        }

    private:
        TVector3<T> m_Min = TVector3<T>::Zero();
        TVector3<T> m_Max = TVector3<T>::Zero();
    };

    using Ray = TRay<WorldReal>;
    using Rayf = TRay<RenderReal>;
    using Rayd = TRay<double>;

    using Plane = TPlane<WorldReal>;
    using Planef = TPlane<RenderReal>;
    using Planed = TPlane<double>;

    using Sphere = TSphere<WorldReal>;
    using Spheref = TSphere<RenderReal>;
    using Sphered = TSphere<double>;

    using Box = TBox<WorldReal>;
    using Boxf = TBox<RenderReal>;
    using Boxd = TBox<double>;

    template <SupportedReal T>
    inline TVector3<T> TVector3<T>::PointPlaneProject(const TVector3<T>& point, const TPlane<T>& plane) noexcept
    {
        return plane.ProjectPoint(point);
    }

    template <SupportedReal T>
    inline TVector3<T> TVector3<T>::MirrorByPlane(const TPlane<T>& plane) const noexcept
    {
        return *this - (plane.Normal() * (T{ 2 } * plane.SignedDistanceTo(*this)));
    }
}
