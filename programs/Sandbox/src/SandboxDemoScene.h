#pragma once

#include "SandboxDynamicScene.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include "Math/Color.h"
#include "Math/Vector.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Ant::Sandbox
{
    inline std::shared_ptr<Ant::Asset::StaticMeshAsset> BuildSandboxDemoScene(
        Ant::Scene::World& world,
        SandboxDynamicSceneState& dynamicSceneState)
    {
        auto demoMeshAsset = std::make_shared<Ant::Asset::StaticMeshAsset>(
            std::vector<Ant::Asset::StaticMeshVertex>{
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(-0.25, -0.82, 0.0) },
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.25, -0.82, 0.0) },
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, -0.38, 0.0) },
            },
            std::vector<std::uint32_t>{ 2u, 1u, 0u });
        auto backMeshAsset = std::make_shared<Ant::Asset::StaticMeshAsset>(
            std::vector<Ant::Asset::StaticMeshVertex>{
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(-0.55, -0.90, 0.0) },
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.55, -0.90, 0.0) },
                Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.08, 0.0) },
            },
            std::vector<std::uint32_t>{ 2u, 1u, 0u });

        const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("SandboxCamera");
        const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("SandboxTriangle");
        const Ant::Scene::ActorHandle backMeshHandle = world.SpawnActor("SandboxBackTriangle");
        dynamicSceneState.m_CameraActor = cameraHandle;
        dynamicSceneState.m_MeshActor = meshHandle;
        dynamicSceneState.m_BackMeshActor = backMeshHandle;

        if (Ant::Scene::Actor* cameraActor = world.ResolveActor(cameraHandle))
        {
            Ant::Scene::CameraComponent& camera =
                cameraActor->AddComponent<Ant::Scene::CameraComponent>();
            camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);
            cameraActor->SetRootComponent(&camera);
            cameraActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, SandboxDemoCameraZ));
        }

        if (Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(demoMeshAsset);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(1.0f, 0.78f, 0.20f, 1.0f));
            meshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(backMeshAsset);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f));
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }

        return demoMeshAsset;
    }
}
