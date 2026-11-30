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

#include <array>
#include <limits>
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

    const Ant::Reflection::PropertyInfo& RequireProperty(
        const Ant::Reflection::TypeRegistry& registry,
        const char* typeName,
        const char* propertyName)
    {
        const Ant::Reflection::TypeInfo* type = registry.FindType(typeName);
        REQUIRE(type != nullptr);
        const Ant::Reflection::PropertyInfo* property =
            type->FindPropertyRecursive(registry, propertyName);
        REQUIRE(property != nullptr);
        return *property;
    }

    void CheckCameraTuple(
        const Ant::Scene::CameraComponent& camera,
        double fieldOfViewYDegrees,
        double aspectRatio,
        double nearClipPlane,
        double farClipPlane)
    {
        CHECK(camera.GetFieldOfViewYDegrees() == Catch::Approx(fieldOfViewYDegrees));
        CHECK(camera.GetAspectRatio() == Catch::Approx(aspectRatio));
        CHECK(camera.GetNearClipPlane() == Catch::Approx(nearClipPlane));
        CHECK(camera.GetFarClipPlane() == Catch::Approx(farClipPlane));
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
    REQUIRE(canonicalRegistry.Freeze().m_bSuccess);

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
    REQUIRE(forgedRegistry.Freeze().m_bSuccess);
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
    REQUIRE(registry.Freeze().m_bSuccess);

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
    REQUIRE(registry.Freeze().m_bSuccess);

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
    REQUIRE(registry.Freeze().m_bSuccess);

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

TEST_CASE(
    "Published serialized authored scene setters advance revision exactly once",
    "[Scene][Reflection][Task4][AuthoredRevision]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Authored revision");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::SceneComponent& root =
        actor.AddComponent<Ant::Scene::SceneComponent>();
    actor.SetRootComponent(&root);
    Ant::Scene::StaticMeshComponent& mesh =
        actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::CameraComponent& camera =
        actor.AddComponent<Ant::Scene::CameraComponent>();
    Ant::Scene::DirectionalLightComponent& light =
        actor.AddComponent<Ant::Scene::DirectionalLightComponent>();

    const auto checkExactlyOne = [&](auto&& mutation)
    {
        const std::uint64_t before = world.GetMutationRevision();
        mutation();
        CHECK(world.GetMutationRevision() == before + 1);
    };
    const auto checkNoAdvance = [&](auto&& mutation)
    {
        const std::uint64_t before = world.GetMutationRevision();
        mutation();
        CHECK(world.GetMutationRevision() == before);
    };

    checkExactlyOne([&] { actor.SetDebugLabel("Authored label"); });
    checkNoAdvance([&] { actor.SetDebugLabel("Authored label"); });

    checkExactlyOne([&] { root.SetActive(false); });
    checkNoAdvance([&] { root.SetActive(false); });

    const Ant::Math::Transform firstTransform(
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 1.0, 1.0));
    checkExactlyOne([&] { root.SetRelativeTransform(firstTransform); });
    checkNoAdvance([&] { root.SetRelativeTransform(firstTransform); });
    checkExactlyOne([&] { root.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0)); });
    checkNoAdvance([&] { root.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0)); });

    const Ant::Math::Transform actorTransform(
        Ant::Math::Vector3(7.0, 8.0, 9.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0, 2.0, 2.0));
    checkExactlyOne([&] { actor.SetActorTransform(actorTransform); });
    checkNoAdvance([&] { actor.SetActorTransform(actorTransform); });
    checkExactlyOne([&] { actor.SetActorLocation(Ant::Math::Vector3(10.0, 11.0, 12.0)); });
    checkNoAdvance([&] { actor.SetActorLocation(Ant::Math::Vector3(10.0, 11.0, 12.0)); });

    checkExactlyOne([&]
    {
        mesh.SetStaticMeshReference(
            Ant::Asset::AssetReference("asset://Meshes/Authored.antmesh"));
    });
    checkNoAdvance([&]
    {
        mesh.SetStaticMeshReference(
            Ant::Asset::AssetReference("asset://Meshes/Authored.antmesh"));
    });
    checkExactlyOne([&]
    {
        mesh.SetMaterialReference(
            Ant::Asset::AssetReference("asset://Materials/Authored.antmat"));
    });
    checkNoAdvance([&]
    {
        mesh.SetMaterialReference(
            Ant::Asset::AssetReference("asset://Materials/Authored.antmat"));
    });
    const Ant::Math::LinearColor baseColor(0.2f, 0.3f, 0.4f, 1.0f);
    checkExactlyOne([&] { mesh.SetMaterialBaseColor(baseColor); });
    checkNoAdvance([&] { mesh.SetMaterialBaseColor(baseColor); });

    const std::uint64_t meshLocalRevision = mesh.GetStaticMeshRevision();
    checkNoAdvance([&]
    {
        mesh.SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle(1, 1));
    });
    CHECK(mesh.GetStaticMeshRevision() == meshLocalRevision + 1);

    const std::uint64_t materialLocalRevision = mesh.GetMaterialRevision();
    checkNoAdvance([&]
    {
        mesh.SetLoadedMaterialHandle(Ant::Asset::AssetHandle(2, 1));
    });
    CHECK(mesh.GetMaterialRevision() == materialLocalRevision + 1);

    const Ant::Reflection::PropertyInfo& fieldOfView =
        RequireProperty(
            registry,
            "CameraComponent",
            "FieldOfViewYDegrees");
    const Ant::Reflection::PropertyInfo& aspectRatio =
        RequireProperty(registry, "CameraComponent", "AspectRatio");
    const Ant::Reflection::PropertyInfo& nearClipPlane =
        RequireProperty(registry, "CameraComponent", "NearClipPlane");
    const Ant::Reflection::PropertyInfo& farClipPlane =
        RequireProperty(registry, "CameraComponent", "FarClipPlane");
    const auto setCameraLeaf = [&] (
        const Ant::Reflection::PropertyInfo& property,
        double value)
    {
        REQUIRE(property.SetValue(
            &camera,
            Ant::Reflection::PropertyValue::FromDouble(value)).m_bSuccess);
    };
    checkExactlyOne([&] { setCameraLeaf(fieldOfView, 75.0); });
    checkNoAdvance([&] { setCameraLeaf(fieldOfView, 75.0); });
    checkExactlyOne([&] { setCameraLeaf(aspectRatio, 2.0); });
    checkNoAdvance([&] { setCameraLeaf(aspectRatio, 2.0); });
    checkExactlyOne([&] { setCameraLeaf(nearClipPlane, 0.5); });
    checkNoAdvance([&] { setCameraLeaf(nearClipPlane, 0.5); });
    checkExactlyOne([&] { setCameraLeaf(farClipPlane, 2000.0); });
    checkNoAdvance([&] { setCameraLeaf(farClipPlane, 2000.0); });
    CheckCameraTuple(camera, 75.0, 2.0, 0.5, 2000.0);

    checkExactlyOne([&] { light.SetLightEnabled(false); });
    checkNoAdvance([&] { light.SetLightEnabled(false); });
    const Ant::Math::LinearColor lightColor(2.0f, 1.0f, 0.5f, 1.0f);
    checkExactlyOne([&] { light.SetLightColor(lightColor); });
    checkNoAdvance([&] { light.SetLightColor(lightColor); });
    checkExactlyOne([&] { light.SetIntensity(3.0f); });
    checkNoAdvance([&] { light.SetIntensity(3.0f); });
    checkNoAdvance([&] { (void)light.GetDirection(); });

    Ant::Scene::Actor detachedActor("Detached");
    const std::uint64_t publishedBeforeDetached = world.GetMutationRevision();
    detachedActor.SetDebugLabel("Detached label");
    Ant::Scene::SceneComponent detachedComponent;
    const Ant::Reflection::PropertyInfo& activeProperty =
        RequireProperty(registry, "ActorComponent", "Active");
    const Ant::Reflection::PropertyInfo& relativeTransformProperty =
        RequireProperty(
            registry,
            "SceneComponent",
            "RelativeTransform");
    REQUIRE(activeProperty.SetValue(
        &detachedComponent,
        Ant::Reflection::PropertyValue::FromBool(false)).m_bSuccess);
    const Ant::Math::Transform detachedTransform(
        Ant::Math::Vector3(1.0, 0.0, 0.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 1.0, 1.0));
    REQUIRE(relativeTransformProperty.SetValue(
        &detachedComponent,
        Ant::Reflection::PropertyValue::FromTransform(
            detachedTransform)).m_bSuccess);
    CHECK(world.GetMutationRevision() == publishedBeforeDetached);
    CHECK(detachedActor.GetDebugLabel() == "Detached label");
    CHECK_FALSE(detachedComponent.IsActive());
    CHECK(detachedComponent.GetRelativeTransform().IsNearlyEqual(
        detachedTransform));

    Ant::Scene::World deferred(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle deferredHandle = deferred.SpawnActor("Deferred");
    Ant::Scene::Actor& deferredActor = RequireActor(deferred, deferredHandle);
    Ant::Scene::SceneComponent& deferredRoot =
        deferredActor.AddComponent<Ant::Scene::SceneComponent>();
    deferredActor.SetRootComponent(&deferredRoot);
    const std::uint64_t deferredBefore = deferred.GetMutationRevision();
    deferredActor.SetDebugLabel("Deferred authored label");
    REQUIRE(activeProperty.SetValue(
        &deferredRoot,
        Ant::Reflection::PropertyValue::FromBool(false)).m_bSuccess);
    const Ant::Math::Transform deferredTransform(
        Ant::Math::Vector3(2.0, 0.0, 0.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 1.0, 1.0));
    REQUIRE(relativeTransformProperty.SetValue(
        &deferredRoot,
        Ant::Reflection::PropertyValue::FromTransform(
            deferredTransform)).m_bSuccess);
    CHECK(deferred.GetMutationRevision() == deferredBefore);
    CHECK_FALSE(deferredRoot.IsActive());
    CHECK(deferredRoot.GetRelativeTransform().IsNearlyEqual(
        deferredTransform));
}

