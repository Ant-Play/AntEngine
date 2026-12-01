#pragma once
#include "LightingSettings.h"
#include "SceneComponent.h"

namespace Ant::Scene
{
    class SkyLightComponent final : public SceneComponent
    {
      public:
        const HemisphereLightSettings& GetLightingSettings() const noexcept
        {
            return m_Settings;
        }
        bool SetLightingSettings(const HemisphereLightSettings& settings) noexcept
        {
            return ApplyLightingSettings(settings, false);
        }

      private:
        friend class LightingPropertyAccess;
        bool ApplyLightingSettings(const HemisphereLightSettings& settings, bool prepared) noexcept
        {
            if (!settings.IsValid() ||
                (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty()))
                return false;
            if (!prepared && m_Settings.m_Intensity == settings.m_Intensity &&
                m_Settings.m_SkyColor.IsNearlyEqual(settings.m_SkyColor, 0) &&
                m_Settings.m_GroundColor.IsNearlyEqual(settings.m_GroundColor, 0))
                return true;
            m_Settings = settings;
            NotifySerializedAuthoredPropertyChanged();
            return true;
        }
        HemisphereLightSettings m_Settings;
    };
} // namespace Ant::Scene
