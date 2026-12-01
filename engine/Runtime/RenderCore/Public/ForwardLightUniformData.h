#pragma once

#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "Templates/SharedPtr.h"

#include <algorithm>
#include <array>
#include <vector>

namespace Ant::Asset { class TextureAsset; }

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

    struct LocalLight
    {
        Ant::Math::Vector3 m_Position = Ant::Math::Vector3::Zero();
        Ant::Math::Vector3 m_Direction = Ant::Math::Vector3::ForwardVector();
        Ant::Math::LinearColor m_Color{1.0f, 1.0f, 1.0f, 1.0f};
        float m_Intensity = 1.0f;
        float m_Range = 5.0f;
        float m_InnerConeCosine = 1.0f;
        float m_OuterConeCosine = 0.5f;
        bool m_bSpot = false;
    };

    struct SceneLightingOptions
    {
        float m_ExposureEV = 0.0f;
        bool m_bEnableDirect = true;
        bool m_bEnableEnvironment = true;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_Environment;
        std::vector<LocalLight> m_LocalLights;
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
        bool m_bOutputLinearHdr = false;
        bool m_bUseUnlitFallback = true;
        bool m_bHasEnvironmentMap = false;
        std::array<LocalLight, Ant::RHI::MeshForwardLightUniformData::MaxLocalLights> m_LocalLights;
        std::size_t m_LocalLightCount = 0;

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
            uniform.m_LightingOptions[1] = m_bOutputLinearHdr ? 1u : 0u;
            const auto localCount = std::min(m_LocalLightCount, m_LocalLights.size());
            uniform.m_LightingOptions[2] = static_cast<std::uint32_t>(localCount);
            uniform.m_LightingOptions[3] = (m_bUseUnlitFallback ? 1u : 0u) | (m_bHasEnvironmentMap ? 2u : 0u);
            for (std::size_t i = 0; i < localCount; ++i)
            {
                const auto& light = m_LocalLights[i];
                const auto localDirection = light.m_Direction.Normalized();
                auto& position = uniform.m_LocalPositionAndRange[i];
                position[0] = static_cast<float>(light.m_Position.X());
                position[1] = static_cast<float>(light.m_Position.Y());
                position[2] = static_cast<float>(light.m_Position.Z());
                position[3] = light.m_Range;
                auto& color = uniform.m_LocalColorAndIntensity[i];
                color[0] = light.m_Color.R();
                color[1] = light.m_Color.G();
                color[2] = light.m_Color.B();
                color[3] = light.m_Intensity;
                auto& axis = uniform.m_LocalDirectionAndOuterCosine[i];
                axis[0] = static_cast<float>(localDirection.X());
                axis[1] = static_cast<float>(localDirection.Y());
                axis[2] = static_cast<float>(localDirection.Z());
                axis[3] = light.m_OuterConeCosine;
                uniform.m_LocalConeAndType[i][0] = light.m_InnerConeCosine;
                uniform.m_LocalConeAndType[i][1] = light.m_bSpot ? 1.0f : 0.0f;
            }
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
