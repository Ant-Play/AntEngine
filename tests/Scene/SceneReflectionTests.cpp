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
#include <typeindex>
#include <utility>

namespace
{
    Ant::Scene::Actor& RequireActor(Ant::Scene::World& world, Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }

    class RegisteredTestComponent final : public Ant::Scene::ActorComponent
    {
    };

    class ConflictingTestComponent final : public Ant::Scene::ActorComponent
    {
    };

    class FailedCatalogComponent final : public Ant::Scene::ActorComponent
    {
    };

    class CanonicalCatalogComponent final : public Ant::Scene::ActorComponent
    {
    };

    struct AlternateCatalogIdentity
    {
    };

    class ExpectedFactoryComponent final : public Ant::Scene::ActorComponent
    {
    };

    class WrongFactoryComponent final : public Ant::Scene::ActorComponent
    {
    };

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeRegisteredTestComponent()
    {
        return Ant::MakeUnique<RegisteredTestComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeConflictingTestComponent()
    {
        return Ant::MakeUnique<ConflictingTestComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeFailedCatalogComponent()
    {
        return Ant::MakeUnique<FailedCatalogComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeCanonicalCatalogComponent()
    {
        return Ant::MakeUnique<CanonicalCatalogComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeWrongFactoryComponent()
    {
        return Ant::MakeUnique<WrongFactoryComponent>();
    }

    template <typename TComponent>
    Ant::Reflection::TypeInfo MakeTestComponentType(
        Ant::Reflection::TypeId id,
        std::string name)
    {
        Ant::Reflection::TypeInfo type(
            id,
            std::move(name),
            "Test",
            sizeof(TComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        type.SetConstructible(true);
        return type;
    }
}

TEST_CASE(
    "Scene component catalog rejects reuse with a different canonical TypeId",
    "[Scene][Reflection][FinalAudit]")
{
    Ant::Reflection::TypeRegistry canonicalRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(canonicalRegistry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        canonicalRegistry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeTestComponentType<CanonicalCatalogComponent>(
                Ant::Reflection::TypeId::For<CanonicalCatalogComponent>(),
                "FinalAuditCanonicalCatalogComponent"),
            .m_RuntimeType = std::type_index(typeid(CanonicalCatalogComponent)),
            .m_Factory = &MakeCanonicalCatalogComponent,
        }).m_bSuccess);

    Ant::Reflection::TypeRegistry mismatchedRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(mismatchedRegistry).m_bSuccess);
    const Ant::Reflection::RegistrationResult mismatch =
        Ant::Scene::RegisterSceneComponentReflection(
            mismatchedRegistry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = MakeTestComponentType<CanonicalCatalogComponent>(
                    Ant::Reflection::TypeId::For<AlternateCatalogIdentity>(),
                    "FinalAuditCanonicalCatalogComponent"),
                .m_RuntimeType = std::type_index(typeid(CanonicalCatalogComponent)),
                .m_Factory = &MakeCanonicalCatalogComponent,
            });

    CHECK_FALSE(mismatch.m_bSuccess);
    CHECK(mismatch.m_Message.find("TypeId") != std::string::npos);
    CHECK(mismatchedRegistry.FindType("FinalAuditCanonicalCatalogComponent") == nullptr);

    Ant::UniquePtr<Ant::Scene::ActorComponent> canonical =
        Ant::Scene::CreateComponentByTypeName(
            canonicalRegistry,
            "FinalAuditCanonicalCatalogComponent");
    REQUIRE(dynamic_cast<CanonicalCatalogComponent*>(canonical.get()) != nullptr);

    Ant::Reflection::TypeRegistry forgedRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(forgedRegistry).m_bSuccess);
    REQUIRE(forgedRegistry.RegisterType(
        MakeTestComponentType<CanonicalCatalogComponent>(
            Ant::Reflection::TypeId::For<AlternateCatalogIdentity>(),
            "FinalAuditCanonicalCatalogComponent")).m_bSuccess);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        forgedRegistry,
        "FinalAuditCanonicalCatalogComponent") == nullptr);
}

