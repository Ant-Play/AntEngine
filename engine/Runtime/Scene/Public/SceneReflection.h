#pragma once

#include "ActorComponent.h"
#include "TypeRegistry.h"
#include "Templates/UniquePtr.h"

#include <string>

namespace Ant::Scene
{
    class SceneComponent;

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneReflection(
        Ant::Reflection::TypeRegistry& registry);

    [[nodiscard]] Ant::UniquePtr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName);

    [[nodiscard]] std::string GetComponentReflectionTypeName(const ActorComponent& component);

    [[nodiscard]] SceneComponent* TryGetSceneComponent(ActorComponent& component) noexcept;
    [[nodiscard]] const SceneComponent* TryGetSceneComponent(const ActorComponent& component) noexcept;
}
