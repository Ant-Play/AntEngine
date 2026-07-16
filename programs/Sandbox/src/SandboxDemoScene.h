#pragma once

#include "SandboxDynamicScene.h"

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
#include "Templates/SharedPtr.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Sandbox
{
    class ScopedSandboxAssetAcquisitions final
    {
    public:
        explicit ScopedSandboxAssetAcquisitions(Ant::Asset::AssetManager& assetManager) noexcept
            : m_AssetManager(assetManager)
        {
        }

        ScopedSandboxAssetAcquisitions(const ScopedSandboxAssetAcquisitions&) = delete;
        ScopedSandboxAssetAcquisitions& operator=(const ScopedSandboxAssetAcquisitions&) = delete;

        ~ScopedSandboxAssetAcquisitions()
        {
            while (m_Count > 0)
            {
                --m_Count;
                const bool bReleased = m_AssetManager.Release(m_Handles[m_Count]);
                (void)bReleased;
            }
        }

        [[nodiscard]] bool Track(Ant::Asset::AssetHandle handle) noexcept
        {
            if (m_Count >= m_Handles.size())
            {
                const bool bReleased = m_AssetManager.Release(handle);
                (void)bReleased;
                return false;
            }
            m_Handles[m_Count] = handle;
            ++m_Count;
            return true;
        }

        void Commit() noexcept
        {
            m_Count = 0;
        }

    private:
        Ant::Asset::AssetManager& m_AssetManager;
        std::array<Ant::Asset::AssetHandle, 3> m_Handles{};
        std::size_t m_Count = 0;
    };

    inline Ant::SharedPtr<Ant::Asset::TextureAsset> BuildSandboxCheckerTexture()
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
            "SandboxCheckerAlbedo");
    }

    inline Ant::SharedPtr<Ant::Asset::StaticMeshAsset> BuildSandboxDemoScene(
        Ant::Scene::World& world,
        SandboxDynamicSceneState& dynamicSceneState)
    {
        auto demoMeshAsset = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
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
        const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("SandboxCamera");
        const Ant::Scene::ActorHandle lightHandle = world.SpawnActor("SandboxKeyLight");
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

        if (Ant::Scene::Actor* lightActor = world.ResolveActor(lightHandle))
        {
            Ant::Scene::DirectionalLightComponent& light =
                lightActor->AddComponent<Ant::Scene::DirectionalLightComponent>();
            light.SetLightColor(Ant::Math::LinearColor(1.0f, 0.96f, 0.88f, 1.0f));
            light.SetIntensity(1.0f);
            lightActor->SetRootComponent(&light);
        }

        if (Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f));
            meshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f));
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }

        return demoMeshAsset;
    }

    inline Ant::SharedPtr<Ant::Asset::StaticMeshAsset> BuildSandboxDemoSceneFromProjectAssets(
        Ant::Scene::World& world,
        SandboxDynamicSceneState& dynamicSceneState,
        Ant::Asset::AssetManager& assetManager)
    {
        const Ant::Asset::AssetPath meshPath =
            Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();
        const Ant::Asset::AssetPath materialPath =
            Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue();
        const Ant::Asset::AssetPath texturePath =
            Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue();

        ScopedSandboxAssetAcquisitions acquisitions(assetManager);
        const Ant::Asset::AssetLoadResult meshLoad = assetManager.Load(meshPath);
        if (!meshLoad.IsValid())
        {
            return nullptr;
        }
        if (!acquisitions.Track(meshLoad.m_Handle))
        {
            return nullptr;
        }
        const Ant::Asset::AssetLoadResult materialLoad = assetManager.Load(materialPath);
        if (!materialLoad.IsValid())
        {
            return nullptr;
        }
        if (!acquisitions.Track(materialLoad.m_Handle))
        {
            return nullptr;
        }
        const Ant::Asset::AssetLoadResult textureLoad = assetManager.Load(texturePath);
        if (!textureLoad.IsValid())
        {
            return nullptr;
        }
        if (!acquisitions.Track(textureLoad.m_Handle))
        {
            return nullptr;
        }

        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
            assetManager.ResolveStaticMesh(meshLoad.m_Handle);
        Ant::SharedPtr<Ant::Asset::MaterialAsset> loadedMaterial =
            assetManager.ResolveMaterial(materialLoad.m_Handle);
        Ant::SharedPtr<Ant::Asset::TextureAsset> loadedTexture =
            assetManager.ResolveTexture(textureLoad.m_Handle);
        if (demoMeshAsset == nullptr || loadedMaterial == nullptr || loadedTexture == nullptr)
        {
            return nullptr;
        }

        const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("SandboxCamera");
        const Ant::Scene::ActorHandle lightHandle = world.SpawnActor("SandboxKeyLight");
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

        if (Ant::Scene::Actor* lightActor = world.ResolveActor(lightHandle))
        {
            Ant::Scene::DirectionalLightComponent& light =
                lightActor->AddComponent<Ant::Scene::DirectionalLightComponent>();
            light.SetLightColor(Ant::Math::LinearColor(1.0f, 0.96f, 0.88f, 1.0f));
            light.SetIntensity(1.0f);
            lightActor->SetRootComponent(&light);
        }

        if (Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMeshReference(
                assetManager.GetAssetReference(meshLoad.m_Handle));
            staticMesh.SetMaterialReference(
                assetManager.GetAssetReference(materialLoad.m_Handle));
            staticMesh.SetLoadedStaticMeshHandle(meshLoad.m_Handle);
            staticMesh.SetLoadedMaterialHandle(materialLoad.m_Handle);
            meshActor->SetRootComponent(&staticMesh);
        }

        if (Ant::Scene::Actor* backMeshActor = world.ResolveActor(backMeshHandle))
        {
            Ant::Scene::StaticMeshComponent& staticMesh =
                backMeshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
            staticMesh.SetStaticMeshReference(
                assetManager.GetAssetReference(meshLoad.m_Handle));
            staticMesh.SetLoadedStaticMeshHandle(meshLoad.m_Handle);
            staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.12f, 0.42f, 1.0f, 1.0f));
            backMeshActor->SetRootComponent(&staticMesh);
            backMeshActor->SetActorLocation(Ant::Math::Vector3(0.0, 0.0, 0.45));
        }

        acquisitions.Commit();
        return demoMeshAsset;
    }
}
