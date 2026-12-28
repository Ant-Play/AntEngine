#include "AssetReference.h"
#include "AssetReflection.h"
#include "AssetSerializer.h"
#include "LegacySceneDocument.h"
#include "LegacySceneObjectId.h"
#include "SceneReflection.h"
#include "SceneSerializer.h"
#include "ScriptBackend.h"
#include "ScriptComponent.h"
#include "ScriptContext.h"
#include "ScriptReflection.h"
#include "PropertyInfo.h"
#include "TypeId.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"

#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"
#include "TestSupport/WorldAuthoringSnapshotTestAccess.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <typeindex>

namespace
{
    Ant::Scene::Actor& RequireActor(Ant::Scene::World& world, Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }

    Ant::Reflection::TypeRegistry BuildM8Registry(bool bFreeze = true)
    {
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Asset::RegisterAssetReflection(registry).m_bSuccess);
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        if (bFreeze)
        {
            REQUIRE(registry.Freeze().m_bSuccess);
        }
        return registry;
    }

    Ant::Reflection::TypeRegistry BuildThrowingSetterRegistry()
    {
        Ant::Reflection::TypeRegistry factoryBootstrap = BuildM8Registry();
        (void)factoryBootstrap;

        Ant::Reflection::TypeRegistry registry;
        Ant::Reflection::TypeInfo sceneComponentType(
            Ant::Reflection::TypeId::For<Ant::Scene::SceneComponent>(),
            "SceneComponent",
            "Test",
            sizeof(Ant::Scene::SceneComponent));
        sceneComponentType.SetConstructible(true);
        sceneComponentType.AddProperty(
            Ant::Reflection::PropertyInfo::Create<Ant::Scene::SceneComponent, bool>(
                "FailOnSet",
                Ant::Reflection::PropertyValueType::Bool,
                Ant::Reflection::PropertyFlags::Editable
                    | Ant::Reflection::PropertyFlags::Serializable,
                Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
                [](const Ant::Scene::SceneComponent&) { return false; },
                [](Ant::Scene::SceneComponent&, bool)
                {
                    throw std::runtime_error("injected setter failure");
                },
                Ant::Reflection::PropertyEditorMetadata{
                    .m_DisplayName = "Fail On Set",
                    .m_Category = "Test",
                }));
        REQUIRE(registry.RegisterType(std::move(sceneComponentType)).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);
        return registry;
    }

    class ThrowingRegisterComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnRegister() override
        {
            throw std::runtime_error("injected register failure");
        }
    };

    class RegistryCapturingScriptBackend final : public Ant::Script::IScriptBackend
    {
    public:
        void OnCreate(Ant::Script::ScriptContext& context) override
        {
            ++m_CreateCount;
            m_Registry = &context.GetTypeRegistry();
        }

        void OnBeginPlay(Ant::Script::ScriptContext&) override {}
        void OnTick(Ant::Script::ScriptContext&, double) override {}
        void OnEndPlay(Ant::Script::ScriptContext&) override {}
        void OnDestroy(Ant::Script::ScriptContext&) override {}

        int m_CreateCount = 0;
        const Ant::Reflection::TypeRegistry* m_Registry = nullptr;
    };

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeThrowingRegisterComponent()
    {
        return Ant::MakeUnique<ThrowingRegisterComponent>();
    }

    Ant::Reflection::TypeRegistry BuildThrowingRegisterRegistry()
    {
        Ant::Reflection::TypeRegistry registry = BuildM8Registry(false);
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<ThrowingRegisterComponent>(),
            "ThrowingRegisterComponent",
            "Test",
            sizeof(ThrowingRegisterComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        type.SetConstructible(true);
        REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(type),
                .m_RuntimeType = std::type_index(typeid(ThrowingRegisterComponent)),
                .m_Factory = &MakeThrowingRegisterComponent,
            }).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);
        return registry;
    }

    class SnapshotPoisonedSerializationComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotPoisonedSerializationComponent()
    {
        auto component =
            Ant::MakeUnique<SnapshotPoisonedSerializationComponent>();
        Ant::Scene::WorldAuthoringSnapshotTestAccess::
            SetComponentRegistered(*component, true);
        return component;
    }

    Ant::Reflection::TypeRegistry BuildSnapshotPoisonedSerializationRegistry()
    {
        Ant::Reflection::TypeRegistry registry = BuildM8Registry(false);
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<
                SnapshotPoisonedSerializationComponent>(),
            "SnapshotPoisonedSerializationComponent",
            "Test",
            sizeof(SnapshotPoisonedSerializationComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::SceneComponent>(),
            "SceneComponent");
        type.SetConstructible(true);
        REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(type),
                .m_RuntimeType = std::type_index(
                    typeid(SnapshotPoisonedSerializationComponent)),
                .m_Factory =
                    &MakeSnapshotPoisonedSerializationComponent,
            }).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);
        return registry;
    }

    class ScopedWarningAddFailure final
    {
    public:
        ScopedWarningAddFailure()
        {
            Ant::Serialization::SerializationDiagnostics::
                InjectNextWarningAddFailureForTesting();
        }

        ~ScopedWarningAddFailure()
        {
            Ant::Serialization::SerializationDiagnostics::
                ClearWarningAddFailureForTesting();
        }
    };

    std::string ReadTextFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input);
        return std::string{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>() };
    }

    std::string NormalizeLineEndings(std::string text)
    {
        std::string normalized;
        normalized.reserve(text.size());
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            if (text[index] == '\r')
            {
                if (index + 1 < text.size() && text[index + 1] == '\n')
                {
                    continue;
                }
                normalized.push_back('\n');
                continue;
            }
            normalized.push_back(text[index]);
        }
        return normalized;
    }

    void CheckNoSavedRuntimeTokens(const std::string& text)
    {
        CHECK(text.find("ActorHandle") == std::string::npos);
        CHECK(text.find("ComponentHandle") == std::string::npos);
        CHECK(text.find("shared_ptr") == std::string::npos);
        CHECK(text.find("IRHI") == std::string::npos);
        CHECK(text.find("ImTextureID") == std::string::npos);
        CHECK(text.find("D3D12") == std::string::npos);
        CHECK(text.find("0x") == std::string::npos);
    }

    struct SeededWorldSnapshot
    {
        Ant::Scene::ActorHandle m_ActorHandle;
        Ant::Scene::ComponentHandle m_ComponentHandle;
        Ant::Scene::Actor* m_Actor = nullptr;
        Ant::Scene::StaticMeshComponent* m_Component = nullptr;
        std::string m_Label;
        Ant::Math::Transform m_Transform;
        Ant::Math::LinearColor m_BaseColor;
        std::string m_StaticMeshReference;
    };

    SeededWorldSnapshot SeedTransactionalDestination(Ant::Scene::World& world)
    {
        const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("OriginalActor");
        Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
        actor.SetDebugLabel("Original Label");
        Ant::Scene::StaticMeshComponent& mesh =
            actor.AddComponent<Ant::Scene::StaticMeshComponent>();
        const Ant::Math::Transform transform(
            Ant::Math::Vector3(3.0, 4.0, 5.0),
            Ant::Math::Quaternion::Identity(),
            Ant::Math::Vector3(2.0, 3.0, 4.0));
        const Ant::Math::LinearColor baseColor(0.2f, 0.4f, 0.6f, 1.0f);
        mesh.SetRelativeTransform(transform);
        mesh.SetMaterialBaseColor(baseColor);
        mesh.SetStaticMeshReference(
            Ant::Asset::AssetReference("asset://Game/Meshes/Original.antmesh"));
        actor.SetRootComponent(&mesh);

        return SeededWorldSnapshot{
            .m_ActorHandle = actorHandle,
            .m_ComponentHandle = mesh.GetHandle(),
            .m_Actor = &actor,
            .m_Component = &mesh,
            .m_Label = actor.GetDebugLabel(),
            .m_Transform = mesh.GetRelativeTransform(),
            .m_BaseColor = mesh.GetMaterialBaseColor(),
            .m_StaticMeshReference = mesh.GetStaticMeshReference().ToSerializedString(),
        };
    }

    void CheckTransactionalDestinationUnchanged(
        Ant::Scene::World& world,
        const SeededWorldSnapshot& snapshot)
    {
        CHECK(world.GetActorCount() == 1);
        Ant::Scene::Actor* actor = world.ResolveActor(snapshot.m_ActorHandle);
        REQUIRE(actor == snapshot.m_Actor);
        CHECK(actor->GetDebugLabel() == snapshot.m_Label);
        auto* mesh = actor->GetComponent<Ant::Scene::StaticMeshComponent>();
        REQUIRE(mesh == snapshot.m_Component);
        CHECK(mesh->GetHandle() == snapshot.m_ComponentHandle);
        CHECK(mesh->GetRelativeTransform().IsNearlyEqual(snapshot.m_Transform));
        CHECK(mesh->GetMaterialBaseColor().IsNearlyEqual(snapshot.m_BaseColor));
        CHECK(mesh->GetStaticMeshReference().ToSerializedString()
            == snapshot.m_StaticMeshReference);
    }
}

