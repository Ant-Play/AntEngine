#pragma once

#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "Templates/SharedPtr.h"

#include <algorithm>
#include <array>
#include <bit>
#include <optional>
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
        DiffuseGI,
        AmbientOcclusion,
        ContactShadows,
        FoliageCoverage,
        FoliageOverdraw,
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
        float m_SourceRadius = 0.0f;
        float m_SourceLength = 0.0f;
        // Orientation of the line in its emission plane, measured from projected world X.
        float m_SourceRollRadians = 0.0f;
    };

    struct PackedLocalLight
    {
        float m_PositionAndRange[4];
        float m_ColorAndIntensity[4];
        float m_DirectionAndOuterCosine[4];
        float m_ConeAndType[4];
    };
    static_assert(sizeof(PackedLocalLight) == 64);

    [[nodiscard]] inline PackedLocalLight PackLocalLight(const LocalLight& light,
        Ant::Math::Vector3 origin = Ant::Math::Vector3::Zero()) noexcept
    {
        const auto position = light.m_Position - origin;
        const auto direction = light.m_bSpot ? light.m_Direction.Normalized() : Ant::Math::Vector3::Zero();
        return {{static_cast<float>(position.X()), static_cast<float>(position.Y()),
                    static_cast<float>(position.Z()), light.m_Range},
                {light.m_Color.R(), light.m_Color.G(), light.m_Color.B(), light.m_Intensity},
                {static_cast<float>(direction.X()), static_cast<float>(direction.Y()),
                    static_cast<float>(direction.Z()), light.m_bSpot ? light.m_OuterConeCosine : 0.0f},
                {light.m_bSpot ? light.m_InnerConeCosine : 0.0f, light.m_bSpot ? 1.0f + light.m_SourceLength : 0.0f,
                    light.m_SourceRadius, light.m_bSpot && light.m_SourceLength > 0 ? light.m_SourceRollRadians : 0.0f}};
    }

    struct DaylightSettings
    {
        Ant::Math::Vector3 m_ToSun;
        Ant::Math::LinearColor m_SunColor, m_SkyColor, m_GroundColor;
        float m_SunIntensity = 1, m_SkyIntensity = 1, m_LocalLightScale = 1;
        float m_ExposureEV = 0;
        Ant::Math::LinearColor m_EnvironmentTint{1, 1, 1, 1};
        float m_EnvironmentIntensity = 1;
        float m_EnvironmentYawDegrees = 0;
        bool m_bUseSceneLights = false;
        std::uint32_t m_ReflectionLayer = 0; // 0 selects only the sky.
        float m_EmissiveScale = 1.0f;
    };

    struct SceneLightingOptions
    {
        float m_ExposureEV = 0.0f;
        bool m_bEnableDirect = true;
        bool m_bEnableEnvironment = true;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_Environment;
        std::vector<LocalLight> m_LocalLights;
        bool m_bEnableDiffuseGI = false;
        bool m_bEnableDiffuseGISkyVisibility = true;
        bool m_bEnableDiffuseGISecondBounce = true;
        bool m_bEnableVirtualShadowMaps = false;
        float m_DiffuseGIProbeSpacing = 2.0f;
        // Zero traces every pending probe. The ordinary view path uses a bounded budget.
        std::uint32_t m_DiffuseGIProbesPerFrame = 32;
        float m_DiffuseGISkinProxyCell = 0.025f;
        std::uint32_t m_DiffuseGISkinUpdateInterval = 3;
        std::uint32_t m_VirtualShadowPhysicalPages = 64;
        // Zero submits every candidate that fits in the physical pool.
        std::uint32_t m_VirtualShadowUpdatesPerFrame = 12;
        std::optional<DaylightSettings> m_Daylight;
        bool m_bEnableLocalLightGrid = true;
        bool m_bEnableAmbientOcclusion = false;
        float m_AmbientOcclusionRadius = 0.55f; // World metres.
        float m_AmbientOcclusionStrength = 1.0f;
        float m_SunShadowAngularRadiusDegrees = 0.0f;
        float m_SunContactShadowLength = 0.0f; // Meters.
        float m_SkinDiffusionMillimeters = 0.0f;
        float m_FoliageWind = 0.0f; // Peak travel of lit, alpha-tested shoots, in metres.
        float m_AerialExtinction = 0.0f; // Inverse metres, applied beyond the foreground.
        bool m_bFilmicToneCurve = false;
        bool m_bPhotographicCamera = false;
        float m_CameraExposureRangeEV = 0, m_CameraBloom = 0, m_CameraVignette = 0;
        float m_CameraFocusMeters = 0, m_CameraFNumber = 5.6f;
        float m_LocalShadowSourceRadius = 0;
        std::uint32_t m_LocalShadowResolution = 0;
        bool m_bLocalWindShadows = true;
        bool m_bMeshInstancing = true;
        bool m_bFoliageDetailCulling = true;
        bool m_bTemporalAA = false;
        bool m_bScreenReflections = false;
        float m_ScreenDiffuseStrength = 0.0f; // Fraction of nearby diffuse transport resolved from visible surfaces.
        // HDR panorama stack. First panel is sky, others are local specular captures.
        std::array<float, 6> m_ReflectionBox{}; // world center, XYZ half extents
        // Pairs of interior probes occupy the last atlas panels. Each row has two time presets.
        std::array<std::array<float, 6>, 4> m_InteriorReflectionBoxes{};
        // Samples at cell centres of the exterior reflection box. Zero means
        // the existing single panorama with no additional atlas rows.
        std::array<std::uint32_t, 2> m_ReflectionGridSize{};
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
        bool m_bHasHdrEnvironment = false;
        bool m_bDiffuseGISkyVisibility = false;
        bool m_bHasCoarseShadow = true;
        std::array<float, 4> m_DiffuseGIOriginAndSpacing{};
        std::array<std::uint32_t, 4> m_DiffuseGIGrid{};
        std::array<std::uint32_t, 4> m_DiffuseGIGridOffset{};
        Ant::Math::Matrix4x4 m_WorldToVirtualShadow = Ant::Math::Matrix4x4::Identity();
        std::array<std::uint32_t, 4> m_VirtualShadowInfo{};
        std::array<float, 4> m_VirtualShadowBias{}; // Fine constant/slope bias, local range and fade distance.
        std::array<LocalLight, Ant::RHI::MeshForwardLightUniformData::MaxLocalLights> m_LocalLights;
        std::size_t m_LocalLightCount = 0;
        std::uint32_t m_BufferedLocalLightCount = 0;
        bool m_bHasLocalLightGrid = false;
        bool m_bHasScreenOcclusion = false;
        bool m_bLocalShadows = false;
        bool m_bRemapLocalShadows = false;
        std::array<std::uint8_t, 128> m_ShadowSlots{}, m_MovingShadowFaces{};
        float m_LocalShadowSourceRadius = 0;
        bool m_bScreenReflections = false;
        bool m_bOpaqueRadiance = false;
        bool m_bResolveSkinDiffusion = false;
        std::array<float, 4> m_LocalLightGridOriginAndInverseCellSize{};
        std::array<float, 4> m_LocalLightGridDepthAndDimensions{};
        Ant::Math::Vector3 m_LocalLightBufferOrigin = Ant::Math::Vector3::Zero();
        float m_EmissiveScale = 1.0f;
        std::array<float, 4> m_HdrEnvironmentTintAndIntensity{1, 1, 1, 1};
        float m_EnvironmentYawTurns = 0;
        float m_SunShadowAngularTangent = 0.0f;
        float m_AerialExtinction = 0.0f;
        std::array<float, 4> m_ReflectionCenterAndLayer{};
        std::array<float, 4> m_ReflectionExtentAndCount{};
        std::array<std::array<float, 4>, 4> m_InteriorCenters{}, m_InteriorExtents{};
        std::array<std::uint32_t, 4> m_ReflectionGrid{};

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
            if (m_bHasHdrEnvironment)
            {
                // HDR uses authored irradiance. The analytic sky color and the unused
                // ground alpha carry its shared tint, intensity and map rotation.
                std::copy(m_HdrEnvironmentTintAndIntensity.begin(), m_HdrEnvironmentTintAndIntensity.end(),
                    uniform.m_SkyColorAndIntensity);
                uniform.m_GroundColor[3] = m_EnvironmentYawTurns;
            }
            uniform.m_ShadowBiasAndEnabled[0] = m_ShadowConstantBias;
            uniform.m_ShadowBiasAndEnabled[1] = m_ShadowSlopeBias;
            uniform.m_ShadowBiasAndEnabled[2] = m_ShadowNormalBias;
            uniform.m_ShadowBiasAndEnabled[3] = m_bEnabled && m_bShadowEnabled ? 1.0f : 0.0f;
            uniform.m_LightingOptions[0] = static_cast<std::uint32_t>(m_DebugView);
            uniform.m_LightingOptions[1] = m_bOutputLinearHdr ? 1u : 0u;
            const auto localCount = std::min(m_LocalLightCount, m_LocalLights.size());
            uniform.m_LightingOptions[2] = m_BufferedLocalLightCount != 0 ? m_BufferedLocalLightCount :
                static_cast<std::uint32_t>(localCount);
            uniform.m_LightingOptions[3] = (m_bUseUnlitFallback ? 1u : 0u) |
                (m_bHasEnvironmentMap ? 2u : 0u) | (m_bHasCoarseShadow ? 4u : 0u) |
                (m_bHasHdrEnvironment ? 8u : 0u) |
                (m_bHasHdrEnvironment && m_bDiffuseGISkyVisibility ? 16u : 0u) |
                (m_BufferedLocalLightCount != 0 ? 32u : 0u) |
                (m_BufferedLocalLightCount != 0 && m_bHasLocalLightGrid ? 64u : 0u) |
                (m_bHasScreenOcclusion ? 128u : 0u) |
                (m_bLocalShadows ? 256u : 0u) | (m_bScreenReflections ? 512u : 0u) |
                (m_bOpaqueRadiance ? 1024u : 0u) |
                (m_bLocalShadows && m_BufferedLocalLightCount && m_bRemapLocalShadows ? 2048u : 0u);
            uniform.m_LocalLightBufferOrigin[0] = static_cast<float>(m_LocalLightBufferOrigin.X());
            uniform.m_LocalLightBufferOrigin[1] = static_cast<float>(m_LocalLightBufferOrigin.Y());
            uniform.m_LocalLightBufferOrigin[2] = static_cast<float>(m_LocalLightBufferOrigin.Z());
            // Store the delta so legacy zero-initialized RHI draws retain unit emission.
            uniform.m_LocalLightBufferOrigin[3] = m_EmissiveScale - 1.0f;
            uniform.m_SunShadowParameters[0] = m_SunShadowAngularTangent;
            uniform.m_SunShadowParameters[1] = m_AerialExtinction;
            uniform.m_SunShadowParameters[2] = m_LocalShadowSourceRadius;
            uniform.m_SunShadowParameters[3] = m_bResolveSkinDiffusion ? 1.f : 0.f;
            std::copy(m_ReflectionCenterAndLayer.begin(), m_ReflectionCenterAndLayer.end(), uniform.m_ReflectionCenterAndLayer);
            std::copy(m_ReflectionExtentAndCount.begin(), m_ReflectionExtentAndCount.end(), uniform.m_ReflectionExtentAndCount);
            std::copy_n(m_ReflectionGrid.begin(), 4, uniform.m_ReflectionGrid);
            for (std::size_t i = 0; i < m_InteriorCenters.size(); ++i)
            {
                std::copy_n(m_InteriorCenters[i].begin(), 4, uniform.m_InteriorCenters[i]);
                std::copy_n(m_InteriorExtents[i].begin(), 4, uniform.m_InteriorExtents[i]);
            }
            std::copy(m_DiffuseGIOriginAndSpacing.begin(), m_DiffuseGIOriginAndSpacing.end(),
                      uniform.m_DiffuseGIOriginAndSpacing);
            std::copy(m_DiffuseGIGrid.begin(), m_DiffuseGIGrid.end(), uniform.m_DiffuseGIGrid);
            std::copy(m_DiffuseGIGridOffset.begin(), m_DiffuseGIGridOffset.end(), uniform.m_DiffuseGIGridOffset);
            std::copy(m_VirtualShadowInfo.begin(), m_VirtualShadowInfo.end(), uniform.m_VirtualShadowInfo);
            std::copy(m_VirtualShadowBias.begin(), m_VirtualShadowBias.end(), uniform.m_VirtualShadowBias);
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
                uniform.m_LocalConeAndType[i][1] = light.m_bSpot ? 1.0f + light.m_SourceLength : 0.0f;
                uniform.m_LocalConeAndType[i][2] = light.m_SourceRadius;
                uniform.m_LocalConeAndType[i][3] = light.m_bSpot && light.m_SourceLength > 0 ? light.m_SourceRollRadians : 0.0f;
            }
            if (m_bLocalShadows && m_BufferedLocalLightCount && m_bRemapLocalShadows)
            {
                // In buffered mode these two inline arrays are unused. Four slots
                // per word, in the same light order as the direct-light buffer.
                const auto pack = [](const auto& bytes, std::size_t i) {
                    const auto word = std::uint32_t(bytes[i]) | (std::uint32_t(bytes[i+1]) << 8) |
                        (std::uint32_t(bytes[i+2]) << 16) | (std::uint32_t(bytes[i+3]) << 24);
                    return std::bit_cast<float>(word);
                };
                for (std::size_t i = 0; i < m_ShadowSlots.size(); i += 4)
                {
                    uniform.m_LocalColorAndIntensity[i/16][(i/4)%4] = pack(m_ShadowSlots, i);
                    uniform.m_LocalDirectionAndOuterCosine[i/16][(i/4)%4] = pack(m_MovingShadowFaces, i);
                }
            }
            // A buffered view does not read inline light records. Keep the grid transform in this
            // constant slot so the pixel shader can read a mask without a dependent buffer lookup.
            if (m_BufferedLocalLightCount != 0 && m_bHasLocalLightGrid)
            {
                std::copy(m_LocalLightGridOriginAndInverseCellSize.begin(),
                    m_LocalLightGridOriginAndInverseCellSize.end(), uniform.m_LocalPositionAndRange[0]);
                std::copy_n(m_LocalLightGridDepthAndDimensions.begin(), 4, uniform.m_LocalPositionAndRange[1]);
            }
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    uniform.m_WorldToShadowClip[row * 4 + column] =
                        static_cast<float>(m_WorldToShadowClip.At(row, column));
                    uniform.m_WorldToVirtualShadow[row * 4 + column] =
                        static_cast<float>(m_WorldToVirtualShadow.At(row, column));
                }
            }
            return uniform;
        }
    };
}