TEST_CASE(
    "Scene component factory rejects a result with the wrong dynamic type",
    "[Scene][Reflection][FinalAudit]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeTestComponentType<ExpectedFactoryComponent>(
                Ant::Reflection::TypeId::For<ExpectedFactoryComponent>(),
                "FinalAuditExpectedFactoryComponent"),
            .m_RuntimeType = std::type_index(typeid(ExpectedFactoryComponent)),
            .m_Factory = &MakeWrongFactoryComponent,
        }).m_bSuccess);

    CHECK(Ant::Scene::CreateComponentByTypeName(
        registry,
        "FinalAuditExpectedFactoryComponent") == nullptr);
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

    Ant::UniquePtr<Ant::Scene::ActorComponent> camera =
        Ant::Scene::CreateComponentByTypeName(registry, "CameraComponent");
    REQUIRE(camera != nullptr);
    CHECK(dynamic_cast<Ant::Scene::CameraComponent*>(camera.get()) != nullptr);

    Ant::UniquePtr<Ant::Scene::ActorComponent> mesh =
        Ant::Scene::CreateComponentByTypeName(registry, "StaticMeshComponent");
    REQUIRE(mesh != nullptr);
    CHECK(dynamic_cast<Ant::Scene::StaticMeshComponent*>(mesh.get()) != nullptr);

    CHECK(Ant::Scene::CreateComponentByTypeName(registry, "DoesNotExist") == nullptr);
}

TEST_CASE(
    "Scene component reflection registration is atomic and reversible by runtime type",
    "[Scene][Reflection][Registration]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeTestComponentType<RegisteredTestComponent>(
                Ant::Reflection::TypeId::For<RegisteredTestComponent>(),
                "RegisteredTestComponent"),
            .m_RuntimeType = std::type_index(typeid(RegisteredTestComponent)),
            .m_Factory = &MakeRegisteredTestComponent,
        }).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::ActorComponent> created =
        Ant::Scene::CreateComponentByTypeName(registry, "RegisteredTestComponent");
    REQUIRE(dynamic_cast<RegisteredTestComponent*>(created.get()) != nullptr);
    CHECK(Ant::Scene::GetComponentReflectionTypeName(*created) ==
        "RegisteredTestComponent");

    Ant::Reflection::TypeRegistry freshRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(freshRegistry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        freshRegistry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeTestComponentType<RegisteredTestComponent>(
                Ant::Reflection::TypeId::For<RegisteredTestComponent>(),
                "RegisteredTestComponent"),
            .m_RuntimeType = std::type_index(typeid(RegisteredTestComponent)),
            .m_Factory = &MakeRegisteredTestComponent,
        }).m_bSuccess);

    const Ant::Reflection::RegistrationResult conflict =
        Ant::Scene::RegisterSceneComponentReflection(
            freshRegistry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = MakeTestComponentType<ConflictingTestComponent>(
                    Ant::Reflection::TypeId::For<ConflictingTestComponent>(),
                    "RegisteredTestComponent"),
                .m_RuntimeType = std::type_index(typeid(ConflictingTestComponent)),
                .m_Factory = &MakeConflictingTestComponent,
            });
    CHECK_FALSE(conflict.m_bSuccess);

    Ant::Reflection::TypeInfo invalidType =
        MakeTestComponentType<FailedCatalogComponent>(
            Ant::Reflection::TypeId{},
            "FailedCatalogComponent");
    const Ant::Reflection::RegistrationResult failedRegistration =
        Ant::Scene::RegisterSceneComponentReflection(
            freshRegistry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(invalidType),
                .m_RuntimeType = std::type_index(typeid(FailedCatalogComponent)),
                .m_Factory = &MakeFailedCatalogComponent,
            });
    CHECK_FALSE(failedRegistration.m_bSuccess);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        freshRegistry,
        "FailedCatalogComponent") == nullptr);

    ConflictingTestComponent unregisteredConflict;
    FailedCatalogComponent unregisteredFailure;
    CHECK(Ant::Scene::GetComponentReflectionTypeName(unregisteredConflict).empty());
    CHECK(Ant::Scene::GetComponentReflectionTypeName(unregisteredFailure).empty());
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