TEST_CASE("LegacySceneObjectId allocator and AssetReference normalize saved identity", "[Serialization]")
{
    Ant::Serialization::LegacySceneObjectIdAllocator allocator;
    const Ant::Serialization::LegacySceneObjectId actorId = allocator.Allocate();
    const Ant::Serialization::LegacySceneObjectId componentId = allocator.Allocate();
    CHECK(actorId.IsValid());
    CHECK(componentId.IsValid());
    CHECK(actorId != componentId);

    const Ant::Asset::AssetReference reference("asset://Materials\\Checker.antmat");
    CHECK(reference.GetPath() == "asset://Materials/Checker.antmat");
    CHECK(reference.IsValid());

    const Ant::Asset::AssetReference emptyReference;
    CHECK_FALSE(emptyReference.IsValid());
}

TEST_CASE("SceneSerializer staging inherits the exact destination authoring services", "[Serialization][Scene][Task3F][Composition]")
{
    Ant::Reflection::TypeRegistry registryA = BuildM8Registry();
    Ant::Reflection::TypeRegistry registryB = BuildM8Registry();
    Ant::Scene::ActorTypeCatalog catalogA;
    Ant::Scene::ActorTypeCatalog catalogB;
    REQUIRE(catalogA.Freeze(registryA).m_bSuccess);
    REQUIRE(catalogB.Freeze(registryB).m_bSuccess);
    CHECK(catalogA.IsFrozenAgainst(registryA));
    CHECK_FALSE(catalogA.IsFrozenAgainst(registryB));
    CHECK(catalogB.IsFrozenAgainst(registryB));
    CHECK_FALSE(catalogB.IsFrozenAgainst(registryA));

    Ant::Scene::World world;
    world.SetTypeRegistry(&registryA);
    REQUIRE(world.SetActorTypeCatalog(&catalogA));
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    const std::string scene =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Composed\"\n";

    const Ant::Serialization::SceneLoadResult wrongPair =
        Ant::Serialization::SceneSerializer::LoadWorld(
            scene,
            world,
            registryB,
            "WrongPair.antscene");
    CHECK_FALSE(wrongPair.m_bPublished);
    CHECK(wrongPair.m_Diagnostics.HasErrors());
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(world.GetActorCount() == 0);
    CHECK(world.GetTypeRegistry() == &registryA);
    CHECK(world.GetActorTypeCatalog() == &catalogA);

    const Ant::Serialization::SceneLoadResult exactPair =
        Ant::Serialization::SceneSerializer::LoadWorld(
            scene,
            world,
            registryA,
            "ExactPair.antscene");
    REQUIRE(exactPair.m_bPublished);
    CHECK(world.GetTypeRegistry() == &registryA);
    CHECK(world.GetActorTypeCatalog() == &catalogA);
    CHECK(world.GetActorCount() == 1);
}

TEST_CASE("SceneSerializer saves and loads deterministic reflected scene documents", "[Serialization]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("CameraActor");
    Ant::Scene::Actor& cameraActor = RequireActor(world, cameraHandle);
    cameraActor.SetDebugLabel("Camera");
    Ant::Scene::CameraComponent& camera = cameraActor.AddComponent<Ant::Scene::CameraComponent>();
    camera.SetPerspective(70.0, 1.5, 0.25, 500.0);
    cameraActor.SetRootComponent(&camera);

    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("MeshActor");
    Ant::Scene::Actor& meshActor = RequireActor(world, meshHandle);
    meshActor.SetDebugLabel("Mesh");
    Ant::Scene::StaticMeshComponent& mesh = meshActor.AddComponent<Ant::Scene::StaticMeshComponent>();
    mesh.SetStaticMeshReference(Ant::Asset::AssetReference("asset://Meshes/Triangle.antmesh"));
    mesh.SetMaterialReference(Ant::Asset::AssetReference("asset://Materials/Checker.antmat"));
    mesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f));
    meshActor.SetRootComponent(&mesh);

    const Ant::Scene::ActorHandle lightHandle = world.SpawnActor("LightActor");
    Ant::Scene::Actor& lightActor = RequireActor(world, lightHandle);
    lightActor.SetDebugLabel("Sun");
    Ant::Scene::DirectionalLightComponent& light =
        lightActor.AddComponent<Ant::Scene::DirectionalLightComponent>();
    light.SetIntensity(4.0f);
    light.SetLightColor(Ant::Math::LinearColor(1.0f, 0.9f, 0.7f, 1.0f));
    lightActor.SetRootComponent(&light);

    Ant::Serialization::SceneSaveResult saveResult =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(world, registry);
    REQUIRE(saveResult.m_Diagnostics.HasErrors() == false);
    const std::string firstText = saveResult.m_Text;
    CHECK(firstText.find("AntScene 1") != std::string::npos);
    CHECK(firstText.find("Actor 1 type=Actor label=\"Camera\"") != std::string::npos);
    CHECK(firstText.find("Component 4 type=StaticMeshComponent") != std::string::npos);
    CHECK(firstText.find("StaticMesh = asset://Meshes/Triangle.antmesh") != std::string::npos);
    CHECK(firstText.find("Material = asset://Materials/Checker.antmat") != std::string::npos);
    CHECK(firstText.find("ActorHandle") == std::string::npos);
    CHECK(firstText.find("ComponentHandle") == std::string::npos);
    CHECK(firstText.find("shared_ptr") == std::string::npos);
    CHECK(firstText.find("0x") == std::string::npos);

    Ant::Scene::World loadedWorld;
    Ant::Serialization::SceneLoadResult loadResult =
        Ant::Serialization::SceneSerializer::LoadWorld(firstText, loadedWorld, registry);
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    CHECK(loadedWorld.GetActorCount() == 3);
    CHECK(loadResult.m_Remap.ResolveActor(Ant::Serialization::LegacySceneObjectId(3)).IsValid());

    Ant::Serialization::SceneSaveResult secondSave =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(loadedWorld, registry);
    REQUIRE_FALSE(secondSave.m_Diagnostics.HasErrors());
    CHECK(secondSave.m_Text == firstText);
}

