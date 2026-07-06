#pragma once

#include "ActorHandle.h"
#include "Math/Transform.h"

#include <string>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Editor
{
    class EditorSelection;

    struct EditorInspectorComponentRow
    {
        Ant::Scene::ComponentHandle m_Handle;
        std::string m_DisplayName;
        std::string m_TypeName;
        bool m_bActive = false;
    };

    struct EditorInspectorSnapshot
    {
        bool m_bHasActor = false;
        Ant::Scene::ActorHandle m_ActorHandle;
        std::string m_DisplayLabel;
        Ant::Math::Transform m_LocalTransform = Ant::Math::Transform::Identity();
        Ant::Math::Transform m_WorldTransform = Ant::Math::Transform::Identity();
        std::vector<EditorInspectorComponentRow> m_Components;
    };

    class EditorInspectorModel final
    {
    public:
        [[nodiscard]] EditorInspectorSnapshot BuildSnapshot(
            const Ant::Scene::World& world,
            const EditorSelection& selection) const;
        [[nodiscard]] bool SetSelectedActorLabel(
            Ant::Scene::World& world,
            const EditorSelection& selection,
            std::string label) const;
        [[nodiscard]] bool SetSelectedActorTransform(
            Ant::Scene::World& world,
            const EditorSelection& selection,
            const Ant::Math::Transform& transform) const;
    };
}
