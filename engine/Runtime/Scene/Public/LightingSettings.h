#pragma once
#include "Math/Color.h"
#include <cmath>
#include <cstdint>

namespace Ant::Scene
{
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