TEST_CASE("SceneSerializer round-trips the checked-in golden scene fixture", "[Serialization][Fixture]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();
    const std::string goldenText = NormalizeLineEndings(ReadTextFile(
        std::filesystem::path(ANT_SERIALIZATION_FIXTURE_DIR) / "GoldenScene.antscene"));

    Ant::Scene::World loadedWorld;
    Ant::Serialization::SceneLoadResult loadResult =
        Ant::Serialization::SceneSerializer::LoadWorld(goldenText, loadedWorld, registry);
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());

    Ant::Serialization::SceneSaveResult saveResult =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(loadedWorld, registry);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text == goldenText);
    CheckNoSavedRuntimeTokens(goldenText);
}

TEST_CASE("SceneSerializer reports property-path diagnostics for invalid documents", "[Serialization]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string invalidType =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Broken\"\n"
        "  Component 2 type=MissingComponent\n";

    Ant::Scene::World world;
    Ant::Serialization::SceneLoadResult invalidTypeResult =
        Ant::Serialization::SceneSerializer::LoadWorld(invalidType, world, registry);
    REQUIRE(invalidTypeResult.m_Diagnostics.HasErrors());
    CHECK(invalidTypeResult.m_Diagnostics.GetRecords()[0].m_ObjectId == Ant::Serialization::LegacySceneObjectId(2));
    CHECK(invalidTypeResult.m_Diagnostics.GetRecords()[0].m_Message.find("MissingComponent") != std::string::npos);

    const std::string invalidProperty =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Broken\"\n"
        "  Component 2 type=StaticMeshComponent\n"
        "    DoesNotExist = 4\n";

    Ant::Scene::World worldWithBadProperty;
    Ant::Serialization::SceneLoadResult invalidPropertyResult =
        Ant::Serialization::SceneSerializer::LoadWorld(
            invalidProperty,
            worldWithBadProperty,
            registry,
            "BrokenScene.antscene");
    REQUIRE(invalidPropertyResult.m_Diagnostics.HasErrors());
    const Ant::Serialization::SerializationDiagnostic& diagnostic =
        invalidPropertyResult.m_Diagnostics.GetRecords()[0];
    CHECK(diagnostic.m_Severity == Ant::Serialization::SerializationDiagnosticSeverity::Error);
    CHECK(diagnostic.m_FilePath == "BrokenScene.antscene");
    CHECK(diagnostic.m_ObjectId == Ant::Serialization::LegacySceneObjectId(2));
    CHECK(diagnostic.m_TypeName == "StaticMeshComponent");
    CHECK(diagnostic.m_PropertyPath.ToString() == "Actors[1].Components[StaticMeshComponent].DoesNotExist");
    CHECK(diagnostic.m_Line == 4);
    CHECK(diagnostic.m_Column == 5);
}

TEST_CASE("SceneSerializer reports source and property-path diagnostics for malformed values", "[Serialization]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string invalidAssetReference =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Broken\"\n"
        "  Component 2 type=StaticMeshComponent\n"
        "    Material = Materials/Checker.antmat\n";

    Ant::Scene::World world;
    Ant::Serialization::SceneLoadResult result =
        Ant::Serialization::SceneSerializer::LoadWorld(
            invalidAssetReference,
            world,
            registry,
            "InvalidReference.antscene");
    REQUIRE(result.m_Diagnostics.HasErrors());
    const Ant::Serialization::SerializationDiagnostic& diagnostic = result.m_Diagnostics.GetRecords()[0];
    CHECK(diagnostic.m_FilePath == "InvalidReference.antscene");
    CHECK(diagnostic.m_Line == 4);
    CHECK(diagnostic.m_Column == 5);
    CHECK(diagnostic.m_ObjectId == Ant::Serialization::LegacySceneObjectId(2));
    CHECK(diagnostic.m_TypeName == "StaticMeshComponent");
    CHECK(diagnostic.m_PropertyPath.ToString() == "Actors[1].Components[StaticMeshComponent].Material");
    CHECK(diagnostic.m_Message.find("Material") != std::string::npos);
}

TEST_CASE("SceneSerializer rejects malformed bool values and partial ids", "[Serialization]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string invalidBool =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Broken\"\n"
        "  Component 2 type=StaticMeshComponent\n"
        "    Active = maybe\n";

    Ant::Scene::World boolWorld;
    Ant::Serialization::SceneLoadResult boolResult =
        Ant::Serialization::SceneSerializer::LoadWorld(invalidBool, boolWorld, registry, "InvalidBool.antscene");
    REQUIRE(boolResult.m_Diagnostics.HasErrors());
    CHECK(boolResult.m_Diagnostics.GetRecords()[0].m_PropertyPath.ToString()
        == "Actors[1].Components[StaticMeshComponent].Active");

    const std::string partialId =
        "AntScene 1\n"
        "Actor 12abc type=Actor label=\"Broken\"\n";

    Ant::Scene::World idWorld;
    Ant::Serialization::SceneLoadResult idResult =
        Ant::Serialization::SceneSerializer::LoadWorld(partialId, idWorld, registry, "InvalidId.antscene");
    REQUIRE(idResult.m_Diagnostics.HasErrors());
    CHECK(idWorld.GetActorCount() == 0);
}

TEST_CASE("SceneSerializer loads bounded legacy scene redirects and saves current names", "[Serialization][Redirect]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string legacyScene =
        "AntScene 0\n"
        "Actor 1 type=Actor label=\"LegacyMesh\"\n"
        "  Component 2 type=MeshComponent\n"
        "    Active = true\n"
        "    BaseColor = Color(0.25, 0.5, 0.75, 1)\n";

    Ant::Scene::World world;
    Ant::Serialization::SceneLoadResult loadResult =
        Ant::Serialization::SceneSerializer::LoadWorld(legacyScene, world, registry, "LegacyScene.antscene");
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    CHECK(loadResult.m_Document.m_Version == 0);
    REQUIRE(loadResult.m_Document.m_Actors.size() == 1);
    REQUIRE(loadResult.m_Document.m_Actors[0].m_Components.size() == 1);
    const Ant::Serialization::LegacySceneComponentRecord& sourceComponent =
        loadResult.m_Document.m_Actors[0].m_Components[0];
    CHECK(sourceComponent.m_TypeName == "MeshComponent");
    REQUIRE(sourceComponent.m_Properties.size() == 2);
    CHECK(sourceComponent.m_Properties[0].m_Name == "Active");
    CHECK(sourceComponent.m_Properties[1].m_Name == "BaseColor");

    Ant::Serialization::SceneSaveResult saveResult =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(world, registry);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("AntScene 1") == 0);
    CHECK(saveResult.m_Text.find("type=StaticMeshComponent") != std::string::npos);
    CHECK(saveResult.m_Text.find("MaterialBaseColor = Color(0.25, 0.5, 0.75, 1)") != std::string::npos);
    CHECK(saveResult.m_Text.find("type=MeshComponent") == std::string::npos);
    CHECK(saveResult.m_Text.find("\n    BaseColor =") == std::string::npos);
}

TEST_CASE("SceneSerializer rejects unsupported document versions with source diagnostics", "[Serialization]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string futureScene =
        "AntScene 99\n"
        "Actor 1 type=Actor label=\"ShouldNotLoad\"\n";

    Ant::Scene::World world;
    Ant::Serialization::SceneLoadResult result =
        Ant::Serialization::SceneSerializer::LoadWorld(futureScene, world, registry, "Future.antscene");
    REQUIRE(result.m_Diagnostics.HasErrors());
    CHECK_FALSE(result.m_bPublished);
    CHECK(world.GetActorCount() == 0);
    const Ant::Serialization::SerializationDiagnostic& diagnostic = result.m_Diagnostics.GetRecords()[0];
    CHECK(diagnostic.m_FilePath == "Future.antscene");
    CHECK(diagnostic.m_Line == 1);
    CHECK(diagnostic.m_Column == 1);
    CHECK(diagnostic.m_Message.find("unsupported") != std::string::npos);
}

