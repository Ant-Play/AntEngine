#pragma once

#if defined(_WIN32)
#include "Actor.h"
#include "EditorUI.h"
#include "SpotLightComponent.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "PointLightComponent.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"
#include "BoxColliderComponent.h"
#include "RigidBodyComponent.h"

namespace Ant::Editor::UI
{
    struct ActorStyle
    {
        UI::Glyph glyph;
        ImU32 tint;
        const char* type;
        int filter;
    };

    inline ActorStyle StyleOf(const Ant::Scene::Actor& actor)
    {
        using namespace Ant::Scene;
        using namespace UI;
        if (actor.GetComponent<CameraComponent>()) return {Glyph::Camera,Blue,"Camera",1};
        if (actor.GetComponent<DirectionalLightComponent>()) return {Glyph::Sun,Amber,"Directional",2};
        if (actor.GetComponent<SkyLightComponent>()) return {Glyph::Sky,Blue,"Sky light",2};
        if (actor.GetComponent<SpotLightComponent>()) return {Glyph::LightCone,Amber,"Spot light",2};
        if (actor.GetComponent<PointLightComponent>()) return {Glyph::Bulb,Amber,"Point light",2};
        if (actor.GetComponent<RigidBodyComponent>()) return {Glyph::Cube,Violet,"Rigid body",3};
        if (actor.GetComponent<StaticMeshComponent>()) return {Glyph::Cube,Accent,"Mesh",3};
        if (actor.GetComponent<BoxColliderComponent>()) return {Glyph::Crosshair,Lime,"Collider",4};
        return {Glyph::Layers,Muted,"Actor",4};
    }
}
#endif
