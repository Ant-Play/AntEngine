#include "DirectionalLightComponent.h"

#include "Misc/Assert.h"

#include <cmath>

namespace Ant::Scene
{
    const Ant::Math::LinearColor& DirectionalLightComponent::GetLightColor() const noexcept
    {
        return m_LightColor;
    }

    void DirectionalLightComponent::SetLightColor(const Ant::Math::LinearColor& color) noexcept
    {
        if (m_LightColor.IsNearlyEqual(color))
        {
            return;
        }

        m_LightColor = color;
        AdvanceLightRevision();
    }

    float DirectionalLightComponent::GetIntensity() const noexcept
    {
        return m_Intensity;
    }

    void DirectionalLightComponent::SetIntensity(float intensity)
    {
        ANT_CHECKF(
            std::isfinite(intensity) && intensity >= 0.0f,
            "DirectionalLightComponent intensity must be finite and non-negative");
        if (std::abs(m_Intensity - intensity) <= Ant::Math::KindaSmallNumber)
        {
            return;
        }

        m_Intensity = intensity;
        AdvanceLightRevision();
    }

    bool DirectionalLightComponent::IsLightEnabled() const noexcept
    {
        return m_bEnabled;
    }

    void DirectionalLightComponent::SetLightEnabled(bool bEnabled) noexcept
    {
        if (m_bEnabled == bEnabled)
        {
            return;
        }

        m_bEnabled = bEnabled;
        AdvanceLightRevision();
    }

    Ant::Math::Vector3 DirectionalLightComponent::GetDirection() const noexcept
    {
        const Ant::Math::Vector3 direction =
            GetWorldTransform().TransformVector(Ant::Math::Vector3::ForwardVector()).Normalized();
        return direction.IsNearlyZero()
            ? Ant::Math::Vector3::ForwardVector()
            : direction;
    }

    std::uint64_t DirectionalLightComponent::GetLightRevision() const noexcept
    {
        return m_LightRevision;
    }

    void DirectionalLightComponent::AdvanceLightRevision() noexcept
    {
        ++m_LightRevision;
        if (m_LightRevision == 0)
        {
            m_LightRevision = 1;
        }
    }
}
