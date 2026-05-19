#pragma once

#include <Ant/Math/Color.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    namespace Detail
    {
        template <typename PointT, typename ScalarT>
        constexpr PointT Blend(const PointT& a, const PointT& b, ScalarT alpha) noexcept
            requires requires { typename PointT::ValueType; }
        {
            return (a * static_cast<typename PointT::ValueType>(ScalarT{ 1 } - alpha))
                + (b * static_cast<typename PointT::ValueType>(alpha));
        }

        template <typename ScalarT>
        constexpr ScalarT Blend(ScalarT a, ScalarT b, ScalarT alpha) noexcept
            requires std::is_arithmetic_v<ScalarT>
        {
            return Lerp(a, b, alpha);
        }

        template <typename T>
        constexpr bool KnotNearlyEqual(T a, T b) noexcept
        {
            if constexpr (std::is_floating_point_v<T>)
            {
                return Abs(a - b) <= static_cast<T>(SmallNumber);
            }
            else
            {
                return a == b;
            }
        }
    }

    template <typename PointT, typename TimeT>
    constexpr PointT CubicCRSplineInterp(
        const PointT& p0,
        TimeT t0,
        const PointT& p1,
        TimeT t1,
        const PointT& p2,
        TimeT t2,
        const PointT& p3,
        TimeT t3,
        TimeT t) noexcept
    {
        const PointT l01 = Detail::Blend(p0, p1, (t - t0) / (t1 - t0));
        const PointT l12 = Detail::Blend(p1, p2, (t - t1) / (t2 - t1));
        const PointT l23 = Detail::Blend(p2, p3, (t - t2) / (t3 - t2));
        const PointT l012 = Detail::Blend(l01, l12, (t - t0) / (t2 - t0));
        const PointT l123 = Detail::Blend(l12, l23, (t - t1) / (t3 - t1));
        return Detail::Blend(l012, l123, (t - t1) / (t2 - t1));
    }

    template <typename PointT, typename TimeT>
    constexpr PointT CubicCRSplineInterpSafe(
        const PointT& p0,
        TimeT t0,
        const PointT& p1,
        TimeT t1,
        const PointT& p2,
        TimeT t2,
        const PointT& p3,
        TimeT t3,
        TimeT t) noexcept
    {
        if (Detail::KnotNearlyEqual(t1, t0)
            || Detail::KnotNearlyEqual(t2, t1)
            || Detail::KnotNearlyEqual(t3, t2)
            || Detail::KnotNearlyEqual(t2, t0)
            || Detail::KnotNearlyEqual(t3, t1))
        {
            return p1;
        }

        return CubicCRSplineInterp(p0, t0, p1, t1, p2, t2, p3, t3, t);
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TVector3<T> VInterpTo(const TVector3<T>& current, const TVector3<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T dt = static_cast<T>(deltaTime);
        const T speed = static_cast<T>(interpSpeed);
        if (speed <= T{})
        {
            return target;
        }

        const TVector3<T> delta = target - current;
        if (delta.LengthSquared() < static_cast<T>(SmallNumber))
        {
            return target;
        }

        return current + (delta * Clamp(dt * speed, T{}, T{ 1 }));
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TVector3<T> VInterpConstantTo(const TVector3<T>& current, const TVector3<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const TVector3<T> delta = target - current;
        const T distance = delta.Length();
        const T maxStep = static_cast<T>(interpSpeed) * static_cast<T>(deltaTime);
        if (distance <= static_cast<T>(SmallNumber) || distance <= maxStep)
        {
            return target;
        }

        if (maxStep <= T{})
        {
            return current;
        }

        return current + (delta / distance) * maxStep;
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TVector2<T> Vector2DInterpTo(const TVector2<T>& current, const TVector2<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T dt = static_cast<T>(deltaTime);
        const T speed = static_cast<T>(interpSpeed);
        if (speed <= T{})
        {
            return target;
        }

        const TVector2<T> delta = target - current;
        if (delta.LengthSquared() < static_cast<T>(SmallNumber))
        {
            return target;
        }

        return current + (delta * Clamp(dt * speed, T{}, T{ 1 }));
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TVector2<T> Vector2DInterpConstantTo(const TVector2<T>& current, const TVector2<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const TVector2<T> delta = target - current;
        const T distance = delta.Length();
        const T maxStep = static_cast<T>(interpSpeed) * static_cast<T>(deltaTime);
        if (distance <= static_cast<T>(SmallNumber) || distance <= maxStep)
        {
            return target;
        }

        if (maxStep <= T{})
        {
            return current;
        }

        return current + (delta / distance) * maxStep;
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    constexpr TRotator<T> RInterpTo(const TRotator<T>& current, const TRotator<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T dt = static_cast<T>(deltaTime);
        const T speed = static_cast<T>(interpSpeed);
        if (speed <= T{})
        {
            return target;
        }

        const TRotator<T> delta(
            TRotator<T>::NormalizeAxis(target.Pitch() - current.Pitch()),
            TRotator<T>::NormalizeAxis(target.Yaw() - current.Yaw()),
            TRotator<T>::NormalizeAxis(target.Roll() - current.Roll()));
        if (delta.IsNearlyZero())
        {
            return target;
        }

        const T alpha = Clamp(dt * speed, T{}, T{ 1 });
        return TRotator<T>(
            current.Pitch() + (delta.Pitch() * alpha),
            current.Yaw() + (delta.Yaw() * alpha),
            current.Roll() + (delta.Roll() * alpha)).Normalized();
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    constexpr TRotator<T> RInterpConstantTo(const TRotator<T>& current, const TRotator<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T maxStep = static_cast<T>(interpSpeed) * static_cast<T>(deltaTime);
        if (maxStep <= T{})
        {
            return current.Normalized();
        }

        const T pitchDelta = Clamp(TRotator<T>::NormalizeAxis(target.Pitch() - current.Pitch()), -maxStep, maxStep);
        const T yawDelta = Clamp(TRotator<T>::NormalizeAxis(target.Yaw() - current.Yaw()), -maxStep, maxStep);
        const T rollDelta = Clamp(TRotator<T>::NormalizeAxis(target.Roll() - current.Roll()), -maxStep, maxStep);
        return TRotator<T>(current.Pitch() + pitchDelta, current.Yaw() + yawDelta, current.Roll() + rollDelta).Normalized();
    }

    template <SupportedReal T, typename AlphaT>
        requires std::is_arithmetic_v<AlphaT>
    constexpr TRotator<T> LerpRange(const TRotator<T>& start, const TRotator<T>& end, AlphaT alpha) noexcept
    {
        const T blend = static_cast<T>(alpha);
        return TRotator<T>(
            Lerp(start.Pitch(), end.Pitch(), blend),
            Lerp(start.Yaw(), end.Yaw(), blend),
            Lerp(start.Roll(), end.Roll(), blend));
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TQuat<T> QInterpTo(const TQuat<T>& current, const TQuat<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T dt = static_cast<T>(deltaTime);
        const T speed = static_cast<T>(interpSpeed);
        if (speed <= T{} || current.IsNearlyEqual(target))
        {
            return target;
        }

        return TQuat<T>::Slerp(current, target, Clamp(dt * speed, T{}, T{ 1 }));
    }

    template <SupportedReal T, typename DeltaT, typename SpeedT>
        requires(std::is_arithmetic_v<DeltaT> && std::is_arithmetic_v<SpeedT>)
    inline TQuat<T> QInterpConstantTo(const TQuat<T>& current, const TQuat<T>& target, DeltaT deltaTime, SpeedT interpSpeed) noexcept
    {
        const T dt = static_cast<T>(deltaTime);
        const T speed = static_cast<T>(interpSpeed);
        const TQuat<T> start = current.Normalized();
        const TQuat<T> end = target.Normalized();
        const T angularDistance = static_cast<T>(2) * static_cast<T>(std::acos(Clamp(Abs(start.Dot(end)), T{}, T{ 1 })));
        if (angularDistance <= static_cast<T>(SmallNumber) || speed <= T{} || dt <= T{})
        {
            return angularDistance <= static_cast<T>(SmallNumber) ? target : current;
        }

        return TQuat<T>::Slerp(start, end, Clamp((dt * speed) / angularDistance, T{}, T{ 1 }));
    }

    inline LinearColor CInterpTo(const LinearColor& current, const LinearColor& target, float deltaTime, float interpSpeed) noexcept
    {
        if (interpSpeed <= 0.0f || current.IsNearlyEqual(target))
        {
            return target;
        }

        return LinearColor::Lerp(current, target, Clamp(deltaTime * interpSpeed, 0.0f, 1.0f));
    }
}