TEST_CASE(
    "SceneSerializer preserves the destination for every hostile scene input",
    "[Serialization][Scene][Transactional]")
{
    const Ant::Reflection::TypeRegistry registry = BuildM8Registry();
    struct HostileScene
    {
        const char* m_Name;
        const char* m_Text;
    };
    const std::array hostileScenes{
        HostileScene{ "empty input", "" },
        HostileScene{
            "invalid actor header",
            "AntScene 1\nActor 1 type=Actor\n" },
        HostileScene{
            "invalid component header",
            "AntScene 1\nActor 1 type=Actor label=\"Broken\"\nComponent type=SceneComponent\n" },
        HostileScene{
            "duplicate actor id",
            "AntScene 1\nActor 1 type=Actor label=\"A\"\nActor 1 type=Actor label=\"B\"\n" },
        HostileScene{
            "duplicate component id",
            "AntScene 1\nActor 1 type=Actor label=\"A\"\n"
            "Component 2 type=SceneComponent\nComponent 2 type=StaticMeshComponent\n" },
        HostileScene{
            "component without required actor owner",
            "AntScene 1\nComponent 2 type=SceneComponent\n" },
        HostileScene{
            "unresolved asset reference",
            "AntScene 1\nActor 1 type=Actor label=\"Mesh\"\n"
            "Component 2 type=StaticMeshComponent\nMaterial = Materials/Missing.antmat\n" },
        HostileScene{
            "unsupported version",
            "AntScene 99\nActor 1 type=Actor label=\"Future\"\n" },
        HostileScene{
            "non-finite camera field of view",
            "AntScene 1\nActor 1 type=Actor label=\"Camera\"\n"
            "Component 2 type=CameraComponent\nFieldOfViewYDegrees = nan\n" },
        HostileScene{
            "negative camera aspect ratio",
            "AntScene 1\nActor 1 type=Actor label=\"Camera\"\n"
            "Component 2 type=CameraComponent\nAspectRatio = -1\n" },
        HostileScene{
            "negative light intensity",
            "AntScene 1\nActor 1 type=Actor label=\"Light\"\n"
            "Component 2 type=DirectionalLightComponent\nIntensity = -1\n" },
        HostileScene{
            "infinite light color",
            "AntScene 1\nActor 1 type=Actor label=\"Light\"\n"
            "Component 2 type=DirectionalLightComponent\nColor = Color(inf, 1, 1, 1)\n" },
        HostileScene{
            "non-finite transform",
            "AntScene 1\nActor 1 type=Actor label=\"Mesh\"\n"
            "Component 2 type=StaticMeshComponent\n"
            "RelativeTransform = Transform(Location=(nan, 0, 0), Rotation=(0, 0, 0, 1), Scale=(1, 1, 1))\n" },
    };

    for (const HostileScene& hostile : hostileScenes)
    {
        DYNAMIC_SECTION(hostile.m_Name)
        {
            Ant::Scene::World world;
            const SeededWorldSnapshot snapshot = SeedTransactionalDestination(world);
            Ant::Serialization::SceneLoadResult result;

            REQUIRE_NOTHROW(result = Ant::Serialization::SceneSerializer::LoadWorld(
                hostile.m_Text,
                world,
                registry,
                std::string(hostile.m_Name) + ".antscene"));
            REQUIRE(result.m_Diagnostics.HasErrors());
            CHECK_FALSE(result.m_bPublished);
            CHECK_FALSE(result.m_Remap.ResolveActor(
                Ant::Serialization::LegacySceneObjectId(1)).IsValid());
            CheckTransactionalDestinationUnchanged(world, snapshot);
        }
    }
}

TEST_CASE(
    "SceneSerializer rejects a poisoned canonical Component product without destination drift",
    "[Serialization][Scene][Authoring][Snapshot][Task3F][Factory]")
{
    const Ant::Reflection::TypeRegistry registry =
        BuildSnapshotPoisonedSerializationRegistry();
    Ant::Scene::World world;
    const SeededWorldSnapshot snapshot = SeedTransactionalDestination(world);
    const std::uint64_t revision = world.GetMutationRevision();

    const Ant::Serialization::SceneLoadResult result =
        Ant::Serialization::SceneSerializer::LoadWorld(
            "AntScene 1\n"
            "Actor 1 type=Actor label=\"Poisoned\"\n"
            "Component 2 type=SnapshotPoisonedSerializationComponent\n",
            world,
            registry,
            "PoisonedFactory.antscene");

    REQUIRE(result.m_Diagnostics.HasErrors());
    CHECK_FALSE(result.m_bPublished);
    CHECK_FALSE(result.m_Remap.ResolveActor(
        Ant::Serialization::LegacySceneObjectId(1)).IsValid());
    CHECK(world.GetMutationRevision() == revision);
    CHECK(world.GetTypeRegistry() == nullptr);
    CheckTransactionalDestinationUnchanged(world, snapshot);
}

TEST_CASE(
    "SceneSerializer accepts leading blank lines and publishes one complete replacement",
    "[Serialization][Scene][Transactional]")
{
    const Ant::Reflection::TypeRegistry registry = BuildM8Registry();
    Ant::Scene::World world;
    SeedTransactionalDestination(world);
    const std::string text =
        "\n  \n\t\n"
        "AntScene 1\n"
        "Actor 10 type=Actor label=\"Loaded\"\n"
        "Component 11 type=SceneComponent\n"
        "RelativeTransform = Transform(Location=(7, 8, 9), Rotation=(0, 0, 0, 1), Scale=(1, 1, 1))\n";

    const Ant::Serialization::SceneLoadResult result =
        Ant::Serialization::SceneSerializer::LoadWorld(
            text,
            world,
            registry,
            "LeadingBlankLines.antscene");

    REQUIRE(result.m_bPublished);
    REQUIRE_FALSE(result.m_Diagnostics.HasErrors());
    CHECK(world.GetActorCount() == 1);
    const Ant::Scene::ActorHandle loadedHandle =
        result.m_Remap.ResolveActor(Ant::Serialization::LegacySceneObjectId(10));
    const Ant::Scene::Actor* loadedActor = world.ResolveActor(loadedHandle);
    REQUIRE(loadedActor != nullptr);
    CHECK(loadedActor->GetDebugLabel() == "Loaded");
    CHECK(loadedActor->GetActorLocation().IsNearlyEqual(Ant::Math::Vector3(7.0, 8.0, 9.0)));
}