TEST_CASE(
    "RelativeTransform reflection rejects invalid transforms before mutation",
    "[Scene][Reflection][DescriptorDomain]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    const Ant::Reflection::PropertyInfo& property =
        RequireProperty(registry, "SceneComponent", "RelativeTransform");
    CHECK(property.GetTransactionPolicy()
        == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue);
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::Editable));
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::Serializable));
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::ScriptVisible));
    CHECK(property.GetMetadata().m_DisplayName == "Relative Transform");
    CHECK(property.GetMetadata().m_Category == "Transform");

    Ant::Scene::SceneComponent component;
    const Ant::Math::Transform original = component.GetRelativeTransform();
    const std::uint64_t originalRevision = component.GetTransformRevision();

    const std::array invalidTransforms = {
        Ant::Math::Transform(
            Ant::Math::Vector3::Zero(),
            Ant::Math::Quaternion(0.0, 0.0, 0.0, 2.0),
            Ant::Math::Vector3(1.0, 1.0, 1.0)),
        Ant::Math::Transform(
            Ant::Math::Vector3(
                std::numeric_limits<double>::infinity(),
                0.0,
                0.0),
            Ant::Math::Quaternion::Identity(),
            Ant::Math::Vector3(1.0, 1.0, 1.0)),
    };

    for (const Ant::Math::Transform& invalidTransform : invalidTransforms)
    {
        const Ant::Reflection::PropertyValue value =
            Ant::Reflection::PropertyValue::FromTransform(invalidTransform);
        REQUIRE_FALSE(property.ValidateValueDomain(value).m_bSuccess);
        CHECK_FALSE(property.SetValue(&component, value).m_bSuccess);
        CHECK(component.GetRelativeTransform().IsNearlyEqual(original));
        CHECK(component.GetTransformRevision() == originalRevision);
    }

    const Ant::Math::Transform validTransform(
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0, 3.0, 4.0));
    REQUIRE(property.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromTransform(validTransform)).m_bSuccess);
    REQUIRE(property.SetValue(
        &component,
        Ant::Reflection::PropertyValue::FromTransform(validTransform)).m_bSuccess);
    CHECK(component.GetRelativeTransform().IsNearlyEqual(validTransform));
}

