#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    struct TCollisionContact
    {
        bool Hit = false;
        TVector3<T> Point = TVector3<T>::Zero();
        TVector3<T> Normal = TVector3<T>::Zero();
        T PenetrationDepth = T{ 0 };
    };

    namespace Narrowphase
    {
        template <SupportedReal T>
        TCollisionContact<T> OverlapSpheres(const TSphere<T>& a, const TSphere<T>& b) noexcept
        {
            const TVector3<T> delta = b.Center() - a.Center();
            const T distanceSquared = delta.LengthSquared();
            const T radiusSum = a.Radius() + b.Radius();
            if (distanceSquared > radiusSum * radiusSum)
            {
                return {};
            }

            const T distance = static_cast<T>(std::sqrt(distanceSquared));
            const TVector3<T> normal = Ant::Math::IsNearlyZero(distance, RealTraits<T>::SmallNumber)
                ? TVector3<T>::UnitX()
                : (delta / distance);
            const T penetrationDepth = radiusSum - distance;
            return TCollisionContact<T>{
                true,
                a.Center() + (normal * (a.Radius() - (penetrationDepth * T{ 0.5 }))),
                normal,
                penetrationDepth,
            };
        }

        template <SupportedReal T>
        TCollisionContact<T> OverlapAABBs(const TBox<T>& a, const TBox<T>& b) noexcept
        {
            const TVector3<T> overlapMin(
                Ant::Math::Max(a.Min().X(), b.Min().X()),
                Ant::Math::Max(a.Min().Y(), b.Min().Y()),
                Ant::Math::Max(a.Min().Z(), b.Min().Z()));
            const TVector3<T> overlapMax(
                Ant::Math::Min(a.Max().X(), b.Max().X()),
                Ant::Math::Min(a.Max().Y(), b.Max().Y()),
                Ant::Math::Min(a.Max().Z(), b.Max().Z()));

            if (overlapMin.X() > overlapMax.X() || overlapMin.Y() > overlapMax.Y() || overlapMin.Z() > overlapMax.Z())
            {
                return {};
            }

            const TVector3<T> overlapSize = overlapMax - overlapMin;
            const TVector3<T> centerDelta = b.Center() - a.Center();
            T penetrationDepth = overlapSize.X();
            TVector3<T> normal = centerDelta.X() >= T{ 0 } ? TVector3<T>::UnitX() : -TVector3<T>::UnitX();

            if (overlapSize.Y() < penetrationDepth)
            {
                penetrationDepth = overlapSize.Y();
                normal = centerDelta.Y() >= T{ 0 } ? TVector3<T>::UnitY() : -TVector3<T>::UnitY();
            }

            if (overlapSize.Z() < penetrationDepth)
            {
                penetrationDepth = overlapSize.Z();
                normal = centerDelta.Z() >= T{ 0 } ? TVector3<T>::UnitZ() : -TVector3<T>::UnitZ();
            }

            return TCollisionContact<T>{
                true,
                (overlapMin + overlapMax) * T{ 0.5 },
                normal,
                penetrationDepth,
            };
        }
    }
}
