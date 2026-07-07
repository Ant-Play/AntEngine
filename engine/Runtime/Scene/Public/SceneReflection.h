#pragma once

#include "ActorComponent.h"
#include "TypeRegistry.h"

#include <memory>
#include <string>

namespace Ant::Scene
{
    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneReflection(
        Ant::Reflection::TypeRegistry& registry);

    [[nodiscard]] std::unique_ptr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName);

    [[nodiscard]] std::string GetComponentReflectionTypeName(const ActorComponent& component);
}
