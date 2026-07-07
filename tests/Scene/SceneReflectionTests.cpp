#include "AssetReference.h"
#include "AssetReflection.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <string>

namespace
{
    Ant::Scene::Actor& RequireActor(Ant::Scene::World& world, Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }
}

TEST_CASE("Scene and Asset runtime types register reflected metadata", "[Scene][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Asset::RegisterAssetReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor");
    REQUIRE(actorType != nullptr);
    REQUIRE(actorType->FindProperty("DebugLabel") != nullptr);
    CHECK(actorType->FindProperty("DebugLabel")->HasFlag(Ant::Reflection::PropertyFlags::Editable));
    CHECK(actorType->FindProperty("DebugLabel")->HasFlag(Ant::Reflection::PropertyFlags::Serializable));

    const Ant::Reflection::TypeInfo* meshComponentType = registry.FindType("StaticMeshComponent");
    REQUIRE(meshComponentType != nullptr);
    CHECK(meshComponentType->FindPropertyRecursive(registry, "RelativeTransform") != nullptr);
    CHECK(meshComponentType->FindPropertyRecursive(registry, "StaticMesh") != nullptr);
    CHECK(meshComponentType->FindPropertyRecursive(registry, "Material") != nullptr);
    CHECK(meshComponentType->FindPropertyRecursive(registry, "MaterialBaseColor") != nullptr);

    const Ant::Reflection::TypeInfo* materialType = registry.FindType("MaterialAsset");
    REQUIRE(materialType != nullptr);
    CHECK(materialType->FindProperty("BaseColor") != nullptr);
}

TEST_CASE("Scene component factories create registered component types by reflected name", "[Scene][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    std::unique_ptr<Ant::Scene::ActorComponent> camera =
        Ant::Scene::CreateComponentByTypeName(registry, "CameraComponent");
    REQUIRE(camera != nullptr);
    CHECK(dynamic_cast<Ant::Scene::CameraComponent*>(camera.get()) != nullptr);

    std::unique_ptr<Ant::Scene::ActorComponent> mesh =
        Ant::Scene::CreateComponentByTypeName(registry, "StaticMeshComponent");
    REQUIRE(mesh != nullptr);
    CHECK(dynamic_cast<Ant::Scene::StaticMeshComponent*>(mesh.get()) != nullptr);

    CHECK(Ant::Scene::CreateComponentByTypeName(registry, "DoesNotExist") == nullptr);
}

TEST_CASE("Reflected scene property setters preserve existing revision behavior", "[Scene][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("MeshActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::StaticMeshComponent& mesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&mesh);

    const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor");
    REQUIRE(actorType != nullptr);
    const Ant::Reflection::PropertyInfo* labelProperty = actorType->FindProperty("DebugLabel");
    REQUIRE(labelProperty != nullptr);
    REQUIRE(labelProperty->SetValue(&actor, Ant::Reflection::PropertyValue::FromString("Edited Mesh")).m_bSuccess);
    CHECK(actor.GetDebugLabel() == "Edited Mesh");

    const Ant::Reflection::TypeInfo* meshType = registry.FindType("StaticMeshComponent");
    REQUIRE(meshType != nullptr);
    const Ant::Reflection::PropertyInfo* baseColorProperty =
        meshType->FindPropertyRecursive(registry, "MaterialBaseColor");
    REQUIRE(baseColorProperty != nullptr);
    const std::uint64_t materialRevisionBefore = mesh.GetMaterialRevision();
    REQUIRE(baseColorProperty->SetValue(
        &mesh,
        Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 1.0f))).m_bSuccess);
    CHECK(mesh.GetMaterialBaseColor().B() == Catch::Approx(0.3f));
    CHECK(mesh.GetMaterialRevision() == materialRevisionBefore + 1);

    const Ant::Reflection::PropertyInfo* meshReferenceProperty =
        meshType->FindPropertyRecursive(registry, "StaticMesh");
    REQUIRE(meshReferenceProperty != nullptr);
    const std::uint64_t meshRevisionBefore = mesh.GetStaticMeshRevision();
    REQUIRE(meshReferenceProperty->SetValue(
        &mesh,
        Ant::Reflection::PropertyValue::FromAssetReference("asset://Meshes/Triangle.antmesh")).m_bSuccess);
    CHECK(mesh.GetStaticMeshReference().GetPath() == "asset://Meshes/Triangle.antmesh");
    CHECK(mesh.GetStaticMeshRevision() == meshRevisionBefore + 1);
}

TEST_CASE("Reflected scene functions mutate through normal setters", "[Scene][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Scene::StaticMeshComponent mesh;
    const Ant::Reflection::TypeInfo* meshType = registry.FindType("StaticMeshComponent");
    REQUIRE(meshType != nullptr);
    const Ant::Reflection::FunctionInfo* setBaseColor =
        meshType->FindFunctionRecursive(registry, "SetMaterialBaseColor");
    REQUIRE(setBaseColor != nullptr);

    const std::uint64_t revisionBefore = mesh.GetMaterialRevision();
    Ant::Reflection::FunctionCallResult result = setBaseColor->Invoke(
        &mesh,
        { Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.8f, 0.4f, 0.2f, 1.0f)) });
    REQUIRE(result.m_bSuccess);
    CHECK(mesh.GetMaterialRevision() == revisionBefore + 1);
    CHECK(mesh.GetMaterialBaseColor().R() == Catch::Approx(0.8f));
}
