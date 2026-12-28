#pragma once

#include "BoxColliderComponent.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "TypeInfo.h"

#include <type_traits>

namespace Ant::Scene
{
    class BoxColliderPropertyAccess final
    {
        template <typename Field, Field BoxColliderSettings::* Member>
        static void Add(Ant::Reflection::TypeInfo& type, const char* name, const char* displayName)
        {
            using namespace Ant::Reflection;
            using Value = std::conditional_t<std::is_enum_v<Field>, std::int64_t, Field>;
            using Traits = PropertyValueTraits<Value>;
            const auto valueType = Traits::ToValue(static_cast<Value>(BoxColliderSettings{}.*Member)).GetType();
            type.AddProperty(PropertyInfo::CreateWithPreparedWrite<BoxColliderComponent, Value>(
                name, valueType, PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const BoxColliderComponent& component) {
                    return static_cast<Value>(component.GetSettings().*Member);
                },
                [](BoxColliderComponent& component, Value value) {
                    auto settings = component.GetSettings();
                    settings.*Member = static_cast<Field>(value);
                    (void)component.SetSettings(settings);
                },
                PreparedPropertyWriteAccess<BoxColliderComponent, Value>{
                    .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                    .m_Apply =
                        [](void* target, Value&& value, const FrozenPropertyIdentity& property,
                           std::uint64_t authorization, std::uint64_t association) noexcept {
                            auto* member = PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
                                target, property, authorization, association);
                            if (!member)
                                return false;
                            auto& component = *static_cast<BoxColliderComponent*>(member);
                            auto settings = component.GetSettings();
                            settings.*Member = static_cast<Field>(value);
                            return component.ApplySettings(settings, true);
                        }},
                PropertyEditorMetadata{.m_DisplayName = displayName, .m_Category = "Collision"},
                [](const PropertyValue& property) {
                    auto settings = BoxColliderSettings{};
                    const auto value = Traits::FromValue(property);
                    const auto field = static_cast<Field>(value);
                    if constexpr (std::is_enum_v<Field>)
                    {
                        if (static_cast<Value>(field) != value)
                            return PropertyValidationResult::Failure("collision setting is outside its supported range");
                    }
                    settings.*Member = field;
                    const auto error = settings.Validate();
                    return error.empty() ? PropertyValidationResult::Success()
                                         : PropertyValidationResult::Failure(std::string(error));
                }));
        }

      public:
        static void AddProperties(Ant::Reflection::TypeInfo& type)
        {
            using Ant::Math::Vector3;
            Add<Vector3, &BoxColliderSettings::m_Center>(type, "Center", "Center");
            Add<Vector3, &BoxColliderSettings::m_HalfExtents>(type, "HalfExtents", "Half Extents");
            Add<CollisionKind, &BoxColliderSettings::m_Kind>(type, "Kind", "Kind (1 Block, 2 Trigger, 4 Interact)");
            Add<BoxColliderSpace, &BoxColliderSettings::m_Space>(
                type, "CoordinateSpace", "Coordinate Space (0 Local, 1 Legacy World Axes)");
        }
    };
} // namespace Ant::Scene
