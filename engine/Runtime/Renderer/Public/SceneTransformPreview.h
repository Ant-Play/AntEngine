#pragma once

#include "ActorHandle.h"
#include "SceneComponent.h"
#include "Math/Transform.h"

namespace Ant::Render
{
    // Re-evaluate the attachment chain. Inverting an old root would fail
    // on zero scale and lose non-uniform parent scaling. The same transform
    // is used to draw scene geometry, lights and editor collision overlays.
    inline Ant::Math::Transform PreviewPose(const Ant::Scene::SceneComponent& component,
        const Ant::Scene::SceneComponent* root,const Ant::Math::Transform* preview) noexcept
    {
        if (!preview) return component.GetWorldTransform();
        if (&component==root) return *preview;
        if (const auto* parent=component.GetAttachParent())
            return PreviewPose(*parent,root,preview) * component.GetRelativeTransform();
        return component.GetRelativeTransform();
    }

    // A transform evaluated for an editor view. The authoring world, simulation
    // and serialization never observe it. A frame may replace or clear the set.
    struct SceneTransformPreview
    {
        Ant::Scene::ActorHandle m_Actor;
        Ant::Math::Transform m_Transform;
    };
}
