#pragma once

#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Vector.h"

namespace Ant::Render
{
    struct ForwardLightUniformData
    {
        Ant::Math::Vector3 m_Direction = Ant::Math::Vector3::ForwardVector();
        Ant::Math::LinearColor m_Color = Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f);
        float m_Intensity = 0.0f;
        bool m_bEnabled = false;

        static ForwardLightUniformData Disabled() noexcept
        {
            return ForwardLightUniformData();
        }

        Ant::RHI::MeshForwardLightUniformData ToRHI() const noexcept
        {
            const Ant::Math::Vector3 direction = m_Direction.Normalized();
            const Ant::Math::Vector3 safeDirection = direction.IsNearlyZero()
                ? Ant::Math::Vector3::ForwardVector()
                : direction;

            Ant::RHI::MeshForwardLightUniformData uniform;
            uniform.m_DirectionAndEnabled[0] = static_cast<float>(safeDirection.X());
            uniform.m_DirectionAndEnabled[1] = static_cast<float>(safeDirection.Y());
            uniform.m_DirectionAndEnabled[2] = static_cast<float>(safeDirection.Z());
            uniform.m_DirectionAndEnabled[3] = m_bEnabled ? 1.0f : 0.0f;
            uniform.m_ColorAndIntensity[0] = m_Color.R();
            uniform.m_ColorAndIntensity[1] = m_Color.G();
            uniform.m_ColorAndIntensity[2] = m_Color.B();
            uniform.m_ColorAndIntensity[3] = m_bEnabled ? m_Intensity : 0.0f;
            return uniform;
        }
    };
}
