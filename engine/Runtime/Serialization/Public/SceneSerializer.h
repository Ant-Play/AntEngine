#pragma once

#include "SerializationResult.h"

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    class World;
}

namespace Ant::Serialization
{
    class SceneSerializer final
    {
    public:
        [[nodiscard]] static SceneSaveResult SaveWorld(
            const Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry);

        [[nodiscard]] static SceneLoadResult LoadWorld(
            const std::string& text,
            Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry);

        [[nodiscard]] static SceneLoadResult LoadWorld(
            const std::string& text,
            Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry,
            const std::string& sourceName);
    };
}
