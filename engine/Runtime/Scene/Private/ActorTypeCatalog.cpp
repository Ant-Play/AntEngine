#include "ActorTypeCatalog.h"

#include "Actor.h"
#include "DetachedSceneObjectValidator.h"

#include <stdexcept>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        Ant::UniquePtr<Actor> MakeBaseActor(std::string authoredName)
        {
            return Ant::MakeUnique<Actor>(std::move(authoredName));
        }
    }

    ActorTypeDescriptor::ActorTypeDescriptor(
        std::string reflectedTypeName,
        Ant::Reflection::TypeId typeId,
        std::type_index runtimeType,
        ActorFactory ordinaryFactory,
        ActorFactory detachedFactory)
        : m_ReflectedTypeName(std::move(reflectedTypeName))
        , m_TypeId(typeId)
        , m_RuntimeType(runtimeType)
        , m_OrdinaryFactory(ordinaryFactory)
        , m_DetachedFactory(detachedFactory)
    {
    }

    const std::string& ActorTypeDescriptor::GetReflectedTypeName() const noexcept
    {
        return m_ReflectedTypeName;
    }

    Ant::Reflection::TypeId ActorTypeDescriptor::GetTypeId() const noexcept
    {
        return m_TypeId;
    }

    std::type_index ActorTypeDescriptor::GetRuntimeType() const noexcept
    {
        return m_RuntimeType;
    }

    ActorTypeCatalog::ActorTypeCatalog()
    {
        const Ant::Reflection::RegistrationResult result = RegisterType<Actor>(
            "Actor",
            &MakeBaseActor);
        if (!result.m_bSuccess)
        {
            throw std::logic_error(
                "failed to install base Actor type in ActorTypeCatalog: "
                + result.m_Message);
        }
    }

    Ant::Reflection::RegistrationResult ActorTypeCatalog::RegisterTypeInternal(
        ActorTypeDescriptor descriptor)
    {
        if (m_bFrozen)
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor type catalog is frozen; cannot register type '"
                + descriptor.m_ReflectedTypeName + "'");
        }
        if (descriptor.m_ReflectedTypeName.empty())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor reflected type name cannot be empty");
        }
        if (!descriptor.m_TypeId.IsValid())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor type '" + descriptor.m_ReflectedTypeName
                + "' has an invalid TypeId");
        }
        if (descriptor.m_RuntimeType == std::type_index(typeid(void)))
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor type '" + descriptor.m_ReflectedTypeName
                + "' has an invalid runtime type");
        }
        if (descriptor.m_OrdinaryFactory == nullptr
            || descriptor.m_DetachedFactory == nullptr)
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor type '" + descriptor.m_ReflectedTypeName
                + "' requires an ordinary factory and a detached factory");
        }
        if (m_ByName.find(descriptor.m_ReflectedTypeName) != m_ByName.end())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor reflected type name already registered: "
                + descriptor.m_ReflectedTypeName);
        }
        const auto typeIdFound = m_ByTypeId.find(descriptor.m_TypeId.GetValue());
        if (typeIdFound != m_ByTypeId.end())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor TypeId already registered as: "
                + typeIdFound->second->m_ReflectedTypeName);
        }
        const auto runtimeFound = m_ByRuntimeType.find(descriptor.m_RuntimeType);
        if (runtimeFound != m_ByRuntimeType.end())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor runtime type already registered as: "
                + runtimeFound->second->m_ReflectedTypeName);
        }

        const std::type_index runtimeType = descriptor.m_RuntimeType;
        const std::uintptr_t typeId = descriptor.m_TypeId.GetValue();
        const std::string reflectedTypeName = descriptor.m_ReflectedTypeName;
        auto [nameIt, bNameInserted] = m_ByName.emplace(
            reflectedTypeName,
            std::move(descriptor));
        if (!bNameInserted)
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "actor reflected type name already registered: "
                + nameIt->first);
        }

        bool bTypeIdInserted = false;
        bool bRuntimeInserted = false;
        try
        {
            bTypeIdInserted = m_ByTypeId.emplace(
                typeId,
                &nameIt->second).second;
            if (bTypeIdInserted)
            {
                bRuntimeInserted = m_ByRuntimeType.emplace(
                    runtimeType,
                    &nameIt->second).second;
            }
        }
        catch (...)
        {
            if (bRuntimeInserted)
            {
                m_ByRuntimeType.erase(runtimeType);
            }
            if (bTypeIdInserted)
            {
                m_ByTypeId.erase(typeId);
            }
            m_ByName.erase(nameIt);
            throw;
        }

        if (!bTypeIdInserted)
        {
            m_ByName.erase(nameIt);
            return Ant::Reflection::RegistrationResult::Failure(
                "actor TypeId is already registered");
        }
        if (!bRuntimeInserted)
        {
            m_ByTypeId.erase(typeId);
            m_ByName.erase(nameIt);
            return Ant::Reflection::RegistrationResult::Failure(
                "actor runtime type is already registered");
        }

        return Ant::Reflection::RegistrationResult::Success();
    }

    Ant::Reflection::RegistrationResult ActorTypeCatalog::Freeze(
        const Ant::Reflection::TypeRegistry& registry)
    {
        if (m_bFrozen)
        {
            if (m_FrozenRegistry == &registry)
            {
                return Ant::Reflection::RegistrationResult::Success();
            }
            return Ant::Reflection::RegistrationResult::Failure(
                "actor type catalog is already frozen against a different reflection registry");
        }

        const CompatibilityResult compatibility = CheckCompatibility(registry);
        if (compatibility.m_Issue != CompatibilityIssue::None)
        {
            switch (compatibility.m_Issue)
            {
            case CompatibilityIssue::RegistryNotFrozen:
                return Ant::Reflection::RegistrationResult::Failure(
                    "actor type catalog requires a frozen reflection registry");
            case CompatibilityIssue::MissingType:
                return Ant::Reflection::RegistrationResult::Failure(
                    "actor catalog type is missing from reflection registry: "
                    + compatibility.m_Descriptor->m_ReflectedTypeName);
            case CompatibilityIssue::TypeIdMismatch:
                return Ant::Reflection::RegistrationResult::Failure(
                    "actor catalog TypeId does not match reflected type: "
                    + compatibility.m_Descriptor->m_ReflectedTypeName);
            case CompatibilityIssue::NotConstructible:
                return Ant::Reflection::RegistrationResult::Failure(
                    "actor catalog type is not constructible: "
                    + compatibility.m_Descriptor->m_ReflectedTypeName);
            case CompatibilityIssue::DoesNotInheritActor:
                return Ant::Reflection::RegistrationResult::Failure(
                    "actor catalog type does not inherit from reflected Actor: "
                    + compatibility.m_Descriptor->m_ReflectedTypeName);
            case CompatibilityIssue::None:
                break;
            }
        }
        m_FrozenRegistry = &registry;
        m_bFrozen = true;
        return Ant::Reflection::RegistrationResult::Success();
    }

    bool ActorTypeCatalog::IsCompatibleWith(
        const Ant::Reflection::TypeRegistry& registry) const noexcept
    {
        return m_bFrozen
            && CheckCompatibility(registry).m_Issue == CompatibilityIssue::None;
    }

    bool ActorTypeCatalog::IsFrozenAgainst(
        const Ant::Reflection::TypeRegistry& registry) const noexcept
    {
        return m_bFrozen && m_FrozenRegistry == &registry;
    }

    ActorTypeCatalog::CompatibilityResult ActorTypeCatalog::CheckCompatibility(
        const Ant::Reflection::TypeRegistry& registry) const noexcept
    {
        if (!registry.IsFrozen())
        {
            return CompatibilityResult{
                .m_Issue = CompatibilityIssue::RegistryNotFrozen,
            };
        }

        const Ant::Reflection::TypeId actorTypeId =
            Ant::Reflection::TypeId::For<Actor>();
        const std::size_t maximumBaseDepth = registry.GetTypes().size();

        for (const auto& [typeName, descriptor] : m_ByName)
        {
            const Ant::Reflection::TypeInfo* reflectedType =
                registry.FindType(typeName);
            if (reflectedType == nullptr)
            {
                return CompatibilityResult{
                    .m_Issue = CompatibilityIssue::MissingType,
                    .m_Descriptor = &descriptor,
                };
            }
            if (reflectedType->GetId() != descriptor.m_TypeId)
            {
                return CompatibilityResult{
                    .m_Issue = CompatibilityIssue::TypeIdMismatch,
                    .m_Descriptor = &descriptor,
                };
            }
            if (!reflectedType->IsConstructible())
            {
                return CompatibilityResult{
                    .m_Issue = CompatibilityIssue::NotConstructible,
                    .m_Descriptor = &descriptor,
                };
            }

            const Ant::Reflection::TypeInfo* current = reflectedType;
            bool bInheritsActor = false;
            for (std::size_t depth = 0; depth <= maximumBaseDepth; ++depth)
            {
                if (current->GetId() == actorTypeId)
                {
                    bInheritsActor = true;
                    break;
                }
                if (!current->GetBaseType().has_value())
                {
                    break;
                }
                current = registry.FindType(*current->GetBaseType());
                if (current == nullptr)
                {
                    break;
                }
            }

            if (!bInheritsActor)
            {
                return CompatibilityResult{
                    .m_Issue = CompatibilityIssue::DoesNotInheritActor,
                    .m_Descriptor = &descriptor,
                };
            }
        }

        return {};
    }

    bool ActorTypeCatalog::IsFrozen() const noexcept
    {
        return m_bFrozen;
    }

    std::size_t ActorTypeCatalog::GetTypeCount() const noexcept
    {
        return m_ByName.size();
    }

    const ActorTypeDescriptor* ActorTypeCatalog::FindType(
        std::string_view reflectedTypeName) const noexcept
    {
        const auto found = m_ByName.find(reflectedTypeName);
        return found != m_ByName.end() ? &found->second : nullptr;
    }

    Ant::UniquePtr<Actor> ActorTypeCatalog::CreateActor(
        std::string_view reflectedTypeName,
        std::string authoredName) const
    {
        if (!m_bFrozen)
        {
            return nullptr;
        }

        const ActorTypeDescriptor* descriptor = FindType(reflectedTypeName);
        if (descriptor == nullptr)
        {
            return nullptr;
        }

        const std::string expectedName = authoredName;
        Ant::UniquePtr<Actor> actor =
            descriptor->m_OrdinaryFactory(authoredName);
        if (actor == nullptr
            || std::type_index(typeid(*actor)) != descriptor->m_RuntimeType
            || actor->GetName() != expectedName)
        {
            return nullptr;
        }
        return actor;
    }

    Ant::UniquePtr<Actor> ActorTypeCatalog::CreateDetachedActorShell(
        std::string_view reflectedTypeName,
        std::string authoredName) const
    {
        if (!m_bFrozen || m_FrozenRegistry == nullptr)
        {
            return nullptr;
        }

        const ActorTypeDescriptor* const descriptor =
            FindType(reflectedTypeName);
        const Ant::Reflection::TypeInfo* const reflectedType =
            m_FrozenRegistry->FindType(reflectedTypeName);
        if (descriptor == nullptr || descriptor->m_DetachedFactory == nullptr
            || reflectedType == nullptr
            || reflectedType->GetId() != descriptor->m_TypeId)
        {
            return nullptr;
        }

        const std::string expectedName = authoredName;
        Ant::UniquePtr<Actor> actor =
            descriptor->m_DetachedFactory(authoredName);
        if (actor == nullptr
            || std::type_index(typeid(*actor)) != descriptor->m_RuntimeType
            || actor->GetName() != expectedName
            || !DetachedSceneObjectValidator::IsCanonicalActorShell(*actor)
            || !DetachedSceneObjectValidator::HasValidSerializableDefaults(
                *m_FrozenRegistry,
                *reflectedType,
                actor.Get()))
        {
            return nullptr;
        }
        return actor;
    }

    std::string_view ActorTypeCatalog::GetReflectedTypeName(
        const Actor& actor) const noexcept
    {
        const auto found = m_ByRuntimeType.find(std::type_index(typeid(actor)));
        return found != m_ByRuntimeType.end()
            ? std::string_view(found->second->m_ReflectedTypeName)
            : std::string_view{};
    }
}
