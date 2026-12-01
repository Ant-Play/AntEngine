#pragma once

#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"

namespace Ant::Render
{
    enum class LightingDebugView : std::uint32_t
    {
        Lit,
        LightingOnly,
        ShadowMap,
        Normals,
        ShadowFactor,
        Selection,
    };

    struct ForwardLightUniformData
    {
        Ant::Math::Vector3 m_Direction = Ant::Math::Vector3::ForwardVector();
        Ant::Math::LinearColor m_Color = Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f);
        float m_Intensity = 0.0f;
        bool m_bEnabled = false;

        Ant::Math::Matrix4x4 m_WorldToShadowClip = Ant::Math::Matrix4x4::Identity();
        Ant::Math::LinearColor m_SkyColor = Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 1.0f);
        Ant::Math::LinearColor m_GroundColor = Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 1.0f);
        float m_AmbientIntensity = 0.0f;
        float m_ShadowConstantBias = 0.001f;
        float m_ShadowSlopeBias = 0.002f;
        float m_ShadowNormalBias = 0.0f;
        bool m_bShadowEnabled = false;
        LightingDebugView m_DebugView = LightingDebugView::Lit;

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
            uniform.m_SkyColorAndIntensity[0] = m_SkyColor.R();
            uniform.m_SkyColorAndIntensity[1] = m_SkyColor.G();
            uniform.m_SkyColorAndIntensity[2] = m_SkyColor.B();
            uniform.m_SkyColorAndIntensity[3] = m_AmbientIntensity;
            uniform.m_GroundColor[0] = m_GroundColor.R();
            uniform.m_GroundColor[1] = m_GroundColor.G();
            uniform.m_GroundColor[2] = m_GroundColor.B();
            uniform.m_ShadowBiasAndEnabled[0] = m_ShadowConstantBias;
            uniform.m_ShadowBiasAndEnabled[1] = m_ShadowSlopeBias;
            uniform.m_ShadowBiasAndEnabled[2] = m_ShadowNormalBias;
            uniform.m_ShadowBiasAndEnabled[3] = m_bEnabled && m_bShadowEnabled ? 1.0f : 0.0f;
            uniform.m_LightingOptions[0] = static_cast<std::uint32_t>(m_DebugView);
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    uniform.m_WorldToShadowClip[row * 4 + column] =
                        static_cast<float>(m_WorldToShadowClip.At(row, column));
                }
            }
            return uniform;
        }
    };
}
