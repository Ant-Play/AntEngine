#pragma once

#include <string_view>

namespace Ant::Reflection
{
    class TypeInfo;
    class TypeRegistry;
}

namespace Ant::Scene
{
    class Actor;
    class ActorComponent;
    class ActorTypeCatalog;

    class ReflectedSceneObjectTypeAccess final
    {
    public:
        [[nodiscard]] static const Ant::Reflection::TypeInfo* ResolveActor(
            const Ant::Reflection::TypeRegistry& registry,
            const ActorTypeCatalog* catalog,
            const Actor& actor,
            std::string_view expectedReflectedTypeName = {}) noexcept;

        [[nodiscard]] static const Ant::Reflection::TypeInfo* ResolveComponent(
            const Ant::Reflection::TypeRegistry& registry,
            const ActorComponent& component,
            std::string_view expectedReflectedTypeName = {}) noexcept;
    };
}
