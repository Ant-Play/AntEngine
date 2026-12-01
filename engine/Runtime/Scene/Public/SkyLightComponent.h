#pragma once
#include "LightingSettings.h"
#include "SceneComponent.h"
#include "AssetHandle.h"
#include "AssetReference.h"
#include <utility>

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
        const Ant::Asset::AssetReference& GetEnvironmentReference() const noexcept
        {
            return m_Environment;
        }
        void SetEnvironmentReference(Ant::Asset::AssetReference reference) noexcept
        {
            (void)ApplyEnvironmentReference(std::move(reference), false);
        }
        Ant::Asset::AssetHandle GetLoadedEnvironmentHandle() const noexcept
        {
            return m_EnvironmentHandle;
        }
        void SetLoadedEnvironmentHandle(Ant::Asset::AssetHandle handle) noexcept
        {
            if (m_EnvironmentHandle == handle)
                return;
            m_EnvironmentHandle = handle;
            NotifyDerivedComponentChanged();
        }

      private:
        friend class LightingPropertyAccess;
        bool ApplyEnvironmentReference(Ant::Asset::AssetReference reference, bool prepared) noexcept
        {
            if (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty())
                return false;
            if (m_Environment != reference)
            {
                m_Environment = std::move(reference);
                m_EnvironmentHandle = {};
                NotifySerializedAuthoredPropertyChanged();
            }
            return true;
        }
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
        Ant::Asset::AssetReference m_Environment;
        Ant::Asset::AssetHandle m_EnvironmentHandle;
    };
} // namespace Ant::Scene