TEST_CASE(
    "SceneSerializer parse and instantiate phases reject invalid manual property types",
    "[Serialization][Scene][Transactional]")
{
    const Ant::Reflection::TypeRegistry registry = BuildM8Registry();
    const Ant::Serialization::SceneDocumentLoadResult parsed =
        Ant::Serialization::SceneSerializer::ParseDocument(
            "AntScene 1\nActor 1 type=Actor label=\"Parsed\"\n",
            registry,
            "Parsed.antscene");
    REQUIRE_FALSE(parsed.m_Diagnostics.HasErrors());
    REQUIRE(parsed.m_Document.m_Actors.size() == 1);

    Ant::Serialization::LegacySceneDocument invalidDocument;
    invalidDocument.m_Actors.push_back(Ant::Serialization::LegacySceneActorRecord{
        .m_Id = Ant::Serialization::LegacySceneObjectId(1),
        .m_TypeName = "Actor",
        .m_Label = "SetterFailure",
        .m_Components = {
            Ant::Serialization::LegacySceneComponentRecord{
                .m_Id = Ant::Serialization::LegacySceneObjectId(2),
                .m_TypeName = "StaticMeshComponent",
                .m_Properties = {
                    Ant::Serialization::LegacyScenePropertyRecord{
                        .m_Name = "Active",
                        .m_Value = Ant::Reflection::PropertyValue::FromString("wrong type"),
                    },
                },
            },
        },
    });
    Ant::Scene::World stagingWorld(Ant::Scene::WorldLifecycleMode::Deferred);
    Ant::Serialization::SceneLoadResult instantiateResult;

    REQUIRE_NOTHROW(instantiateResult = Ant::Serialization::SceneSerializer::InstantiateDocument(
        invalidDocument,
        stagingWorld,
        registry));
    REQUIRE(instantiateResult.m_Diagnostics.HasErrors());
    CHECK(instantiateResult.m_Diagnostics.GetRecords()[0].m_PropertyPath.ToString()
        == "Actors[1].Components[StaticMeshComponent].Active");
}

TEST_CASE(
    "SceneSerializer catches a genuine setter exception and preserves the destination",
    "[Serialization][Scene][Transactional]")
{
    const Ant::Reflection::TypeRegistry registry = BuildThrowingSetterRegistry();
    Ant::Scene::World world;
    const SeededWorldSnapshot snapshot = SeedTransactionalDestination(world);

    Ant::Serialization::SceneLoadResult result;
    REQUIRE_NOTHROW(result = Ant::Serialization::SceneSerializer::LoadWorld(
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Setter\"\n"
        "Component 2 type=SceneComponent\n"
        "FailOnSet = true\n",
        world,
        registry,
        "SetterFailure.antscene"));

    REQUIRE(result.m_Diagnostics.HasErrors());
    CHECK_FALSE(result.m_bPublished);
    CHECK_FALSE(result.m_Remap.ResolveActor(
        Ant::Serialization::LegacySceneObjectId(1)).IsValid());
    CheckTransactionalDestinationUnchanged(world, snapshot);
    const Ant::Serialization::SerializationDiagnostic& diagnostic =
        result.m_Diagnostics.GetRecords().back();
    CHECK(diagnostic.m_FilePath == "SetterFailure.antscene");
    CHECK(diagnostic.m_ObjectId == Ant::Serialization::LegacySceneObjectId(2));
    CHECK(diagnostic.m_PropertyPath.ToString()
        == "Actors[1].Components[SceneComponent].FailOnSet");
    CHECK(diagnostic.m_Message.find("injected setter failure") != std::string::npos);
}

TEST_CASE(
    "SceneSerializer reports post-commit registration failures as warnings",
    "[Serialization][Scene][Transactional]")
{
    const Ant::Reflection::TypeRegistry registry = BuildThrowingRegisterRegistry();
    Ant::Scene::World world;
    SeedTransactionalDestination(world);

    Ant::Serialization::SceneLoadResult result;
    REQUIRE_NOTHROW(result = Ant::Serialization::SceneSerializer::LoadWorld(
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Published\"\n"
        "Component 2 type=ThrowingRegisterComponent\n",
        world,
        registry,
        "ThrowingRegister.antscene"));

    REQUIRE(result.m_bPublished);
    CHECK_FALSE(result.m_Diagnostics.HasErrors());
    REQUIRE_FALSE(result.m_Diagnostics.GetRecords().empty());
    const Ant::Serialization::SerializationDiagnostic& diagnostic =
        result.m_Diagnostics.GetRecords().back();
    CHECK(diagnostic.m_Severity ==
        Ant::Serialization::SerializationDiagnosticSeverity::Warning);
    CHECK(diagnostic.m_Message.find("ComponentRegister") != std::string::npos);
    CHECK(result.m_Diagnostics.GetDroppedDiagnosticCount() == 0);
    CHECK(world.GetActorCount() == 1);
    CHECK(world.ResolveActor(result.m_Remap.ResolveActor(
        Ant::Serialization::LegacySceneObjectId(1))) != nullptr);
}

TEST_CASE(
    "SceneSerializer returns committed publication when warning storage fails",
    "[Serialization][Scene][Transactional][Diagnostics]")
{
    const Ant::Reflection::TypeRegistry registry = BuildThrowingRegisterRegistry();
    Ant::Scene::World world;
    SeedTransactionalDestination(world);
    ScopedWarningAddFailure warningAddFailure;

    Ant::Serialization::SceneLoadResult result;
    REQUIRE_NOTHROW(result = Ant::Serialization::SceneSerializer::LoadWorld(
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Published\"\n"
        "Component 2 type=ThrowingRegisterComponent\n",
        world,
        registry,
        "ThrowingWarningStorage.antscene"));

    REQUIRE(result.m_bPublished);
    CHECK_FALSE(result.m_Diagnostics.HasErrors());
    CHECK(result.m_Diagnostics.GetRecords().empty());
    CHECK(result.m_Diagnostics.GetDroppedDiagnosticCount() == 1);
    CHECK(world.GetActorCount() == 1);
    CHECK(world.ResolveActor(result.m_Remap.ResolveActor(
        Ant::Serialization::LegacySceneObjectId(1))) != nullptr);
}

TEST_CASE(
    "SceneSerializer round trips ScriptComponent through shared runtime reflection",
    "[Serialization][Scene][Script][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World sourceWorld;
    sourceWorld.SetTypeRegistry(&registry);
    Ant::Scene::Actor& sourceActor =
        RequireActor(sourceWorld, sourceWorld.SpawnActor("ScriptActor"));
    Ant::Script::ScriptComponent& sourceScript =
        sourceActor.AddComponent<Ant::Script::ScriptComponent>();
    sourceScript.SetScriptName("Gameplay.Test");

    const Ant::Serialization::SceneSaveResult saved =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(sourceWorld, registry);
    REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
    CHECK(saved.m_Text.find("type=ScriptComponent") != std::string::npos);
    CHECK(saved.m_Text.find("ScriptName = \"Gameplay.Test\"") != std::string::npos);

    Ant::Scene::World loadedWorld;
    loadedWorld.SetTypeRegistry(&registry);
    const Ant::Serialization::SceneLoadResult loaded =
        Ant::Serialization::SceneSerializer::LoadWorld(
            saved.m_Text,
            loadedWorld,
            registry,
            "ScriptRoundTrip.antscene");

    REQUIRE(loaded.m_bPublished);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    Ant::Scene::Actor* loadedActor = loadedWorld.ResolveActor(
        loaded.m_Remap.ResolveActor(Ant::Serialization::LegacySceneObjectId(1)));
    REQUIRE(loadedActor != nullptr);
    Ant::Script::ScriptComponent* loadedScript =
        loadedActor->GetComponent<Ant::Script::ScriptComponent>();
    REQUIRE(loadedScript != nullptr);
    CHECK(loadedScript->GetScriptName() == "Gameplay.Test");
    CHECK(loadedWorld.GetTypeRegistry() == &registry);
}

