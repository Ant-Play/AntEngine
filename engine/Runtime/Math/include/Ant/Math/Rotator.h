#pragma once

#include <Ant/Math/Angle.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TQuat;

    template <SupportedReal T>
    class TRotator
    {
    public:
        using FReal = T;
        using ValueType = T;

        constexpr TRotator() noexcept = default;
        constexpr TRotator(T pitchDegrees, T yawDegrees, T rollDegrees) noexcept
            : m_Pitch(pitchDegrees)
            , m_Yaw(yawDegrees)
            , m_Roll(rollDegrees)
        {
        }

        constexpr T Pitch() const noexcept { return m_Pitch; }
        constexpr T Yaw() const noexcept { return m_Yaw; }
        constexpr T Roll() const noexcept { return m_Roll; }

        static constexpr T ClampAxis(T angleDegrees) noexcept
        {
            return Ant::Math::ClampAxis(angleDegrees);
        }

        static constexpr T NormalizeAxis(T angleDegrees) noexcept
        {
            return Ant::Math::NormalizeAxis(angleDegrees);
        }

        constexpr TRotator Normalized() const noexcept
        {
            return TRotator(
                NormalizeAxis(m_Pitch),
                NormalizeAxis(m_Yaw),
                NormalizeAxis(m_Roll));
        }

        constexpr TRotator GetNormalized() const noexcept
        {
            return Normalized();
        }

        constexpr TRotator GetDenormalized() const noexcept
        {
            return TRotator(
                ClampAxis(m_Pitch),
                ClampAxis(m_Yaw),
                ClampAxis(m_Roll));
        }

        constexpr TRotator Clamp() const noexcept
        {
            return GetDenormalized();
        }

        constexpr void Normalize() noexcept
        {
            m_Pitch = NormalizeAxis(m_Pitch);
            m_Yaw = NormalizeAxis(m_Yaw);
            m_Roll = NormalizeAxis(m_Roll);
        }

        constexpr bool Equals(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::Abs(NormalizeAxis(m_Pitch - other.m_Pitch)) <= tolerance
                && Ant::Math::Abs(NormalizeAxis(m_Yaw - other.m_Yaw)) <= tolerance
                && Ant::Math::Abs(NormalizeAxis(m_Roll - other.m_Roll)) <= tolerance;
        }

        bool EqualsOrientation(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept;

        TQuat<T> Quaternion() const noexcept;

        TVector3<T> Vector() const noexcept
        {
            const T pitchRadians = ToRadians(m_Pitch);
            const T yawRadians = ToRadians(m_Yaw);
            const T cp = static_cast<T>(std::cos(pitchRadians));
            const T sp = static_cast<T>(std::sin(pitchRadians));
            const T cy = static_cast<T>(std::cos(yawRadians));
            const T sy = static_cast<T>(std::sin(yawRadians));
            return TVector3<T>(cp * cy, cp * sy, sp);
        }

        constexpr TVector3<T> Euler() const noexcept
        {
            return TVector3<T>(m_Roll, m_Pitch, m_Yaw);
        }

        TVector3<T> RotateVector(const TVector3<T>& vector) const noexcept;
        TVector3<T> UnrotateVector(const TVector3<T>& vector) const noexcept;

        bool ContainsNaN() const noexcept
        {
            return std::isnan(m_Pitch) || std::isnan(m_Yaw) || std::isnan(m_Roll)
                || !std::isfinite(m_Pitch) || !std::isfinite(m_Yaw) || !std::isfinite(m_Roll);
        }

        static constexpr TRotator MakeFromEuler(const TVector3<T>& euler) noexcept
        {
            return TRotator(euler.Y(), euler.Z(), euler.X());
        }

        constexpr void SetClosestToMe(TRotator& makeClosest) const noexcept
        {
            makeClosest.m_Pitch = m_Pitch + NormalizeAxis(makeClosest.m_Pitch - m_Pitch);
            makeClosest.m_Yaw = m_Yaw + NormalizeAxis(makeClosest.m_Yaw - m_Yaw);
            makeClosest.m_Roll = m_Roll + NormalizeAxis(makeClosest.m_Roll - m_Roll);
        }

        constexpr bool IsNearlyZero(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyZero(m_Pitch, tolerance)
                && Ant::Math::RealNearlyZero(m_Yaw, tolerance)
                && Ant::Math::RealNearlyZero(m_Roll, tolerance);
        }

        constexpr bool IsNearlyEqual(const TRotator& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_Pitch, other.m_Pitch, tolerance)
                && Ant::Math::RealNearlyEqual(m_Yaw, other.m_Yaw, tolerance)
                && Ant::Math::RealNearlyEqual(m_Roll, other.m_Roll, tolerance);
        }

        template <SupportedReal U>
        constexpr TRotator<U> Cast() const noexcept
        {
            return TRotator<U>(
                static_cast<U>(m_Pitch),
                static_cast<U>(m_Yaw),
                static_cast<U>(m_Roll));
        }

        static constexpr TRotator Zero() noexcept
        {
            return TRotator(T{}, T{}, T{});
        }

    private:
        T m_Pitch = T{};
        T m_Yaw = T{};
        T m_Roll = T{};
    };

    using Rotator = TRotator<WorldReal>;
    using Rotatorf = TRotator<RenderReal>;
    using Rotatord = TRotator<double>;
}
