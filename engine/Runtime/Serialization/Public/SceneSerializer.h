#pragma once

#include "SerializationResult.h"

#include <string_view>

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
        [[nodiscard]] static SceneDocumentLoadResult ParseDocument(
            std::string_view text,
            const Ant::Reflection::TypeRegistry& registry,
            std::string sourceName = {});

        [[nodiscard]] static SceneLoadResult InstantiateDocument(
            const SceneDocument& document,
            Ant::Scene::World& stagingWorld,
            const Ant::Reflection::TypeRegistry& registry);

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
