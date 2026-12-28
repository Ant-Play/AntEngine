#pragma once
#include "Math/Color.h"
#include <cmath>
#include <cstdint>

namespace Ant::Scene
{
    struct LocalLightSettings
    {
        Ant::Math::LinearColor m_Color{1, 1, 1, 1};
        float m_Intensity = 1;
        float m_Range = 5;
        float m_InnerConeAngle = 20;
        float m_OuterConeAngle = 35;
        bool m_Enabled = true;
        // Physical emitting radius in metres. Zero retains the point emitter
        // and lets legacy scenes inherit the view's shadow filter setting.
        float m_SourceRadius = 0;
        // Length of a spot's strip emitter in metres. Range remains a sphere about its centre.
        float m_SourceLength = 0;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return std::isfinite(m_Color.R()) && m_Color.R() >= 0 &&
                   std::isfinite(m_Color.G()) && m_Color.G() >= 0 &&
                   std::isfinite(m_Color.B()) && m_Color.B() >= 0 && std::isfinite(m_Color.A()) &&
                   std::isfinite(m_Intensity) && m_Intensity >= 0 &&
                   std::isfinite(m_Range) && m_Range > 0 &&
                   std::isfinite(m_SourceRadius) && m_SourceRadius >= 0 && m_SourceRadius <= .5f &&
                   std::isfinite(m_SourceLength) && m_SourceLength >= 0 && m_SourceLength <= 2 * m_Range &&
                   std::isfinite(m_InnerConeAngle) && m_InnerConeAngle >= 0 && m_InnerConeAngle < 90 &&
                   std::isfinite(m_OuterConeAngle) && m_OuterConeAngle > 0 && m_OuterConeAngle < 90;
        }
    };

    struct DirectionalShadowSettings
    {
        bool m_CastShadows = false;
        std::uint64_t m_Resolution = 512;
        float m_ConstantBias = 0.001f;
        float m_SlopeBias = 0.002f;
        float m_NormalBias = 0.0f;
        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_Resolution >= 64 && m_Resolution <= 4096 &&
                   (m_Resolution & (m_Resolution - 1)) == 0 && std::isfinite(m_ConstantBias) &&
                   m_ConstantBias >= 0 && m_ConstantBias <= 1 && std::isfinite(m_SlopeBias) &&
                   m_SlopeBias >= 0 && m_SlopeBias <= 1 && std::isfinite(m_NormalBias) &&
                   m_NormalBias >= 0;
        }
        friend bool operator==(const DirectionalShadowSettings&,
                               const DirectionalShadowSettings&) = default;
    };
    struct HemisphereLightSettings
    {
        Ant::Math::LinearColor m_SkyColor{0.48f, 0.61f, 0.8f, 1};
        Ant::Math::LinearColor m_GroundColor{0.14f, 0.11f, 0.09f, 1};
        float m_Intensity = 0.25f;
        [[nodiscard]] bool IsValid() const noexcept
        {
            auto validColor = [](const Ant::Math::LinearColor& c) {
                return std::isfinite(c.R()) && c.R() >= 0 && std::isfinite(c.G()) && c.G() >= 0 &&
                       std::isfinite(c.B()) && c.B() >= 0 && std::isfinite(c.A());
            };
            return std::isfinite(m_Intensity) && m_Intensity >= 0 && validColor(m_SkyColor) &&
                   validColor(m_GroundColor);
        }
    };
} // namespace Ant::Scene