TEST_CASE(
    "MaterialBaseColor reflection accepts finite HDR colors without clamping",
    "[Scene][Reflection][DescriptorDomain]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    const Ant::Reflection::PropertyInfo& property =
        RequireProperty(registry, "StaticMeshComponent", "MaterialBaseColor");
    CHECK(property.GetTransactionPolicy()
        == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue);
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::Editable));
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::Serializable));
    CHECK(property.HasFlag(Ant::Reflection::PropertyFlags::ScriptVisible));
    CHECK(property.GetMetadata().m_DisplayName == "Material Base Color");
    CHECK(property.GetMetadata().m_Category == "Material");

    Ant::Scene::StaticMeshComponent component;
    const Ant::Math::LinearColor original = component.GetMaterialBaseColor();
    const std::uint64_t originalRevision = component.GetMaterialRevision();
    const std::array invalidColors = {
        Ant::Math::LinearColor(
            std::numeric_limits<float>::infinity(),
            0.0f,
            0.0f,
            1.0f),
        Ant::Math::LinearColor(
            0.0f,
            0.0f,
            0.0f,
            std::numeric_limits<float>::quiet_NaN()),
    };

    for (const Ant::Math::LinearColor& invalidColor : invalidColors)
    {
        const Ant::Reflection::PropertyValue value =
            Ant::Reflection::PropertyValue::FromLinearColor(invalidColor);
        REQUIRE_FALSE(property.ValidateValueDomain(value).m_bSuccess);
        CHECK_FALSE(property.SetValue(&component, value).m_bSuccess);
        CHECK(component.GetMaterialBaseColor().IsNearlyEqual(original));
        CHECK(component.GetMaterialRevision() == originalRevision);
    }

    const Ant::Math::LinearColor hdrColor(4.0f, -0.5f, 2.0f, -2.0f);
    REQUIRE(property.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromLinearColor(hdrColor)).m_bSuccess);
    REQUIRE(property.SetValue(
        &component,
        Ant::Reflection::PropertyValue::FromLinearColor(hdrColor)).m_bSuccess);
    CHECK(component.GetMaterialBaseColor().R() == Catch::Approx(4.0f));
    CHECK(component.GetMaterialBaseColor().G() == Catch::Approx(-0.5f));
    CHECK(component.GetMaterialBaseColor().B() == Catch::Approx(2.0f));
    CHECK(component.GetMaterialBaseColor().A() == Catch::Approx(-2.0f));
}

