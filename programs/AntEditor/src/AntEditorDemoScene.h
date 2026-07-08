#pragma once

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include "Math/Color.h"
#include "Math/Vector.h"
#include "Templates/SharedPtr.h"

#include <cstdint>
#include <vector>

namespace Ant::Editor
{
    inline constexpr double AntEditorDemoCameraZ = -1.5;

    inline Ant::SharedPtr<Ant::Asset::TextureAsset> BuildAntEditorCheckerTexture()
    {
        return Ant::MakeShared<Ant::Asset::TextureAsset>(
            2,
            2,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            8,
            std::vector<std::uint8_t>{
                255, 224, 64, 255,
                255, 112, 64, 255,
                32, 180, 255, 255,
                255, 255, 255, 255,
            },
            "AntEditorCheckerAlbedo");
    }

    inline void BuildAntEditorDemoScene(Ant::Scene::World& world)
    {
        auto frontMeshAsset = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
            std::vector<Ant::Asset::StaticMeshVertex>{
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(-0.25, -0.82, 0.0),
                    .m_UV = Ant::Math::Vector2(0.0, 1.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(0.25, -0.82, 0.0),
                    .m_UV = Ant::Math::Vector2(1.0, 1.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(0.0, -0.38, 0.0),
                    .m_UV = Ant::Math::Vector2(0.5, 0.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
            },
            std::vector<std::uint32_t>{ 2u, 1u, 0u });
        auto backMeshAsset = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
            std::vector<Ant::Asset::StaticMeshVertex>{
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(-0.55, -0.90, 0.0),
                    .m_UV = Ant::Math::Vector2(0.0, 1.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(0.55, -0.90, 0.0),
                    .m_UV = Ant::Math::Vector2(1.0, 1.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
                Ant::Asset::StaticMeshVertex{
                    .m_Position = Ant::Math::Vector3(0.0, 0.08, 0.0),
                    .m_UV = Ant::Math::Vector2(0.5, 0.0),
                    .m_Normal = Ant::Math::Vector3::ForwardVector(),
                },
            },
            std::vector<std::uint32_t>{ 2u, 1u, 0u });
        auto frontMaterial = Ant::MakeShared<Ant::Asset::MaterialAsset>(
            Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
            BuildAntEditorCheckerTexture(),
            "AntEditorTexturedTriangleMaterial");
        auto backMaterial = Ant::MakeShared<Ant::Asset::MaterialAsset>(
            Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f),
            nullptr,
            "AntEditorBackTriangleMaterial");

        const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("EditorCamera");
        const Ant::Scene::ActorHandle lightHandle = world.SpawnActor("EditorKeyLight");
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

        if (Ant::Scene::Actor* lightActor = world.ResolveActor(lightHandle))
        {
            lightActor->SetDebugLabel("Editor Key Light");
            Ant::Scene::DirectionalLightComponent& light =
                lightActor->AddComponent<Ant::Scene::DirectionalLightComponent>();
            light.SetLightColor(Ant::Math::LinearColor(1.0f, 0.96f, 0.88f, 1.0f));
            light.SetIntensity(1.0f);
            lightActor->SetRootComponent(&light);
        }

        if (Ant::Scene::Actor* frontMeshActor = world.ResolveActor(frontMeshHandle))
        {
            frontMeshActor->SetDebugLabel("Editor Triangle");
            Ant::Scene::StaticMeshComponent& staticMesh =
                frontMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(frontMeshAsset);
            staticMesh.SetMaterial(frontMaterial);
            frontMeshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            backMeshActor->SetDebugLabel("Editor Back Triangle");
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMesh(backMeshAsset);
            staticMesh.SetMaterial(backMaterial);
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }
    }
}
