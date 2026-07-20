#pragma once

#include "ActorComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "Templates/UniquePtr.h"

#include <string>
#include <typeindex>

namespace Ant::Scene
{
    class SceneComponent;

    using SceneComponentFactory = Ant::UniquePtr<ActorComponent> (*)();

    struct SceneComponentReflectionDescriptor
    {
        Ant::Reflection::TypeInfo m_TypeInfo;
        std::type_index m_RuntimeType;
        SceneComponentFactory m_Factory = nullptr;
    };

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneComponentReflection(
        Ant::Reflection::TypeRegistry& registry,
        SceneComponentReflectionDescriptor descriptor);

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneReflection(
        Ant::Reflection::TypeRegistry& registry);

    [[nodiscard]] Ant::UniquePtr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName);

    [[nodiscard]] std::string GetComponentReflectionTypeName(const ActorComponent& component);

    [[nodiscard]] SceneComponent* TryGetSceneComponent(ActorComponent& component) noexcept;
    [[nodiscard]] const SceneComponent* TryGetSceneComponent(const ActorComponent& component) noexcept;
}
