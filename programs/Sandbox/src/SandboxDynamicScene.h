#pragma once

#include "Actor.h"
#include "ActorHandle.h"
#include "World.h"

#include "Math/Vector.h"

#include <cstdint>

namespace Ant::Sandbox
{
    inline constexpr double SandboxDemoCameraZ = -1.5;

    struct SandboxDynamicSceneState
    {
        Ant::Scene::ActorHandle m_CameraActor;
        Ant::Scene::ActorHandle m_MeshActor;
        Ant::Scene::ActorHandle m_BackMeshActor;
        std::uint64_t m_FrameIndex = 0;
        double m_ElapsedSeconds = 0.0;
    };

    inline void TickSandboxDynamicScene(
        Ant::Scene::World& world,
        SandboxDynamicSceneState& state,
        double deltaSeconds)
    {
        state.m_ElapsedSeconds += deltaSeconds > 0.0 ? deltaSeconds : (1.0 / 60.0);

        if (Ant::Scene::Actor* meshActor = world.ResolveActor(state.m_MeshActor))
        {
            meshActor->SetActorLocation(Ant::Math::Vector3(
                0.25 * state.m_ElapsedSeconds,
                0.12 * state.m_ElapsedSeconds,
                0.0));
        }

        if (Ant::Scene::Actor* cameraActor = world.ResolveActor(state.m_CameraActor))
        {
            cameraActor->SetActorLocation(Ant::Math::Vector3(
                0.0,
                -0.05 * state.m_ElapsedSeconds,
                SandboxDemoCameraZ));
        }

        ++state.m_FrameIndex;
    }
}
