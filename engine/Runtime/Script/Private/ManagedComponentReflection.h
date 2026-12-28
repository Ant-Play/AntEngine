#pragma once

#include "ActorComponent.h"
#include "ManagedComponent.h"

namespace Ant::Script
{
    // These records remain loadable without a project assembly. Their identity
    // and reference metadata belong to the scene's native type registry.
    class SceneManagedSlot : public Ant::Scene::ActorComponent
    {
    public:
        using Value = Ant::Reflection::PropertyValue;
        Value m_Key;
        Value m_Value;
        Value m_Binding;

        template <Value SceneManagedSlot::*Member>
        bool Set(Value value)
        {
            if (!CanMutateAuthoredProperty()) return false;
            if (!(this->*Member).IsSemanticallyEqual(value))
            {
                this->*Member = std::move(value);
                NotifySerializedAuthoredPropertyChanged();
            }
            return true;
        }

        static bool CaptureWrite(
            const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
            const Value& current, std::uint64_t& identity, std::uint64_t& candidate);

        static bool CaptureReference(
            const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
            Ant::Scene::SceneObjectId expected, std::uint64_t& identity, std::uint64_t& context)
        {
            return CapturePreparedReferenceAuthorization(target, property, expected, identity, context);
        }

        template <class Slot, Value SceneManagedSlot::*Member>
        static bool ValidateReference(
            const void* target, Ant::Scene::SceneObjectId expected,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t identity, std::uint64_t context) noexcept
        {
            return ClaimPreparedReferenceAuthorization(target, property, expected, identity, context,
                Ant::Scene::PreparedSceneObjectReferenceOperation::ValidateExpected)
                && (static_cast<const Slot*>(target)->*Member).AsSceneObjectReference().m_Id == expected;
        }

        template <class Slot, Value SceneManagedSlot::*Member, Ant::Scene::PreparedSceneObjectReferenceOperation Op>
        static void PatchReference(
            void* target, Ant::Scene::SceneObjectId expected,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t identity, std::uint64_t context) noexcept
        {
            if (!ClaimPreparedReferenceAuthorization(target, property, expected, identity, context, Op))
                return;
            static_cast<Slot*>(target)->*Member = Value::FromSceneObjectReference(
                Op == Ant::Scene::PreparedSceneObjectReferenceOperation::ApplyNull
                    ? Ant::Scene::SceneObjectId{} : expected);
        }

        template <class Slot, Value SceneManagedSlot::*Member>
        static bool ApplyWrite(
            void* target, Value&& value, const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t identity, std::uint64_t candidate) noexcept
        {
            auto& slot = *static_cast<Slot*>(target);
            if (!ClaimPreparedAuthoredPropertyAuthorization(target, property, identity, candidate))
                return false;
            slot.*Member = std::move(value);
            slot.NotifySerializedAuthoredPropertyChanged();
            return true;
        }
    };

    class SceneManagedBinding final : public SceneManagedSlot
    {
    public:
        SceneManagedBinding();
    };

    class SceneManagedField : public SceneManagedSlot {};

    template <Ant::Reflection::PropertyValueType Kind>
    class SceneManagedTypedField final : public SceneManagedField
    {
    public:
        SceneManagedTypedField();
    };
}
