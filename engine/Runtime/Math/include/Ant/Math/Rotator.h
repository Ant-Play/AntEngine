#pragma once

#include <Ant/Math/MathCommon.h>

namespace Ant::Math
{
    class Rotator
    {
    public:
        constexpr Rotator() noexcept = default;
        constexpr Rotator(float pitchDegrees, float yawDegrees, float rollDegrees) noexcept
            : m_Pitch(pitchDegrees)
            , m_Yaw(yawDegrees)
            , m_Roll(rollDegrees)
        {
        }

        constexpr float Pitch() const noexcept { return m_Pitch; }
        constexpr float Yaw() const noexcept { return m_Yaw; }
        constexpr float Roll() const noexcept { return m_Roll; }

        constexpr bool IsNearlyZero(float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyZero(m_Pitch, tolerance)
                && Ant::Math::IsNearlyZero(m_Yaw, tolerance)
                && Ant::Math::IsNearlyZero(m_Roll, tolerance);
        }

        constexpr bool IsNearlyEqual(const Rotator& other, float tolerance = KindaSmallNumber) const noexcept
        {
            return Ant::Math::IsNearlyEqual(m_Pitch, other.m_Pitch, tolerance)
                && Ant::Math::IsNearlyEqual(m_Yaw, other.m_Yaw, tolerance)
                && Ant::Math::IsNearlyEqual(m_Roll, other.m_Roll, tolerance);
        }

        static constexpr Rotator Zero() noexcept
        {
            return Rotator(0.0f, 0.0f, 0.0f);
        }

    private:
        float m_Pitch = 0.0f;
        float m_Yaw = 0.0f;
        float m_Roll = 0.0f;
    };
}
