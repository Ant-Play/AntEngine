#pragma once

#include "Actor.h"
#include "AssetManager.h"
#include "AssetPath.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include "Math/Color.h"
#include "Math/Vector.h"
#include "Misc/Result.h"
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

    inline Ant::Status BuildAntEditorDemoScene(
        Ant::Scene::World& world,
        Ant::Asset::AssetManager& assetManager,
        std::vector<Ant::Asset::AssetHandle>& outAcquisitions)
    {
        outAcquisitions.clear();
        outAcquisitions.reserve(3);
        const Ant::Asset::AssetPath meshPath =
            Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();
        const Ant::Asset::AssetPath materialPath =
            Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue();
        const Ant::Asset::AssetLoadResult meshLoad = assetManager.Load(meshPath);
        if (!meshLoad.IsValid())
        {
            return Ant::Status::Failure(
                "Failed to load editor demo mesh: " + meshLoad.GetErrorMessage());
        }
        if (assetManager.ResolveStaticMesh(meshLoad.m_Handle) == nullptr)
        {
            const bool bReleased = assetManager.Release(meshLoad.m_Handle);
            (void)bReleased;
            return Ant::Status::Failure("Failed to load editor demo mesh: wrong asset type");
        }

        const Ant::Asset::AssetLoadResult backMeshLoad = assetManager.Load(meshPath);
        if (!backMeshLoad.IsValid())
        {
            const bool bReleased = assetManager.Release(meshLoad.m_Handle);
            (void)bReleased;
            return Ant::Status::Failure(
                "Failed to load editor demo back mesh: " + backMeshLoad.GetErrorMessage());
        }
        if (assetManager.ResolveStaticMesh(backMeshLoad.m_Handle) == nullptr)
        {
            const bool bBackMeshReleased = assetManager.Release(backMeshLoad.m_Handle);
            const bool bMeshReleased = assetManager.Release(meshLoad.m_Handle);
            (void)bBackMeshReleased;
            (void)bMeshReleased;
            return Ant::Status::Failure("Failed to load editor demo back mesh: wrong asset type");
        }

        const Ant::Asset::AssetLoadResult materialLoad = assetManager.Load(materialPath);
        if (!materialLoad.IsValid())
        {
            const bool bBackMeshReleased = assetManager.Release(backMeshLoad.m_Handle);
            const bool bMeshReleased = assetManager.Release(meshLoad.m_Handle);
            (void)bBackMeshReleased;
            (void)bMeshReleased;
            return Ant::Status::Failure(
                "Failed to load editor demo material: " + materialLoad.GetErrorMessage());
        }
        if (assetManager.ResolveMaterial(materialLoad.m_Handle) == nullptr)
        {
            const bool bMaterialReleased = assetManager.Release(materialLoad.m_Handle);
            const bool bBackMeshReleased = assetManager.Release(backMeshLoad.m_Handle);
            const bool bMeshReleased = assetManager.Release(meshLoad.m_Handle);
            (void)bMaterialReleased;
            (void)bBackMeshReleased;
            (void)bMeshReleased;
            return Ant::Status::Failure("Failed to load editor demo material: wrong asset type");
        }

        outAcquisitions.push_back(meshLoad.m_Handle);
        outAcquisitions.push_back(backMeshLoad.m_Handle);
        outAcquisitions.push_back(materialLoad.m_Handle);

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
            staticMesh.SetStaticMeshReference(
                assetManager.GetAssetReference(meshLoad.m_Handle));
            staticMesh.SetMaterialReference(
                assetManager.GetAssetReference(materialLoad.m_Handle));
            if (meshLoad.IsValid())
            {
                staticMesh.SetLoadedStaticMeshHandle(meshLoad.m_Handle);
            }
            if (materialLoad.IsValid())
            {
                staticMesh.SetLoadedMaterialHandle(materialLoad.m_Handle);
            }
            frontMeshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            backMeshActor->SetDebugLabel("Editor Back Triangle");
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMeshReference(
                assetManager.GetAssetReference(backMeshLoad.m_Handle));
            staticMesh.SetLoadedStaticMeshHandle(backMeshLoad.m_Handle);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f));
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }

        return Ant::Status::Success();
    }
}
