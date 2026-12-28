#include "ManagedComponentReflection.h"

#include "SceneReflection.h"

#include <exception>

namespace Ant::Script
{
    using namespace Ant::Reflection;

    SceneManagedBinding::SceneManagedBinding()
    {
        m_Key = Value::FromString("");
        m_Value = Value::FromString("{}");
    }

    bool SceneManagedSlot::CaptureWrite(
        const void* target, const FrozenPropertyIdentity& property, const Value& current,
        std::uint64_t& identity, std::uint64_t& candidate)
    {
        return CapturePreparedAuthoredPropertyAuthorization(target, property, current, identity, candidate);
    }

    namespace
    {
        template <PropertyValueType Kind>
        PropertyValue DefaultValue()
        {
            if constexpr (Kind == PropertyValueType::Bool) return PropertyValue::FromBool(false);
            if constexpr (Kind == PropertyValueType::Int64) return PropertyValue::FromInt64(0);
            if constexpr (Kind == PropertyValueType::Double) return PropertyValue::FromDouble(0);
            if constexpr (Kind == PropertyValueType::String) return PropertyValue::FromString("");
            if constexpr (Kind == PropertyValueType::SceneObjectReference) return PropertyValue::FromSceneObjectReference({});
            if constexpr (Kind == PropertyValueType::AssetReference) return PropertyValue::FromAssetReference("");
        }

        template <class Slot>
        TypeInfo MakeType(std::string name)
        {
            TypeInfo type(TypeId::For<Slot>(), std::move(name), "Managed", sizeof(Slot));
            type.SetBaseType(TypeId::For<Ant::Scene::ActorComponent>(), "ActorComponent");
            type.SetConstructible(true);
            return type;
        }

        template <class Slot, PropertyValue SceneManagedSlot::*Member>
        PropertyInfo SlotProperty(
            std::string name, PropertyValueType kind, bool editable,
            std::optional<SceneObjectReferenceMetadata> reference = {},
            PropertyInfo::ValueDomainValidator validate = {})
        {
            const auto flags = editable ? PropertyFlags::Editable | PropertyFlags::Serializable
                                        : PropertyFlags::Serializable;
            const bool patchable = reference && !reference->IsRequired();
            PropertyInfo property(
                std::move(name), kind, flags, PropertyTransactionPolicy::AutomaticValue,
                [](const void* instance) {
                    return PropertyAccessResult::Success(static_cast<const Slot*>(instance)->*Member);
                },
                [](void* instance, const PropertyValue& value) {
                    return static_cast<Slot*>(instance)->template Set<Member>(value)
                        ? PropertyAccessResult::Success()
                        : PropertyAccessResult::Failure("managed field is locked by a world publication");
                }, {}, std::move(validate), {}, std::move(reference));
            property = PropertyInfo::WithPreparedWrite<Slot, PropertyValue>(
                std::move(property),
                {&Slot::CaptureWrite, &Slot::template ApplyWrite<Slot, Member>},
                [](const PropertyValue& value) { return value; });
            if (kind != PropertyValueType::SceneObjectReference)
                return property;
            using Op = Ant::Scene::PreparedSceneObjectReferenceOperation;
            return PropertyInfo::WithSceneObjectReferenceAccess<Slot>(
                std::move(property),
                {.m_CaptureAuthorization = &Slot::CaptureReference,
                 .m_ValidateExpected = &Slot::template ValidateReference<Slot, Member>,
                 .m_ApplyNull = patchable ? &Slot::template PatchReference<Slot, Member, Op::ApplyNull> : nullptr,
                 .m_RestoreExpected = patchable ? &Slot::template PatchReference<Slot, Member, Op::RestoreExpected> : nullptr});
        }

        template <class Slot>
        RegistrationResult RegisterType(TypeRegistry& registry, TypeInfo type)
        {
            return Ant::Scene::RegisterSceneComponentReflection(registry,
                {.m_TypeInfo = std::move(type), .m_RuntimeType = typeid(Slot),
                 .m_Factory = []() -> Ant::UniquePtr<Ant::Scene::ActorComponent> {
                    return Ant::MakeUnique<Slot>();
                 }});
        }

        template <PropertyValueType Kind>
        RegistrationResult RegisterField(TypeRegistry& registry, ManagedFieldKind field)
        {
            using Slot = SceneManagedTypedField<Kind>;
            auto type = MakeType<Slot>(std::string(ManagedFieldComponentType(field)));
            type.AddProperty(SlotProperty<Slot, &SceneManagedSlot::m_Key>(
                "FieldId", PropertyValueType::String, false));
            type.AddProperty(SlotProperty<Slot, &SceneManagedSlot::m_Binding>(
                "Binding", PropertyValueType::SceneObjectReference, false,
                SceneObjectReferenceMetadata::Component(true, std::string(ManagedComponentTypeName))));

            std::optional<SceneObjectReferenceMetadata> reference;
            if constexpr (Kind == PropertyValueType::SceneObjectReference)
                reference = SceneObjectReferenceMetadata::Actor(false);
            type.AddProperty(SlotProperty<Slot, &SceneManagedSlot::m_Value>(
                "Value", Kind, true, std::move(reference),
                [field](const PropertyValue& value) {
                    try
                    {
                        ValidateManagedFieldValue(field, value);
                        return PropertyValidationResult::Success();
                    }
                    catch (const std::exception& error)
                    {
                        return PropertyValidationResult::Failure(error.what());
                    }
                }));
            return RegisterType<Slot>(registry, std::move(type));
        }
    }

    template <PropertyValueType Kind>
    SceneManagedTypedField<Kind>::SceneManagedTypedField()
    {
        m_Key = PropertyValue::FromString("");
        m_Binding = PropertyValue::FromSceneObjectReference({});
        m_Value = DefaultValue<Kind>();
    }

    RegistrationResult RegisterManagedComponentReflection(TypeRegistry& registry)
    {
        auto type = MakeType<SceneManagedBinding>(std::string(ManagedComponentTypeName));
        type.AddProperty(SlotProperty<SceneManagedBinding, &SceneManagedSlot::m_Key>(
            "TypeId", PropertyValueType::String, false));
        type.AddProperty(SlotProperty<SceneManagedBinding, &SceneManagedSlot::m_Value>(
            "LegacyArguments", PropertyValueType::String, false));
        auto result = RegisterType<SceneManagedBinding>(registry, std::move(type));
        if (!result.m_bSuccess)
            return result;
        result = RegisterField<PropertyValueType::Bool>(registry, ManagedFieldKind::Boolean);
        if (!result.m_bSuccess) return result;
        result = RegisterField<PropertyValueType::Int64>(registry, ManagedFieldKind::Int64);
        if (!result.m_bSuccess) return result;
        result = RegisterField<PropertyValueType::Double>(registry, ManagedFieldKind::Float64);
        if (!result.m_bSuccess) return result;
        result = RegisterField<PropertyValueType::String>(registry, ManagedFieldKind::String);
        if (!result.m_bSuccess) return result;
        result = RegisterField<PropertyValueType::SceneObjectReference>(registry, ManagedFieldKind::Actor);
        if (!result.m_bSuccess) return result;
        return RegisterField<PropertyValueType::AssetReference>(registry, ManagedFieldKind::Asset);
    }
}