TEST_CASE(
    "Camera reflection validates each field and the complete perspective tuple",
    "[Scene][Reflection][DescriptorDomain]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    const Ant::Reflection::PropertyInfo& fieldOfView =
        RequireProperty(registry, "CameraComponent", "FieldOfViewYDegrees");
    const Ant::Reflection::PropertyInfo& aspectRatio =
        RequireProperty(registry, "CameraComponent", "AspectRatio");
    const Ant::Reflection::PropertyInfo& nearClipPlane =
        RequireProperty(registry, "CameraComponent", "NearClipPlane");
    const Ant::Reflection::PropertyInfo& farClipPlane =
        RequireProperty(registry, "CameraComponent", "FarClipPlane");

    const std::array properties = {
        &fieldOfView,
        &aspectRatio,
        &nearClipPlane,
        &farClipPlane,
    };
    for (const Ant::Reflection::PropertyInfo* property : properties)
    {
        CHECK(property->GetTransactionPolicy()
            == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue);
        CHECK(property->HasFlag(Ant::Reflection::PropertyFlags::Editable));
        CHECK(property->HasFlag(Ant::Reflection::PropertyFlags::Serializable));
        CHECK(property->GetMetadata().m_Category == "Camera");
    }
    CHECK(fieldOfView.GetMetadata().m_DisplayName == "Field Of View");
    CHECK(aspectRatio.GetMetadata().m_DisplayName == "Aspect Ratio");
    CHECK(nearClipPlane.GetMetadata().m_DisplayName == "Near Clip Plane");
    CHECK(farClipPlane.GetMetadata().m_DisplayName == "Far Clip Plane");

    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(fieldOfView.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(0.0)).m_bSuccess);
    CHECK_FALSE(fieldOfView.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(180.0)).m_bSuccess);
    CHECK_FALSE(fieldOfView.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(infinity)).m_bSuccess);
    CHECK_FALSE(aspectRatio.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(0.0)).m_bSuccess);
    CHECK_FALSE(aspectRatio.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(nan)).m_bSuccess);
    CHECK_FALSE(nearClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(-1.0)).m_bSuccess);
    CHECK_FALSE(nearClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(infinity)).m_bSuccess);
    CHECK_FALSE(farClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(0.0)).m_bSuccess);
    CHECK_FALSE(farClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(nan)).m_bSuccess);

    CHECK(fieldOfView.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(90.0)).m_bSuccess);
    CHECK(aspectRatio.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(2.0)).m_bSuccess);
    CHECK(nearClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(1.0)).m_bSuccess);
    CHECK(farClipPlane.ValidateValueDomain(
        Ant::Reflection::PropertyValue::FromDouble(2.0)).m_bSuccess);

    Ant::Scene::CameraComponent camera;
    const double originalFieldOfView = camera.GetFieldOfViewYDegrees();
    const double originalAspectRatio = camera.GetAspectRatio();
    const double originalNearClipPlane = camera.GetNearClipPlane();
    const double originalFarClipPlane = camera.GetFarClipPlane();

    const Ant::Reflection::PropertyValue invalidNear =
        Ant::Reflection::PropertyValue::FromDouble(originalFarClipPlane);
    REQUIRE_FALSE(nearClipPlane.ValidateValue(&camera, invalidNear).m_bSuccess);
    CHECK_FALSE(nearClipPlane.SetValue(&camera, invalidNear).m_bSuccess);
    CheckCameraTuple(
        camera,
        originalFieldOfView,
        originalAspectRatio,
        originalNearClipPlane,
        originalFarClipPlane);

    const Ant::Reflection::PropertyValue invalidFar =
        Ant::Reflection::PropertyValue::FromDouble(originalNearClipPlane);
    REQUIRE_FALSE(farClipPlane.ValidateValue(&camera, invalidFar).m_bSuccess);
    CHECK_FALSE(farClipPlane.SetValue(&camera, invalidFar).m_bSuccess);
    CheckCameraTuple(
        camera,
        originalFieldOfView,
        originalAspectRatio,
        originalNearClipPlane,
        originalFarClipPlane);

    REQUIRE(farClipPlane.SetValue(
        &camera,
        Ant::Reflection::PropertyValue::FromDouble(2000.0)).m_bSuccess);
    REQUIRE(nearClipPlane.SetValue(
        &camera,
        Ant::Reflection::PropertyValue::FromDouble(2.0)).m_bSuccess);
    REQUIRE(aspectRatio.SetValue(
        &camera,
        Ant::Reflection::PropertyValue::FromDouble(2.0)).m_bSuccess);
    REQUIRE(fieldOfView.SetValue(
        &camera,
        Ant::Reflection::PropertyValue::FromDouble(90.0)).m_bSuccess);
    CheckCameraTuple(camera, 90.0, 2.0, 2.0, 2000.0);
}

