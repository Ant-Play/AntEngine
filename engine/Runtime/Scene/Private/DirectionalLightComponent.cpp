#include "DirectionalLightComponent.h"
#include "ScenePropertyValidation.h"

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
        (void)SetLightColorConcrete(color, false);
    }

    bool DirectionalLightComponent::SetLightColorConcrete(
        const Ant::Math::LinearColor& color,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!IsFiniteSceneColor(color) || (!bPrepared && m_LightColor.IsNearlyEqual(color)))
        {
            return false;
        }

        m_LightColor = color;
        AdvanceLightRevision();
        NotifySerializedAuthoredPropertyChanged();
        return true;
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
        (void)SetIntensityConcrete(intensity, false);
    }

    bool DirectionalLightComponent::SetIntensityConcrete(
        float intensity,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!std::isfinite(intensity) || intensity < 0.0f)
        {
            return false;
        }
        if (!bPrepared
            && std::abs(m_Intensity - intensity)
                <= Ant::Math::KindaSmallNumber)
        {
            return false;
        }

        m_Intensity = intensity;
        AdvanceLightRevision();
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    bool DirectionalLightComponent::IsLightEnabled() const noexcept
    {
        return m_bEnabled;
    }

    void DirectionalLightComponent::SetLightEnabled(bool bEnabled) noexcept
    {
        (void)SetLightEnabledConcrete(bEnabled, false);
    }

    bool DirectionalLightComponent::SetLightEnabledConcrete(
        bool bEnabled,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_bEnabled == bEnabled)
        {
            return false;
        }

        m_bEnabled = bEnabled;
        AdvanceLightRevision();
        NotifySerializedAuthoredPropertyChanged();
        return true;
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

    bool DirectionalLightComponent::ApplyLightingSettings(const DirectionalShadowSettings& settings, bool prepared) noexcept
    {
        if (!settings.IsValid() || (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty()))
            return false;
        if (!prepared && m_Shadow == settings) return true;
        m_Shadow = settings;
        AdvanceLightRevision();
        NotifySerializedAuthoredPropertyChanged();
        return true;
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
