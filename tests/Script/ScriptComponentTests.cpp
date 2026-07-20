#include "ScriptBackend.h"
#include "ScriptComponent.h"
#include "ScriptContext.h"
#include "ScriptReflection.h"

#include "AssetReflection.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"

#include "Actor.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <string>
#include <vector>

namespace
{
    class RecordingScriptBackend final : public Ant::Script::IScriptBackend
    {
    public:
        void OnCreate(Ant::Script::ScriptContext& context) override
        {
            m_LastRegistry = &context.GetTypeRegistry();
            m_Events.push_back("Create:" + context.GetScriptName());
            const Ant::Script::ScriptPropertyResult label = context.ReadProperty("Actor.DebugLabel");
            if (label.m_bSuccess)
            {
                m_Events.push_back("Label:" + label.m_Value.AsString());
            }
        }

        void OnBeginPlay(Ant::Script::ScriptContext& context) override
        {
            m_Events.push_back("BeginPlay");
            const Ant::Script::ScriptPropertyResult result =
                context.WriteProperty("Actor.DebugLabel", Ant::Reflection::PropertyValue::FromString("ScriptRenamed"));
            if (!result.m_bSuccess)
            {
                m_Events.push_back("WriteFailed:" + result.m_Message);
            }
        }

        void OnTick(Ant::Script::ScriptContext& context, double deltaSeconds) override
        {
            m_Events.push_back("Tick:" + std::to_string(static_cast<int>(deltaSeconds * 1000.0)));
            const Ant::Reflection::FunctionCallResult result = context.InvokeFunction(
                "StaticMeshComponent.SetMaterialBaseColor",
                { Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.9f, 0.1f, 0.2f, 1.0f)) });
            if (!result.m_bSuccess)
            {
                m_Events.push_back("InvokeFailed:" + result.m_Message);
            }
        }

        void OnEndPlay(Ant::Script::ScriptContext&) override
        {
            m_Events.push_back("EndPlay");
        }

        void OnDestroy(Ant::Script::ScriptContext&) override
        {
            m_Events.push_back("Destroy");
        }

        std::vector<std::string> m_Events;
        const Ant::Reflection::TypeRegistry* m_LastRegistry = nullptr;
    };

    Ant::Scene::Actor& RequireActor(Ant::Scene::World& world, Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }
}

TEST_CASE(
    "Runtime reflection composition freezes Asset Scene and Script together",
    "[Script][Reflection][Composition]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    CHECK(registry.FindType("MaterialAsset") != nullptr);
    CHECK(registry.FindType("StaticMeshComponent") != nullptr);
    CHECK(registry.FindType("ScriptComponent") != nullptr);
    CHECK(registry.IsFrozen());
}

TEST_CASE("ScriptComponent drives fake backend lifecycle through World tick", "[Script]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("ScriptActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    actor.SetDebugLabel("BeforeScript");
    Ant::Scene::StaticMeshComponent& mesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&mesh);

    auto backend = Ant::MakeShared<RecordingScriptBackend>();
    Ant::Script::ScriptComponent& script = actor.AddComponent<Ant::Script::ScriptComponent>();
    script.SetScriptName("TestScript");
    script.SetBackend(backend);

    CHECK(backend->m_LastRegistry == &registry);
    REQUIRE(backend->m_Events.size() == 2);
    CHECK(backend->m_Events[0] == "Create:TestScript");
    CHECK(backend->m_Events[1] == "Label:BeforeScript");

    world.BeginPlay();
    CHECK(actor.GetDebugLabel() == "ScriptRenamed");

    const std::uint64_t materialRevisionBefore = mesh.GetMaterialRevision();
    world.Tick(0.016);
    CHECK(mesh.GetMaterialRevision() == materialRevisionBefore + 1);
    CHECK(mesh.GetMaterialBaseColor().R() == Catch::Approx(0.9f));

    world.EndPlay();
    REQUIRE(backend->m_Events.size() >= 5);
    CHECK(backend->m_Events[2] == "BeginPlay");
    CHECK(backend->m_Events[3] == "Tick:16");
    CHECK(backend->m_Events[4] == "EndPlay");

    REQUIRE(world.DestroyActor(actorHandle));
    world.EndFrame();
    CHECK(backend->m_Events.back() == "Destroy");
}

