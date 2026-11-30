#pragma once

#include "Actor.h"
#include "Templates/UniquePtr.h"
#include "TypeRegistry.h"

#include <cstddef>
#include <cstdint>
#include <concepts>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <typeindex>
#include <utility>

namespace Ant::Scene
{
    using ActorFactory = Ant::UniquePtr<Actor> (*)(std::string authoredName);

    struct ActorTypeDescriptor final
    {
    public:
        [[nodiscard]] const std::string& GetReflectedTypeName() const noexcept;
        [[nodiscard]] Ant::Reflection::TypeId GetTypeId() const noexcept;
        [[nodiscard]] std::type_index GetRuntimeType() const noexcept;

    private:
        friend class ActorTypeCatalog;

        ActorTypeDescriptor(
            std::string reflectedTypeName,
            Ant::Reflection::TypeId typeId,
            std::type_index runtimeType,
            ActorFactory ordinaryFactory,
            ActorFactory detachedFactory);

        std::string m_ReflectedTypeName;
        Ant::Reflection::TypeId m_TypeId;
        std::type_index m_RuntimeType{ typeid(void) };
        ActorFactory m_OrdinaryFactory = nullptr;
        ActorFactory m_DetachedFactory = nullptr;
    };

    class ActorTypeCatalog final
    {
    public:
        ActorTypeCatalog();

        ActorTypeCatalog(const ActorTypeCatalog&) = delete;
        ActorTypeCatalog& operator=(const ActorTypeCatalog&) = delete;
        ActorTypeCatalog(ActorTypeCatalog&&) = delete;
        ActorTypeCatalog& operator=(ActorTypeCatalog&&) = delete;

        template <typename TActor>
            requires std::derived_from<TActor, Actor>
        [[nodiscard]] Ant::Reflection::RegistrationResult RegisterType(
            std::string reflectedTypeName,
            ActorFactory factory)
        {
            return RegisterType<TActor>(
                std::move(reflectedTypeName),
                factory,
                factory);
        }

        template <typename TActor>
            requires std::derived_from<TActor, Actor>
        [[nodiscard]] Ant::Reflection::RegistrationResult RegisterType(
            std::string reflectedTypeName,
            ActorFactory ordinaryFactory,
            ActorFactory detachedFactory)
        {
            return RegisterTypeInternal(ActorTypeDescriptor(
                std::move(reflectedTypeName),
                Ant::Reflection::TypeId::For<TActor>(),
                std::type_index(typeid(TActor)),
                ordinaryFactory,
                detachedFactory));
        }

        [[nodiscard]] Ant::Reflection::RegistrationResult Freeze(
            const Ant::Reflection::TypeRegistry& registry);
        [[nodiscard]] bool IsCompatibleWith(
            const Ant::Reflection::TypeRegistry& registry) const noexcept;
        [[nodiscard]] bool IsFrozenAgainst(
            const Ant::Reflection::TypeRegistry& registry) const noexcept;

        [[nodiscard]] bool IsFrozen() const noexcept;
        [[nodiscard]] std::size_t GetTypeCount() const noexcept;
        [[nodiscard]] const ActorTypeDescriptor* FindType(
            std::string_view reflectedTypeName) const noexcept;
        [[nodiscard]] Ant::UniquePtr<Actor> CreateActor(
            std::string_view reflectedTypeName,
            std::string authoredName) const;
        [[nodiscard]] Ant::UniquePtr<Actor> CreateDetachedActorShell(
            std::string_view reflectedTypeName,
            std::string authoredName) const;
        [[nodiscard]] std::string_view GetReflectedTypeName(
            const Actor& actor) const noexcept;

    private:
        enum class CompatibilityIssue : std::uint8_t
        {
            None,
            RegistryNotFrozen,
            MissingType,
            TypeIdMismatch,
            NotConstructible,
            DoesNotInheritActor,
        };

        struct CompatibilityResult final
        {
            CompatibilityIssue m_Issue = CompatibilityIssue::None;
            const ActorTypeDescriptor* m_Descriptor = nullptr;
        };

        [[nodiscard]] CompatibilityResult CheckCompatibility(
            const Ant::Reflection::TypeRegistry& registry) const noexcept;
        [[nodiscard]] Ant::Reflection::RegistrationResult RegisterTypeInternal(
            ActorTypeDescriptor descriptor);

        using DescriptorByName =
            std::map<std::string, ActorTypeDescriptor, std::less<>>;

        DescriptorByName m_ByName;
        std::map<std::uintptr_t, const ActorTypeDescriptor*> m_ByTypeId;
        std::map<std::type_index, const ActorTypeDescriptor*> m_ByRuntimeType;
        const Ant::Reflection::TypeRegistry* m_FrozenRegistry = nullptr;
        bool m_bFrozen = false;
    };
}
