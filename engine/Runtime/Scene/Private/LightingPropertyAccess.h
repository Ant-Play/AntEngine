#pragma once
#include "DirectionalLightComponent.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"
#include "TypeInfo.h"

namespace Ant::Scene
{
    class LightingPropertyAccess
    {
        template <class Component, class Settings, class Value, Value Settings::* Field>
        static void Add(Ant::Reflection::TypeInfo& type, const char* name)
        {
            using namespace Ant::Reflection;
            using Traits = PropertyValueTraits<Value>;
            const auto valueType = Traits::ToValue(Settings{}.*Field).GetType();
            type.AddProperty(PropertyInfo::CreateWithPreparedWrite<Component, Value>(
                name, valueType,
                PropertyFlags::Editable | PropertyFlags::Serializable |
                    PropertyFlags::DefaultIfMissing,
                PropertyTransactionPolicy::AutomaticValue,
                [](const Component& component) { return component.GetLightingSettings().*Field; },
                [](Component& component, Value value) {
                    Settings next = component.GetLightingSettings();
                    next.*Field = value;
                    (void)component.SetLightingSettings(next);
                },
                PreparedPropertyWriteAccess<Component, Value>{
                    .m_CaptureAuthorization =
                        &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                    .m_Apply =
                        [](void* object, Value&& value, const FrozenPropertyIdentity& property,
                           std::uint64_t authorization, std::uint64_t association) noexcept {
                            auto* base =
                                PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
                                    object, property, authorization, association);
                            if (!base)
                                return false;
                            auto& component = *static_cast<Component*>(base);
                            Settings next = component.GetLightingSettings();
                            next.*Field = value;
                            return component.ApplyLightingSettings(next, true);
                        }},
                PropertyEditorMetadata{.m_DisplayName = name, .m_Category = "Lighting"},
                [](const PropertyValue& value) {
                    Settings settings;
                    settings.*Field = Traits::FromValue(value);
                    return settings.IsValid()
                               ? PropertyValidationResult::Success()
                               : PropertyValidationResult::Failure(
                                     "lighting setting is outside its supported range");
                }));
        }

      public:
        static bool ApplySkyEnvironment(void* object, Ant::Asset::AssetReference&& value,
                                        const Ant::Reflection::FrozenPropertyIdentity& property,
                                        std::uint64_t authorization, std::uint64_t association) noexcept
        {
            auto* component = PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
                object, property, authorization, association);
            return component && static_cast<SkyLightComponent*>(component)->ApplyEnvironmentReference(
                std::move(value), true);
        }

        static void AddPoint(Ant::Reflection::TypeInfo& type)
        {
            using C = PointLightComponent;
            using S = LocalLightSettings;
            Add<C, S, Ant::Math::LinearColor, &S::m_Color>(type, "Color");
            Add<C, S, float, &S::m_Intensity>(type, "Intensity");
            Add<C, S, float, &S::m_Range>(type, "Range");
            Add<C, S, float, &S::m_SourceRadius>(type, "SourceRadius");
            Add<C, S, bool, &S::m_Enabled>(type, "Enabled");
        }

        static void AddSpot(Ant::Reflection::TypeInfo& type)
        {
            using C = SpotLightComponent;
            using S = LocalLightSettings;
            Add<C, S, float, &S::m_SourceLength>(type, "SourceLength");
            Add<C, S, float, &S::m_InnerConeAngle>(type, "InnerConeAngle");
            Add<C, S, float, &S::m_OuterConeAngle>(type, "OuterConeAngle");
        }

        static void AddDirectional(Ant::Reflection::TypeInfo& type)
        {
            using C = DirectionalLightComponent;
            using S = DirectionalShadowSettings;
            Add<C, S, bool, &S::m_CastShadows>(type, "CastShadows");
            Add<C, S, std::uint64_t, &S::m_Resolution>(type, "ShadowResolution");
            Add<C, S, float, &S::m_ConstantBias>(type, "ShadowBias");
            Add<C, S, float, &S::m_SlopeBias>(type, "ShadowSlopeBias");
            Add<C, S, float, &S::m_NormalBias>(type, "ShadowNormalBias");
        }
        static void AddSky(Ant::Reflection::TypeInfo& type)
        {
            using C = SkyLightComponent;
            using S = HemisphereLightSettings;
            Add<C, S, Ant::Math::LinearColor, &S::m_SkyColor>(type, "SkyColor");
            Add<C, S, Ant::Math::LinearColor, &S::m_GroundColor>(type, "GroundColor");
            Add<C, S, float, &S::m_Intensity>(type, "Intensity");
        }
    };
} // namespace Ant::Scene
