#pragma once

#include "GameplayQueries.h"
#include "Identifiers/SceneObjectId.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Serialization { struct SceneDocument; }
namespace Ant::Script { struct ManagedComponentSchema; }

namespace Ant::Game
{
    struct LegacyGameplayCollider final
    {
        Ant::Scene::SceneObjectId m_Actor;
        CollisionKind m_Kind;
        Ant::Math::Vector3 m_Center;
        Ant::Math::Vector3 m_HalfExtents;
    };

    struct LegacyGameplayComponent final
    {
        Ant::Scene::SceneObjectId m_Actor;
        std::string m_Type;
        std::string m_Arguments;
    };

    struct LegacyGameplayBindings
    {
        std::vector<LegacyGameplayCollider> m_Colliders;
        std::vector<LegacyGameplayComponent> m_Components;
        std::string m_SourceDigest;

        // An opened scene may have incorporated these exact old bindings into
        // its own versioned document. A subsequently edited sidecar is a conflict.
        [[nodiscard]] bool UseSidecar(std::string_view importedDigest, std::string_view sceneId) const;
        void CheckConflicts(const Ant::Serialization::SceneDocument& document,
                            const Ant::Script::ManagedComponentSchema* schema = nullptr) const;
    };

    using LegacyGameplayBindingIndex = std::map<std::string, LegacyGameplayBindings, std::less<>>;
    [[nodiscard]] LegacyGameplayBindingIndex ReadLegacyGameplayBindingIndex(std::string_view configBytes);
    [[nodiscard]] std::optional<LegacyGameplayBindings> ReadLegacyGameplayBindings(
        const std::filesystem::path& configFile, std::string_view sceneId);
}
