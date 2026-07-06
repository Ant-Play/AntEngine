#include "EditorInspectorModel.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "CameraComponent.h"
#include "EditorSelection.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <utility>

namespace Ant::Editor
{
    namespace
    {
        std::string ComponentTypeName(const Ant::Scene::ActorComponent& component)
        {
            if (dynamic_cast<const Ant::Scene::CameraComponent*>(&component) != nullptr)
            {
                return "CameraComponent";
            }

            if (dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component) != nullptr)
            {
                return "StaticMeshComponent";
            }

            if (dynamic_cast<const Ant::Scene::SceneComponent*>(&component) != nullptr)
            {
                return "SceneComponent";
            }

            return "ActorComponent";
        }
    }

    EditorInspectorSnapshot EditorInspectorModel::BuildSnapshot(
        const Ant::Scene::World& world,
        const EditorSelection& selection) const
    {
        EditorInspectorSnapshot snapshot;
        const Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill())
        {
            return snapshot;
        }

        snapshot.m_bHasActor = true;
        snapshot.m_ActorHandle = actor->GetHandle();
        snapshot.m_DisplayLabel = actor->GetDebugLabel();
        snapshot.m_WorldTransform = actor->GetActorTransform();
        if (const Ant::Scene::SceneComponent* rootComponent = actor->GetRootComponent())
        {
            snapshot.m_LocalTransform = rootComponent->GetRelativeTransform();
        }

        actor->ForEachComponent(
            [&snapshot](const Ant::Scene::ActorComponent& component)
            {
                const std::string typeName = ComponentTypeName(component);
                snapshot.m_Components.push_back(EditorInspectorComponentRow{
                    .m_Handle = component.GetHandle(),
                    .m_DisplayName = typeName,
                    .m_TypeName = typeName,
                    .m_bActive = component.IsActive(),
                });
            });

        return snapshot;
    }

    bool EditorInspectorModel::SetSelectedActorLabel(
        Ant::Scene::World& world,
        const EditorSelection& selection,
        std::string label) const
    {
        Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill())
        {
            return false;
        }

        actor->SetDebugLabel(std::move(label));
        return true;
    }

    bool EditorInspectorModel::SetSelectedActorTransform(
        Ant::Scene::World& world,
        const EditorSelection& selection,
        const Ant::Math::Transform& transform) const
    {
        Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill() || actor->GetRootComponent() == nullptr)
        {
            return false;
        }

        actor->SetActorTransform(transform);
        return true;
    }
}
