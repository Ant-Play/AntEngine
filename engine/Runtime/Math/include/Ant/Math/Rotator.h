#pragma once

#include <Ant/Math/Angle.h>
#include <Ant/Math/RealTypes.h>

namespace Ant::Math
{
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
