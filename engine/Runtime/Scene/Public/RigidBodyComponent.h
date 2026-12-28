#pragma once

#include "ActorComponent.h"
#include "Math/Vector.h"

#include <cmath>
#include <cstdint>

namespace Ant::Scene
{
    // A rigid actor uses its existing blocking box for both game queries and simulation.
    // A zero hinge axis leaves the body free. Hinge offsets are relative to the box center.
    struct RigidBodySettings
    {
        std::int64_t m_Motion = 0;
        float m_MassKg = 8;
        float m_Friction = 0.55f;
        float m_Restitution = 0.05f;
        Ant::Math::Vector3 m_HingeAxis{};
        Ant::Math::Vector3 m_HingeOffset{};
        float m_HingeLimit = 85;
        float m_HingeFriction = 0.2f;
        Ant::Math::Vector3 m_Travel{};
        float m_Period = 6;

        [[nodiscard]] bool IsValid() const noexcept
        {
            const auto axis = m_HingeAxis.LengthSquared();
            return m_Motion >= 0 && m_Motion <= 2 && m_MassKg >= 0.001f && m_MassKg <= 1e6f &&
                   m_Friction >= 0 && m_Friction <= 4 && m_Restitution >= 0 && m_Restitution <= 1 &&
                   (axis == 0 || (axis > 1e-10 && axis <= 1e6)) && m_HingeOffset.LengthSquared() <= 1e6 &&
                   m_HingeLimit > 0 && m_HingeLimit <= 180 && m_HingeFriction >= 0 && m_HingeFriction <= 1e6f &&
                   m_Travel.LengthSquared() <= 1e6 && m_Period >= 0.25f && m_Period <= 86400;
        }
    };

    class RigidBodyComponent final : public ActorComponent
    {
      public:
        [[nodiscard]] const RigidBodySettings& GetSettings() const noexcept { return m_Settings; }
        [[nodiscard]] bool SetSettings(const RigidBodySettings& value) noexcept { return Apply(value, false); }

      private:
        friend class RigidBodyPropertyAccess;
        bool Apply(const RigidBodySettings& value, bool prepared) noexcept
        {
            if (!value.IsValid() ||
                (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty()))
                return false;
            m_Settings = value;
            NotifySerializedAuthoredPropertyChanged();
            return true;
        }
        RigidBodySettings m_Settings;
    };
}
