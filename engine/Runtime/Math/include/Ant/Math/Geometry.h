#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    class Ray
    {
    public:
        constexpr Ray() noexcept = default;
        Ray(const Vector3& origin, const Vector3& direction) noexcept
            : m_Origin(origin)
        {
            const float length = direction.Length();
            m_Direction = IsNearlyZero(length, SmallNumber) ? Vector3::Zero() : (direction / length);
        }

        constexpr const Vector3& Origin() const noexcept { return m_Origin; }
        constexpr const Vector3& Direction() const noexcept { return m_Direction; }

        constexpr Vector3 PointAt(float distance) const noexcept
        {
            return m_Origin + (m_Direction * distance);
        }

    private:
        Vector3 m_Origin = Vector3::Zero();
        Vector3 m_Direction = Vector3::Zero();
    };

    class Plane
    {
    public:
        constexpr Plane() noexcept = default;

        Plane(const Vector3& normal, float distance) noexcept
        {
            const float length = normal.Length();
            if (IsNearlyZero(length, SmallNumber))
            {
                m_Normal = Vector3::Zero();
                m_Distance = 0.0f;
                return;
            }

            m_Normal = normal / length;
            m_Distance = distance / length;
        }

        Plane(const Vector3& point, const Vector3& normal) noexcept
            : Plane(normal, -normal.Dot(point))
        {
        }

        constexpr const Vector3& Normal() const noexcept { return m_Normal; }
        constexpr float Distance() const noexcept { return m_Distance; }

        constexpr float SignedDistanceTo(const Vector3& point) const noexcept
        {
            return m_Normal.Dot(point) + m_Distance;
        }

        constexpr Vector3 ProjectPoint(const Vector3& point) const noexcept
        {
            return point - (m_Normal * SignedDistanceTo(point));
        }

        constexpr bool IsNearlyEqual(const Plane& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return m_Normal.IsNearlyEqual(other.m_Normal, tolerance)
                && Ant::Math::IsNearlyEqual(m_Distance, other.m_Distance, tolerance);
        }

    private:
        Vector3 m_Normal = Vector3::Zero();
        float m_Distance = 0.0f;
    };

    class Sphere
    {
    public:
        constexpr Sphere() noexcept = default;
        constexpr Sphere(const Vector3& center, float radius) noexcept
            : m_Center(center)
            , m_Radius(Max(0.0f, radius))
        {
        }

        constexpr const Vector3& Center() const noexcept { return m_Center; }
        constexpr float Radius() const noexcept { return m_Radius; }

        constexpr bool Contains(const Vector3& point) const noexcept
        {
            return (point - m_Center).LengthSquared() <= (m_Radius * m_Radius);
        }

        constexpr bool Intersects(const Sphere& other) const noexcept
        {
            const float radiusSum = m_Radius + other.m_Radius;
            return (other.m_Center - m_Center).LengthSquared() <= (radiusSum * radiusSum);
        }

        float DistanceTo(const Vector3& point) const noexcept
        {
            return Max(0.0f, m_Center.DistanceTo(point) - m_Radius);
        }

        constexpr Sphere Expanded(float amount) const noexcept
        {
            return Sphere(m_Center, Max(0.0f, m_Radius + amount));
        }

    private:
        Vector3 m_Center = Vector3::Zero();
        float m_Radius = 0.0f;
    };

    class Box
    {
    public:
        constexpr Box() noexcept = default;
        constexpr Box(const Vector3& min, const Vector3& max) noexcept
            : m_Min(min)
            , m_Max(max)
        {
        }

        constexpr const Vector3& Min() const noexcept { return m_Min; }
        constexpr const Vector3& Max() const noexcept { return m_Max; }

        constexpr Vector3 Center() const noexcept
        {
            return (m_Min + m_Max) * 0.5f;
        }

        constexpr Vector3 Extents() const noexcept
        {
            return (m_Max - m_Min) * 0.5f;
        }

        constexpr bool Contains(const Vector3& point) const noexcept
        {
            return point.X() >= m_Min.X() && point.X() <= m_Max.X()
                && point.Y() >= m_Min.Y() && point.Y() <= m_Max.Y()
                && point.Z() >= m_Min.Z() && point.Z() <= m_Max.Z();
        }

        constexpr bool Contains(const Box& other) const noexcept
        {
            return Contains(other.m_Min) && Contains(other.m_Max);
        }

        constexpr bool Intersects(const Box& other) const noexcept
        {
            return m_Min.X() <= other.m_Max.X() && m_Max.X() >= other.m_Min.X()
                && m_Min.Y() <= other.m_Max.Y() && m_Max.Y() >= other.m_Min.Y()
                && m_Min.Z() <= other.m_Max.Z() && m_Max.Z() >= other.m_Min.Z();
        }

        constexpr Box Expanded(float amount) const noexcept
        {
            const Vector3 expansion(amount, amount, amount);
            return Box(m_Min - expansion, m_Max + expansion);
        }

        constexpr void Include(const Vector3& point) noexcept
        {
            m_Min = Vector3(
                Ant::Math::Min(m_Min.X(), point.X()),
                Ant::Math::Min(m_Min.Y(), point.Y()),
                Ant::Math::Min(m_Min.Z(), point.Z()));
            m_Max = Vector3(
                Ant::Math::Max(m_Max.X(), point.X()),
                Ant::Math::Max(m_Max.Y(), point.Y()),
                Ant::Math::Max(m_Max.Z(), point.Z()));
        }

        static constexpr Box FromCenterExtents(const Vector3& center, const Vector3& extents) noexcept
        {
            return Box(center - extents, center + extents);
        }

    private:
        Vector3 m_Min = Vector3::Zero();
        Vector3 m_Max = Vector3::Zero();
    };
}