TEST_CASE(
    "Directional light reflection validates writable values and keeps Direction derived",
    "[Scene][Reflection][DescriptorDomain]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    const Ant::Reflection::PropertyInfo& enabled =
        RequireProperty(registry, "DirectionalLightComponent", "Enabled");
    const Ant::Reflection::PropertyInfo& color =
        RequireProperty(registry, "DirectionalLightComponent", "Color");
    const Ant::Reflection::PropertyInfo& intensity =
        RequireProperty(registry, "DirectionalLightComponent", "Intensity");
    const Ant::Reflection::PropertyInfo& direction =
        RequireProperty(registry, "DirectionalLightComponent", "Direction");

    for (const Ant::Reflection::PropertyInfo* property : { &enabled, &color, &intensity })
    {
        CHECK(property->GetTransactionPolicy()
            == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue);
        CHECK(property->HasFlag(Ant::Reflection::PropertyFlags::Editable));
        CHECK(property->HasFlag(Ant::Reflection::PropertyFlags::Serializable));
        CHECK(property->GetMetadata().m_Category == "Light");
    }
    CHECK(direction.GetFlags()
        == (Ant::Reflection::PropertyFlags::ReadOnly
            | Ant::Reflection::PropertyFlags::Advanced));
    CHECK(direction.GetTransactionPolicy()
        == Ant::Reflection::PropertyTransactionPolicy::NotTransactional);
    CHECK_FALSE(direction.HasFlag(Ant::Reflection::PropertyFlags::Serializable));
    CHECK_FALSE(direction.HasSetter());
    CHECK(direction.GetMetadata().m_DisplayName == "Direction");
    CHECK(direction.GetMetadata().m_Category == "Light");

    Ant::Scene::DirectionalLightComponent light;
    const Ant::Math::LinearColor originalColor = light.GetLightColor();
    const float originalIntensity = light.GetIntensity();
    const std::uint64_t originalRevision = light.GetLightRevision();

    const Ant::Reflection::PropertyValue invalidColor =
        Ant::Reflection::PropertyValue::FromLinearColor(
            Ant::Math::LinearColor(
                1.0f,
                std::numeric_limits<float>::quiet_NaN(),
                1.0f,
                1.0f));
    REQUIRE_FALSE(color.ValidateValueDomain(invalidColor).m_bSuccess);
    CHECK_FALSE(color.SetValue(&light, invalidColor).m_bSuccess);
    CHECK(light.GetLightColor().IsNearlyEqual(originalColor));
    CHECK(light.GetLightRevision() == originalRevision);

    const Ant::Reflection::PropertyValue invalidIntensity =
        Ant::Reflection::PropertyValue::FromFloat(-1.0f);
    REQUIRE_FALSE(intensity.ValidateValueDomain(invalidIntensity).m_bSuccess);
    CHECK_FALSE(intensity.SetValue(&light, invalidIntensity).m_bSuccess);
    CHECK(light.GetIntensity() == Catch::Approx(originalIntensity));
    CHECK(light.GetLightRevision() == originalRevision);

    const Ant::Reflection::PropertyValue infiniteIntensity =
        Ant::Reflection::PropertyValue::FromFloat(
            std::numeric_limits<float>::infinity());
    CHECK_FALSE(intensity.ValidateValueDomain(infiniteIntensity).m_bSuccess);

    const Ant::Math::LinearColor hdrColor(8.0f, -1.0f, 2.0f, -3.0f);
    REQUIRE(color.SetValue(
        &light,
        Ant::Reflection::PropertyValue::FromLinearColor(hdrColor)).m_bSuccess);
    CHECK(light.GetLightColor().R() == Catch::Approx(8.0f));
    CHECK(light.GetLightColor().G() == Catch::Approx(-1.0f));
    CHECK(light.GetLightColor().B() == Catch::Approx(2.0f));
    CHECK(light.GetLightColor().A() == Catch::Approx(-3.0f));

    REQUIRE(intensity.SetValue(
        &light,
        Ant::Reflection::PropertyValue::FromFloat(0.0f)).m_bSuccess);
    CHECK(light.GetIntensity() == Catch::Approx(0.0f));
}