TEST_CASE(
    "SceneSerializer adopts the registry before activating an unbound ScriptComponent World",
    "[Serialization][Scene][Script][Registry][FinalAudit]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World world;
    REQUIRE(world.GetTypeRegistry() == nullptr);
    const Ant::Serialization::SceneLoadResult loaded =
        Ant::Serialization::SceneSerializer::LoadWorld(
            "AntScene 1\n"
            "Actor 1 type=Actor label=\"AdoptedScriptActor\"\n"
            "Component 2 type=ScriptComponent\n"
            "ScriptName = \"Gameplay.Adopted\"\n",
            world,
            registry,
            "AdoptedRegistry.antscene");

    REQUIRE(loaded.m_bPublished);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    CHECK(world.GetTypeRegistry() == &registry);
    Ant::Scene::Actor* actor = world.ResolveActor(
        loaded.m_Remap.ResolveActor(Ant::Serialization::LegacySceneObjectId(1)));
    REQUIRE(actor != nullptr);
    Ant::Script::ScriptComponent* script =
        actor->GetComponent<Ant::Script::ScriptComponent>();
    REQUIRE(script != nullptr);

    Ant::SharedPtr<RegistryCapturingScriptBackend> backend =
        Ant::MakeShared<RegistryCapturingScriptBackend>();
    script->SetBackend(backend);
    CHECK(backend->m_CreateCount == 1);
    CHECK(backend->m_Registry == &registry);
    CHECK_FALSE(script->GetDiagnostics().HasErrors());
}

TEST_CASE(
    "SceneSerializer clears a partial remap when public instantiation fails",
    "[Serialization][Scene][Transactional][FinalAudit]")
{
    const Ant::Reflection::TypeRegistry registry = BuildThrowingSetterRegistry();
    Ant::Serialization::LegacySceneDocument document;
    document.m_SourceName = "PartialRemap.antscene";
    document.m_Actors.push_back(Ant::Serialization::LegacySceneActorRecord{
        .m_Id = Ant::Serialization::LegacySceneObjectId(41),
        .m_TypeName = "Actor",
        .m_Label = "PartiallyInstantiated",
        .m_Components = {
            Ant::Serialization::LegacySceneComponentRecord{
                .m_Id = Ant::Serialization::LegacySceneObjectId(42),
                .m_TypeName = "SceneComponent",
                .m_Properties = {
                    Ant::Serialization::LegacyScenePropertyRecord{
                        .m_Name = "FailOnSet",
                        .m_Value = Ant::Reflection::PropertyValue::FromBool(true),
                    },
                },
            },
        },
    });
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);

    const Ant::Serialization::SceneLoadResult result =
        Ant::Serialization::SceneSerializer::InstantiateDocument(
            document,
            staging,
            registry);

    REQUIRE(result.m_Diagnostics.HasErrors());
    CHECK(staging.GetActorCount() == 1);
    CHECK_FALSE(result.m_Remap.ResolveActor(
        Ant::Serialization::LegacySceneObjectId(41)).IsValid());
}

TEST_CASE("Serialization and script consumers use Scene reflection component type resolution", "[Serialization][Reflection][Source]")
{
    const std::filesystem::path serializerPath =
        std::filesystem::path(ANT_SERIALIZATION_PRIVATE_DIR) / "SceneSerializer.cpp";
    const std::filesystem::path scriptContextPath =
        std::filesystem::path(ANT_SCRIPT_PRIVATE_DIR) / "ScriptContext.cpp";

    std::ifstream serializerInput(serializerPath);
    std::ifstream scriptInput(scriptContextPath);
    REQUIRE(serializerInput);
    REQUIRE(scriptInput);

    const std::string serializerSource{
        std::istreambuf_iterator<char>(serializerInput),
        std::istreambuf_iterator<char>() };
    const std::string scriptSource{
        std::istreambuf_iterator<char>(scriptInput),
        std::istreambuf_iterator<char>() };

    CHECK(serializerSource.find("ComponentTypeName") == std::string::npos);
    CHECK(serializerSource.find("dynamic_cast") == std::string::npos);
    CHECK(scriptSource.find("ComponentTypeName") == std::string::npos);
    CHECK(scriptSource.find("dynamic_cast") == std::string::npos);
}

TEST_CASE("AssetSerializer round-trips minimal material documents", "[Serialization][Asset]")
{
    Ant::Serialization::MaterialAssetDocument document;
    document.m_DebugName = "Checker";
    document.m_BaseColor = Ant::Math::LinearColor(0.2f, 0.4f, 0.6f, 1.0f);
    document.m_AlbedoTexture = Ant::Asset::AssetReference("asset://Textures/Checker.anttex");

    Ant::Serialization::AssetSaveResult saveResult =
        Ant::Serialization::AssetSerializer::SaveMaterial(document);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("AntMaterial 1") != std::string::npos);
    CHECK(saveResult.m_Text.find("AlbedoTexture = asset://Textures/Checker.anttex") != std::string::npos);

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(saveResult.m_Text);
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    CHECK(loadResult.m_Document.m_DebugName == "Checker");
    CHECK(loadResult.m_Document.m_BaseColor.B() == Catch::Approx(0.6f));
    CHECK(loadResult.m_Document.m_AlbedoTexture.GetPath() == "asset://Textures/Checker.anttex");

    Ant::Serialization::AssetSaveResult secondSave =
        Ant::Serialization::AssetSerializer::SaveMaterial(loadResult.m_Document);
    REQUIRE_FALSE(secondSave.m_Diagnostics.HasErrors());
    CHECK(secondSave.m_Text == saveResult.m_Text);
}

TEST_CASE("AssetSerializer saves and reopens untextured materials", "[Serialization][Asset][M9]")
{
    Ant::Serialization::MaterialAssetDocument document;
    document.m_DebugName = "Untextured";

    const Ant::Serialization::AssetSaveResult saveResult =
        Ant::Serialization::AssetSerializer::SaveMaterial(document);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("AlbedoTexture = None") != std::string::npos);

    const Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(
            saveResult.m_Text,
            "Untextured.antmat");
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    CHECK_FALSE(loadResult.m_Document.m_AlbedoTexture.IsValid());

    const Ant::Serialization::AssetSaveResult reopenSave =
        Ant::Serialization::AssetSerializer::SaveMaterial(loadResult.m_Document);
    REQUIRE_FALSE(reopenSave.m_Diagnostics.HasErrors());
    CHECK(reopenSave.m_Text == saveResult.m_Text);
}

