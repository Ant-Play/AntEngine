#pragma once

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

namespace Ant::Editor
{
    inline constexpr double AntEditorDemoCameraZ = -1.5;

    inline void BuildAntEditorDemoScene(Ant::Scene::World& world)
    {
        auto frontMeshAsset = std::make_shared<Ant::Asset::StaticMeshAsset>(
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

        const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("EditorCamera");
        const Ant::Scene::ActorHandle frontMeshHandle = world.SpawnActor("EditorTriangle");
        const Ant::Scene::ActorHandle backMeshHandle = world.SpawnActor("EditorBackTriangle");

        if (Ant::Scene::Actor* cameraActor = world.ResolveActor(cameraHandle))
        {
            cameraActor->SetDebugLabel("Editor Camera");
            Ant::Scene::CameraComponent& camera =
                cameraActor->AddComponent<Ant::Scene::CameraComponent>();
            camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);
            cameraActor->SetRootComponent(&camera);
            cameraActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, AntEditorDemoCameraZ));
        }

        if (Ant::Scene::Actor* frontMeshActor = world.ResolveActor(frontMeshHandle))
        {
            frontMeshActor->SetDebugLabel("Editor Triangle");
            Ant::Scene::StaticMeshComponent& staticMesh =
                frontMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(frontMeshAsset);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(1.0f, 0.78f, 0.20f, 1.0f));
            frontMeshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            backMeshActor->SetDebugLabel("Editor Back Triangle");
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(backMeshAsset);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f));
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }
    }
}
