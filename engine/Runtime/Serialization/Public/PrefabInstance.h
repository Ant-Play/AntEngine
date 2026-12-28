#pragma once

#include "AssetReference.h"
#include "Identifiers/SceneObjectId.h"

#include <compare>
#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace Ant::Serialization
{
    struct PrefabOverride final
    {
        Ant::Scene::SceneObjectId m_TemplateObject;
        std::string m_Property;

        auto operator<=>(const PrefabOverride&) const = default;
    };

    // A property's explicit override value lives on the corresponding expanded scene object.
    // Unmodified runtime readers use the same expanded actors as ordinary scenes.
    struct PrefabInstance final
    {
        Ant::Asset::AssetReference m_Asset;
        std::uint64_t m_Revision = 0;
        Ant::Scene::SceneObjectId m_Actor;
        std::map<Ant::Scene::SceneObjectId, Ant::Scene::SceneObjectId> m_Mapping;
        std::set<PrefabOverride> m_Overrides;
        // Scene-owned sibling components have stable IDs but no template counterpart.
        std::set<Ant::Scene::SceneObjectId> m_LocalComponents;
    };
}