TEST_CASE("Material v2 preserves PBR parameters and all authored texture references", "[Serialization][Asset][M13]")
{
    using Ant::Asset::AssetReference;
    using Ant::Asset::MaterialAsset;
    using Ant::Asset::MaterialTextureSlot;
    using Ant::Serialization::AssetSerializer;

    Ant::Serialization::MaterialAssetDocument document;
    document.m_DebugName = "PaintedSteel";
    document.m_AlbedoTexture = AssetReference("asset://Textures/Paint.anttex");
    document.m_NormalTexture = AssetReference("asset://Textures/Normal.anttex");
    document.m_OrmTexture = AssetReference("asset://Textures/Orm.anttex");
    document.m_Surface.m_Metallic = 0.75f;
    document.m_Surface.m_Roughness = 0.65f;
    document.m_Surface.m_NormalScale = 1.2f;
    document.m_Surface.m_Emissive = Ant::Math::LinearColor(0.0f, 2.5f, 0.0f, 1.0f);

    const auto saved = AssetSerializer::SaveMaterial(document);
    REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
    CHECK(saved.m_Text.starts_with("AntMaterial 2\n"));
    const auto loaded = AssetSerializer::LoadMaterial(saved.m_Text);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    CHECK(loaded.m_Document.m_AlbedoTexture == document.m_AlbedoTexture);
    CHECK(loaded.m_Document.m_NormalTexture == document.m_NormalTexture);
    CHECK(loaded.m_Document.m_OrmTexture == document.m_OrmTexture);
    CHECK(loaded.m_Document.m_Surface.m_Metallic == Catch::Approx(0.75f));
    CHECK(loaded.m_Document.m_Surface.m_Roughness == Catch::Approx(0.65f));
    CHECK(loaded.m_Document.m_Surface.m_NormalScale == Catch::Approx(1.2f));
    CHECK(loaded.m_Document.m_Surface.m_Emissive.G() == Catch::Approx(2.5f));
    CHECK(AssetSerializer::SaveMaterial(loaded.m_Document).m_Text == saved.m_Text);

    const auto invalid = AssetSerializer::LoadMaterial(
        "AntMaterial 2\nRoughness = 1.1\nNormalScale = nan\nEmissive = Color(0, -1, 0, 1)\n");
    REQUIRE(invalid.m_Diagnostics.GetRecords().size() == 3);
    CHECK(invalid.m_Diagnostics.GetRecords()[0].m_PropertyPath.ToString() == "MaterialAsset.Roughness");
    CHECK(invalid.m_Diagnostics.GetRecords()[1].m_PropertyPath.ToString() == "MaterialAsset.NormalScale");
    CHECK(invalid.m_Diagnostics.GetRecords()[2].m_PropertyPath.ToString() == "MaterialAsset.Emissive");

    const MaterialAsset defaults;
    CHECK(defaults.GetSurfaceParameters().m_Metallic == 0.0f);
    CHECK(defaults.GetSurfaceParameters().m_Roughness == 0.5f);
    CHECK(defaults.GetSurfaceParameters().m_NormalScale == 1.0f);
    CHECK_FALSE(defaults.GetTextureReference(MaterialTextureSlot::Normal).IsValid());
    CHECK_FALSE(defaults.GetTextureReference(MaterialTextureSlot::Orm).IsValid());
}

TEST_CASE("Material coverage survives save and reload and accepts glTF cutoff boundaries", "[Serialization][Asset][M28]")
{
    using Ant::Serialization::AssetSerializer;
    auto old = AssetSerializer::LoadMaterial("AntMaterial 2\nRoughness = 0.75\n");
    REQUIRE_FALSE(old.m_Diagnostics.HasErrors());
    CHECK_FALSE(old.m_Document.m_Surface.m_bAlphaMasked);
    CHECK_FALSE(old.m_Document.m_Surface.m_bDoubleSided);
    auto& surface = old.m_Document.m_Surface;
    surface.m_bAlphaMasked = true;
    surface.m_bDoubleSided = true;
    for (float cutoff : {0.0f, 0.5f, 1.25f})
    {
        surface.m_AlphaCutoff = cutoff;
        const auto saved = AssetSerializer::SaveMaterial(old.m_Document);
        REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
        CHECK(saved.m_Text.starts_with("AntMaterial 3\n"));
        const auto loaded = AssetSerializer::LoadMaterial(saved.m_Text);
        REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
        CHECK(loaded.m_Document.m_Surface.m_AlphaCutoff == cutoff);
        CHECK(loaded.m_Document.m_Surface.m_bDoubleSided);
        CHECK(loaded.m_Document.m_Surface.m_bAlphaMasked);
        CHECK(loaded.m_Document.m_Surface.m_Roughness == 0.75f);
        CHECK(AssetSerializer::SaveMaterial(loaded.m_Document).m_Text == saved.m_Text);
    }
    const auto bad = AssetSerializer::LoadMaterial(
        "AntMaterial 3\nAlphaMode = BLEND\nDoubleSided = yes\nAlphaCutoff = -0.1\n");
    CHECK(bad.m_Diagnostics.GetRecords().size() == 3);
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 2\nDoubleSided = true\n").m_Diagnostics.HasErrors());
}

TEST_CASE("Thin glass definitions and material overrides preserve their explicit alpha mode", "[Serialization][Material]")
{
    using Ant::Serialization::AssetSerializer;
    const auto base = AssetSerializer::LoadMaterial(
        "AntMaterial 5\nAlphaMode = THIN_GLASS\nDoubleSided = true\n");
    REQUIRE_FALSE(base.m_Diagnostics.HasErrors());
    CHECK(base.m_Document.m_Surface.m_bThinGlass);
    CHECK_FALSE(base.m_Document.m_Surface.m_bAlphaMasked);
    const auto written = AssetSerializer::SaveMaterial(base.m_Document);
    REQUIRE_FALSE(written.m_Diagnostics.HasErrors());
    CHECK(written.m_Text.starts_with("AntMaterial 5\n"));
    CHECK(written.m_Text.find("AlphaMode = THIN_GLASS") != std::string::npos);

    auto instance = AssetSerializer::LoadMaterial("AntMaterial 4\nParent = asset://Game/Glass.antmat\n");
    REQUIRE_FALSE(instance.m_Diagnostics.HasErrors());
    REQUIRE(AssetSerializer::EditMaterialOverride(instance.m_Document, "AlphaMode", "THIN_GLASS"));
    CHECK(AssetSerializer::SaveMaterial(instance.m_Document).m_Text.find("Override.AlphaMode = THIN_GLASS") != std::string::npos);
    REQUIRE(AssetSerializer::EditMaterialOverride(instance.m_Document, "AlphaMode", "MASK"));
    CHECK_FALSE(instance.m_Document.m_Surface.m_bThinGlass);
    CHECK(instance.m_Document.m_Surface.m_bAlphaMasked);
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 3\nAlphaMode = THIN_GLASS\n").m_Diagnostics.HasErrors());
}

TEST_CASE("SceneSerializer saves and reopens empty static mesh components", "[Serialization][M9]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();
    Ant::Scene::World world;
    Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("EmptyMeshActor"));
    Ant::Scene::StaticMeshComponent& mesh =
        actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&mesh);

    const Ant::Serialization::SceneSaveResult saveResult =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(world, registry);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("StaticMesh = None") != std::string::npos);
    CHECK(saveResult.m_Text.find("Material = None") != std::string::npos);

    Ant::Scene::World reopenedWorld;
    const Ant::Serialization::SceneLoadResult loadResult =
        Ant::Serialization::SceneSerializer::LoadWorld(
            saveResult.m_Text,
            reopenedWorld,
            registry,
            "EmptyMesh.antscene");
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());

    const Ant::Scene::Actor* reopenedActor = nullptr;
    reopenedWorld.ForEachActor(
        [&](const Ant::Scene::Actor& candidate)
        {
            reopenedActor = &candidate;
        });
    REQUIRE(reopenedActor != nullptr);
    const auto* reopenedMesh =
        reopenedActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(reopenedMesh != nullptr);
    CHECK_FALSE(reopenedMesh->GetStaticMeshReference().IsValid());
    CHECK_FALSE(reopenedMesh->GetMaterialReference().IsValid());

    const Ant::Serialization::SceneSaveResult reopenSave =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(reopenedWorld, registry);
    REQUIRE_FALSE(reopenSave.m_Diagnostics.HasErrors());
    CHECK(reopenSave.m_Text == saveResult.m_Text);
}

