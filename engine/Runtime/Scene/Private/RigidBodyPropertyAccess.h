#pragma once

#include "PreparedAuthoredPropertyAccess.h"
#include "RigidBodyComponent.h"
#include "TypeInfo.h"

namespace Ant::Scene
{
    class RigidBodyPropertyAccess
    {
        template <auto Member>
        static void Add(Ant::Reflection::TypeInfo& type, const char* name, const char* display)
        {
            using namespace Ant::Reflection;
            using Value = std::remove_cvref_t<decltype(RigidBodySettings{}.*Member)>;
            using Traits = PropertyValueTraits<Value>;
            const auto valueType = Traits::ToValue(RigidBodySettings{}.*Member).GetType();
            type.AddProperty(PropertyInfo::CreateWithPreparedWrite<RigidBodyComponent, Value>(
                name, valueType, PropertyFlags::Editable | PropertyFlags::Serializable | PropertyFlags::DefaultIfMissing,
                PropertyTransactionPolicy::AutomaticValue,
                [](const RigidBodyComponent& component) { return component.GetSettings().*Member; },
                [](RigidBodyComponent& component, Value value) {
                    auto next = component.GetSettings();
                    next.*Member = value;
                    (void)component.SetSettings(next);
                },
                PreparedPropertyWriteAccess<RigidBodyComponent, Value>{
                    .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                    .m_Apply = [](void* target, Value&& value, const FrozenPropertyIdentity& property,
                                  std::uint64_t authorization, std::uint64_t association) noexcept {
                        auto* member = PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
                            target, property, authorization, association);
                        if (!member) return false;
                        auto& component = *static_cast<RigidBodyComponent*>(member);
                        auto next = component.GetSettings();
                        next.*Member = value;
                        return component.Apply(next, true);
                    }},
                PropertyEditorMetadata{.m_DisplayName = display, .m_Category = "Rigid Body"},
                [](const PropertyValue& value) {
                    RigidBodySettings settings;
                    settings.*Member = Traits::FromValue(value);
                    return settings.IsValid() ? PropertyValidationResult::Success() :
                        PropertyValidationResult::Failure("rigid body setting outside its supported range");
                }));
        }

      public:
        static void AddProperties(Ant::Reflection::TypeInfo& type)
        {
            using S = RigidBodySettings;
            Add<&S::m_Motion>(type, "Motion", "Motion (0 Static, 1 Kinematic, 2 Dynamic)");
            Add<&S::m_MassKg>(type, "MassKg", "Mass (kg)");
            Add<&S::m_Friction>(type, "Friction", "Friction");
            Add<&S::m_Restitution>(type, "Restitution", "Restitution");
            Add<&S::m_HingeAxis>(type, "HingeAxis", "Hinge Axis (local, zero for free)");
            Add<&S::m_HingeOffset>(type, "HingeOffset", "Hinge Pivot From Box Center (m)");
            Add<&S::m_HingeLimit>(type, "HingeLimit", "Swing Limit (degrees)");
            Add<&S::m_HingeFriction>(type, "HingeFriction", "Hinge Friction (N m)");
            Add<&S::m_Travel>(type, "Travel", "Kinematic Travel (world m)");
            Add<&S::m_Period>(type, "Period", "Kinematic Round Trip (s)");
        }
    };
}
