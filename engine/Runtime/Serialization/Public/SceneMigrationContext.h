#pragma once

#include "AssetId.h"

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    class ActorTypeCatalog;
}

namespace Ant::Serialization
{
    struct SceneMigrationContext final
    {
        Ant::Asset::AssetId m_SceneAssetId;
        int m_SourceVersion = -1;
    };

    struct SceneValidationServices final
    {
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        const Ant::Scene::ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
        [[nodiscard]] bool IsValid() const noexcept;
    };
}