TEST_CASE("AssetSerializer round-trips persistent material texture references", "[Serialization][Asset][M9]")
{
    const auto id = Ant::Asset::AssetId::Parse("33333333-4444-5555-6666-777777777777");
    const auto path = Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex");
    REQUIRE(id.HasValue());
    REQUIRE(path.HasValue());

    Ant::Serialization::MaterialAssetDocument document;
    document.m_DebugName = "Checker";
    document.m_AlbedoTexture = Ant::Asset::AssetReference::FromIdAndPath(
        id.GetValue(),
        path.GetValue(),
        Ant::Asset::AssetType::Texture);

    Ant::Serialization::AssetSaveResult saveResult =
        Ant::Serialization::AssetSerializer::SaveMaterial(document);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find(
        "AlbedoTexture = AssetRef(Id=33333333-4444-5555-6666-777777777777, Path=asset://Game/Textures/Checker.anttex, Type=Texture)") !=
        std::string::npos);

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(saveResult.m_Text);
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    CHECK(loadResult.m_Document.m_AlbedoTexture.IsPersistent());
    CHECK(loadResult.m_Document.m_AlbedoTexture.GetTypeHint() == Ant::Asset::AssetType::Texture);
    CHECK(loadResult.m_Document.m_AlbedoTexture.GetAssetPath().ToString() == "asset://Game/Textures/Checker.anttex");
}

TEST_CASE("AssetSerializer reports diagnostics for malformed persistent references", "[Serialization][Asset][M9]")
{
    const std::string invalidId =
        "AntMaterial 1\n"
        "AlbedoTexture = AssetRef(Id=not-a-guid, Path=asset://Game/Textures/Checker.anttex, Type=Texture)\n";
    Ant::Serialization::MaterialAssetLoadResult idResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(invalidId, "BadMaterial.antmat");
    REQUIRE(idResult.m_Diagnostics.HasErrors());
    CHECK(idResult.m_Diagnostics.GetRecords()[0].m_Message.find("guid") != std::string::npos);

    const std::string invalidPath =
        "AntMaterial 1\n"
        "AlbedoTexture = AssetRef(Id=33333333-4444-5555-6666-777777777777, Path=asset://Game/../Checker.anttex, Type=Texture)\n";
    Ant::Serialization::MaterialAssetLoadResult pathResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(invalidPath, "BadMaterial.antmat");
    REQUIRE(pathResult.m_Diagnostics.HasErrors());
    CHECK(pathResult.m_Diagnostics.GetRecords()[0].m_Message.find("path") != std::string::npos);

    const std::string invalidType =
        "AntMaterial 1\n"
        "AlbedoTexture = AssetRef(Id=33333333-4444-5555-6666-777777777777, Path=asset://Game/Textures/Checker.anttex, Type=Typo)\n";
    Ant::Serialization::MaterialAssetLoadResult typeResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(invalidType, "BadMaterial.antmat");
    REQUIRE(typeResult.m_Diagnostics.HasErrors());
    CHECK(typeResult.m_Diagnostics.GetRecords()[0].m_Message.find("type") != std::string::npos);
}

TEST_CASE("SceneSerializer loads and saves persistent asset references", "[Serialization][M9]")
{
    Ant::Reflection::TypeRegistry registry = BuildM8Registry();

    const std::string text =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Mesh\"\n"
        "  Component 2 type=StaticMeshComponent\n"
        "    StaticMesh = AssetRef(Id=11111111-2222-3333-4444-555555555555, Path=asset://Game/Meshes/Triangle.antmesh, Type=StaticMesh)\n"
        "    Material = AssetRef(Id=22222222-3333-4444-5555-666666666666, Path=asset://Game/Materials/Checker.antmat, Type=Material)\n";

    Ant::Scene::World world;
    Ant::Serialization::SceneLoadResult loadResult =
        Ant::Serialization::SceneSerializer::LoadWorld(text, world, registry, "PersistentScene.antscene");
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());
    REQUIRE(world.GetActorCount() == 1);

    const Ant::Scene::Actor* actor = nullptr;
    world.ForEachActor([&](const Ant::Scene::Actor& candidate) { actor = &candidate; });
    REQUIRE(actor != nullptr);
    const auto* mesh = actor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(mesh != nullptr);
    CHECK(mesh->GetStaticMeshReference().IsPersistent());
    CHECK(mesh->GetMaterialReference().GetTypeHint() == Ant::Asset::AssetType::Material);

    Ant::Serialization::SceneSaveResult saveResult =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(world, registry);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("StaticMesh = AssetRef(Id=11111111-2222-3333-4444-555555555555") != std::string::npos);
    CHECK(saveResult.m_Text.find("Material = AssetRef(Id=22222222-3333-4444-5555-666666666666") != std::string::npos);
}

TEST_CASE("AssetSerializer round-trips the checked-in golden material fixture", "[Serialization][Asset][Fixture]")
{
    const std::string goldenText = NormalizeLineEndings(ReadTextFile(
        std::filesystem::path(ANT_SERIALIZATION_FIXTURE_DIR) / "GoldenMaterial.antmat"));

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(goldenText);
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());

    Ant::Serialization::AssetSaveResult saveResult =
        Ant::Serialization::AssetSerializer::SaveMaterial(loadResult.m_Document);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text == goldenText);
    CheckNoSavedRuntimeTokens(goldenText);
}

TEST_CASE("AssetSerializer loads bounded legacy material redirects and saves current names", "[Serialization][Asset][Redirect]")
{
    const std::string legacyMaterial =
        "AntMaterial 0\n"
        "DebugName = \"LegacyChecker\"\n"
        "MaterialBaseColor = Color(0.25, 0.5, 0.75, 1)\n"
        "AlbedoTexture = asset://Textures/Checker.anttex\n";

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(legacyMaterial, "LegacyMaterial.antmat");
    REQUIRE_FALSE(loadResult.m_Diagnostics.HasErrors());

    Ant::Serialization::AssetSaveResult saveResult =
        Ant::Serialization::AssetSerializer::SaveMaterial(loadResult.m_Document);
    REQUIRE_FALSE(saveResult.m_Diagnostics.HasErrors());
    CHECK(saveResult.m_Text.find("AntMaterial 1") == 0);
    CHECK(saveResult.m_Text.find("BaseColor = Color(0.25, 0.5, 0.75, 1)") != std::string::npos);
    CHECK(saveResult.m_Text.find("MaterialBaseColor") == std::string::npos);
}

TEST_CASE("AssetSerializer reports source diagnostics for malformed material fields", "[Serialization][Asset]")
{
    const std::string invalidMaterial =
        "AntMaterial 1\n"
        "DebugName = \"Broken\"\n"
        "BaseColor = nope\n"
        "AlbedoTexture = Textures/Checker.anttex\n";

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(invalidMaterial, "BrokenMaterial.antmat");
    REQUIRE(loadResult.m_Diagnostics.HasErrors());
    const Ant::Serialization::SerializationDiagnostic& diagnostic =
        loadResult.m_Diagnostics.GetRecords()[0];
    CHECK(diagnostic.m_FilePath == "BrokenMaterial.antmat");
    CHECK(diagnostic.m_Line == 3);
    CHECK(diagnostic.m_Column == 1);
    CHECK(diagnostic.m_TypeName == "MaterialAsset");
    CHECK(diagnostic.m_PropertyPath.ToString() == "MaterialAsset.BaseColor");
}

TEST_CASE("AssetSerializer rejects unsupported versions without applying the body", "[Serialization][Asset]")
{
    const std::string futureMaterial =
        "AntMaterial 99\n"
        "DebugName = \"ShouldNotLoad\"\n"
        "BaseColor = Color(0.25, 0.5, 0.75, 1)\n";

    Ant::Serialization::MaterialAssetLoadResult loadResult =
        Ant::Serialization::AssetSerializer::LoadMaterial(futureMaterial, "FutureMaterial.antmat");
    REQUIRE(loadResult.m_Diagnostics.HasErrors());
    CHECK(loadResult.m_Document.m_DebugName.empty());
}
