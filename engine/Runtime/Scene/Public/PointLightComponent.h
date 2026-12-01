#pragma once

#include "LightingSettings.h"
#include "SceneComponent.h"

namespace Ant::Scene
{
    class PointLightComponent : public SceneComponent
    {
      public:
        const LocalLightSettings& GetLightingSettings() const noexcept
        {
            return m_Settings;
        }
        bool SetLightingSettings(const LocalLightSettings& settings) noexcept
        {
            return ApplyLightingSettings(settings, false);
        }

      private:
        friend class LightingPropertyAccess;
        bool ApplyLightingSettings(const LocalLightSettings& settings, bool prepared) noexcept
        {
            if (!settings.IsValid() ||
                (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty()))
                return false;
            m_Settings = settings;
            NotifySerializedAuthoredPropertyChanged();
            return true;
        }
        LocalLightSettings m_Settings;
    };
} // namespace Ant::Scene