TEST_CASE("ScriptContext resolves plain SceneComponent targets through reflected component names", "[Script][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("SceneComponentActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    actor.SetRootComponent(&root);
    Ant::Script::ScriptComponent& script = actor.AddComponent<Ant::Script::ScriptComponent>();

    Ant::Script::ScriptDiagnostics diagnostics;
    Ant::Script::ScriptContext context("SceneComponentScript", script, registry, diagnostics);
    CHECK(&context.GetTypeRegistry() == &registry);

    const Ant::Math::Transform transform(
        Ant::Math::Vector3(3.0, 4.0, 5.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 1.0, 1.0));
    const Ant::Script::ScriptPropertyResult writeResult = context.WriteProperty(
        "SceneComponent.RelativeTransform",
        Ant::Reflection::PropertyValue::FromTransform(transform));
    REQUIRE(writeResult.m_bSuccess);

    const Ant::Script::ScriptPropertyResult readResult =
        context.ReadProperty("SceneComponent.RelativeTransform");
    REQUIRE(readResult.m_bSuccess);
    CHECK(root.GetRelativeTransform().GetLocation().X() == Catch::Approx(3.0));
    CHECK(readResult.m_Value.AsTransform().GetLocation().Z() == Catch::Approx(5.0));
}

TEST_CASE("ScriptContext only exposes script-visible properties", "[Script][Reflection]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Asset::RegisterAssetReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("ScriptActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::StaticMeshComponent& mesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Script::ScriptComponent& script = actor.AddComponent<Ant::Script::ScriptComponent>();

    Ant::Script::ScriptDiagnostics diagnostics;
    Ant::Script::ScriptContext context("ScriptVisibility", script, registry, diagnostics);

    const Ant::Script::ScriptPropertyResult materialWrite = context.WriteProperty(
        "StaticMeshComponent.Material",
        Ant::Reflection::PropertyValue::FromAssetReference("asset://Materials/Hidden.antmat"));
    CHECK_FALSE(materialWrite.m_bSuccess);
    CHECK(mesh.GetMaterialReference().GetPath().empty());

    const Ant::Script::ScriptPropertyResult colorWrite = context.WriteProperty(
        "StaticMeshComponent.MaterialBaseColor",
        Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.2f, 0.3f, 0.4f, 1.0f)));
    REQUIRE(colorWrite.m_bSuccess);
    CHECK(mesh.GetMaterialBaseColor().B() == Catch::Approx(0.4f));
}

TEST_CASE("ScriptComponent reports missing backend and honors disabled components", "[Script]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("ScriptActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Script::ScriptComponent& missingBackendScript = actor.AddComponent<Ant::Script::ScriptComponent>();
    missingBackendScript.SetScriptName("MissingBackend");
    missingBackendScript.SetRegistry(&registry);

    world.BeginPlay();
    REQUIRE(missingBackendScript.GetDiagnostics().HasErrors());
    CHECK(missingBackendScript.GetDiagnostics().GetRecords()[0].m_Message.find("backend") != std::string::npos);

    auto backend = Ant::MakeShared<RecordingScriptBackend>();
    Ant::Script::ScriptComponent& disabledScript = actor.AddComponent<Ant::Script::ScriptComponent>();
    disabledScript.SetScriptName("Disabled");
    disabledScript.SetRegistry(&registry);
    disabledScript.SetBackend(backend);
    disabledScript.SetActive(false);

    world.Tick(0.033);
    CHECK(backend->m_Events == std::vector<std::string>{ "Create:Disabled", "Label:ScriptActor" });
}
