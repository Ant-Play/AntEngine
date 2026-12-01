#pragma once

#include "PointLightComponent.h"

namespace Ant::Scene
{
    class SpotLightComponent final : public PointLightComponent
    {
      public:
        Ant::Math::Vector3 GetDirection() const noexcept
        {
            return GetWorldTransform().GetRotation().RotateVector(
                Ant::Math::Vector3::ForwardVector());
        }
    };
} // namespace Ant::Scene
