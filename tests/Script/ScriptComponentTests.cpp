#include "ScriptBackend.h"
#include "ScriptComponent.h"
#include "ScriptContext.h"
#include "ScriptProgram.h"
#include "ScriptReflection.h"

#include "AssetReflection.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"
#include "TypeInfo.h"

#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"
#include "WorldMutationBatch.h"
#include "TestSupport/ScriptComponentTestAccess.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <bit>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{
    class ScriptTestActor final : public Ant::Scene::Actor
    {
    public:
        explicit ScriptTestActor(std::string name)
            : Actor(std::move(name))
        {
        }
    };

    Ant::UniquePtr<Ant::Scene::Actor> MakeScriptTestActor(std::string name)
    {
        return Ant::MakeUnique<ScriptTestActor>(std::move(name));
    }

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

    struct SerializedInstruction
    {
        std::uint8_t m_Header;
        std::array<float, 3> m_Operand;
    };

    std::string MakeBytecode(std::uint8_t version, std::initializer_list<SerializedInstruction> instructions)
    {
        std::string bytes = "ANTBC";
        bytes.push_back(static_cast<char>(version));
        for (const auto& instruction : instructions)
        {
            bytes.push_back(static_cast<char>(instruction.m_Header));
            for (const float value : instruction.m_Operand)
            {
                const auto raw = std::bit_cast<std::uint32_t>(value);
                for (unsigned int byte = 0; byte < 4; ++byte)
                {
                    bytes.push_back(static_cast<char>((raw >> (byte * 8)) & 0xff));
                }
            }
        }
        return bytes;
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

TEST_CASE(
    "ScriptComponent detached factory exposes canonical deterministic defaults",
    "[Script][Scene][Authoring][Snapshot][Task3F][Factory]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    CHECK(Ant::Scene::FindSceneComponentTypeDescriptor(
        registry,
        "ScriptComponent") == nullptr);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "ScriptComponent") == nullptr);
    REQUIRE(registry.Freeze().m_bSuccess);

    const Ant::Scene::SceneComponentTypeDescriptor* const descriptor =
        Ant::Scene::FindSceneComponentTypeDescriptor(
            registry,
            "ScriptComponent");
    REQUIRE(descriptor != nullptr);
    CHECK(descriptor->GetTypeId()
        == Ant::Reflection::TypeId::For<Ant::Script::ScriptComponent>());

    Ant::UniquePtr<Ant::Scene::ActorComponent> first =
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "ScriptComponent");
    Ant::UniquePtr<Ant::Scene::ActorComponent> second =
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "ScriptComponent");
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    const auto* const firstScript =
        dynamic_cast<const Ant::Script::ScriptComponent*>(first.Get());
    const auto* const secondScript =
        dynamic_cast<const Ant::Script::ScriptComponent*>(second.Get());
    REQUIRE(firstScript != nullptr);
    REQUIRE(secondScript != nullptr);
    CHECK(firstScript->GetOwner() == nullptr);
    CHECK(secondScript->GetOwner() == nullptr);
    CHECK_FALSE(firstScript->GetHandle().IsValid());
    CHECK_FALSE(secondScript->GetHandle().IsValid());
    CHECK(Ant::Script::ScriptComponentTestAccess::
        IsCanonicalDetachedState(*firstScript));
    CHECK(Ant::Script::ScriptComponentTestAccess::
        IsCanonicalDetachedState(*secondScript));

    const Ant::Reflection::TypeInfo* const reflected =
        registry.FindType("ScriptComponent");
    REQUIRE(reflected != nullptr);
    const Ant::Reflection::PropertyInfo* const scriptName =
        reflected->FindProperty("ScriptName");
    REQUIRE(scriptName != nullptr);
    CHECK(scriptName->HasFlag(
        Ant::Reflection::PropertyFlags::Serializable));
    const Ant::Reflection::PropertyAccessResult firstValue =
        scriptName->GetValue(firstScript);
    const Ant::Reflection::PropertyAccessResult secondValue =
        scriptName->GetValue(secondScript);
    REQUIRE(firstValue.m_bSuccess);
    REQUIRE(secondValue.m_bSuccess);
    CHECK(firstValue.m_Value.GetType()
        == Ant::Reflection::PropertyValueType::String);
    CHECK(secondValue.m_Value.GetType()
        == Ant::Reflection::PropertyValueType::String);
    CHECK(firstValue.m_Value.IsSemanticallyEqual(secondValue.m_Value));
    CHECK(firstScript->GetScriptName().empty());
    CHECK(secondScript->GetScriptName().empty());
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

TEST_CASE("Script backends follow registration, replacement and late activation", "[Script][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    const auto handle = world.SpawnActor("Owner");
    auto& actor = RequireActor(world, handle);
    actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    auto first = Ant::MakeShared<RecordingScriptBackend>();
    auto second = Ant::MakeShared<RecordingScriptBackend>();
    auto component = Ant::MakeUnique<Ant::Script::ScriptComponent>();
    auto* script = component.Get();
    script->SetScriptName("Test");
    script->SetBackend(first);
    CHECK(first->m_Events.empty());
    REQUIRE(actor.AddComponent(std::move(component)) == script);
    CHECK_FALSE(script->GetDiagnostics().HasErrors());
    CHECK(first->m_Events == std::vector<std::string>{"Create:Test", "Label:Owner"});

    world.BeginPlay();
    world.Tick(0.016);
    script->SetBackend(second);
    CHECK(first->m_Events == std::vector<std::string>{
        "Create:Test", "Label:Owner", "BeginPlay", "Tick:16", "EndPlay", "Destroy"});
    script->SetActive(false);
    world.Tick(0.016);
    CHECK(second->m_Events == std::vector<std::string>{"Create:Test", "Label:ScriptRenamed"});

    script->SetActive(true);
    script->SetBackend(second);
    world.Tick(0.016);
    script->SetBackend(nullptr);
    world.Tick(0.016);
    world.EndPlay();
    REQUIRE(world.DestroyActor(handle));
    world.EndFrame();
    CHECK(second->m_Events == std::vector<std::string>{
        "Create:Test", "Label:ScriptRenamed", "BeginPlay", "Tick:16", "EndPlay", "Destroy"});
}

TEST_CASE("Bytecode script movement and rotation use simulated time across frame rates", "[Script][Bytecode][Lifecycle]")
{
    using Ant::Math::Vector3;
    using namespace Ant::Script;
    auto parsed = DecodeScriptProgram(MakeBytecode(2, {
        { 0x02, { 1.0f, 2.0f, 3.0f } },  // BeginPlay SetRootPosition
        { 0x13, { 3.5f, -2.0f, 0.5f } }, // Tick MoveRootPerSecond
        { 0x14, { 0.0f, 0.0f, 45.0f } }, // Tick RotateRootPerSecond
        { 0x21, { 0.0f, 0.0f, 1.0f } },  // EndPlay TranslateRoot
    }));
    REQUIRE(parsed.HasValue());
    auto program = Ant::MakeShared<ScriptProgram>(std::move(parsed.GetValue()));

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    const auto simulate = [&](int ticksPerSecond)
    {
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        auto& actor = RequireActor(world, world.SpawnActor("Timed movement"));
        auto& root = actor.AddComponent<Ant::Scene::SceneComponent>();
        actor.SetRootComponent(&root);

        auto& script = actor.AddComponent<ScriptComponent>();
        auto backend = Ant::MakeShared<BytecodeScriptBackend>(program);
        script.SetBackend(backend);

        world.BeginPlay();
        CHECK(root.GetRelativeTransform().GetPosition().Equals(Vector3(1.0, 2.0, 3.0), 0.0));
        const int tickCount = ticksPerSecond * 2;
        for (int frame = 0; frame < tickCount; ++frame)
        {
            world.Tick(1.0 / ticksPerSecond);
        }
        world.EndPlay();

        CHECK_FALSE(script.GetDiagnostics().HasErrors());
        const auto& summary = backend->GetSummary();
        CHECK(summary.m_Translations[0] == 1);
        CHECK(summary.m_Translations[1] == static_cast<std::uint64_t>(tickCount));
        CHECK(summary.m_Translations[2] == 1);
        CHECK(summary.m_Rotations[0] == 0);
        CHECK(summary.m_Rotations[1] == static_cast<std::uint64_t>(tickCount));
        CHECK(summary.m_Rotations[2] == 0);
        return root.GetRelativeTransform();
    };

    const auto slower = simulate(30);
    const auto faster = simulate(120);
    const Ant::Math::Rotator expectedYaw(0.0, 90.0, 0.0);
    CHECK(slower.GetPosition().Equals(Vector3(8.0, -2.0, 5.0), 1.0e-10));
    CHECK(slower.GetRotation().Equals(expectedYaw.Quaternion(), 1.0e-10));
    CHECK(faster.Equals(slower, 1.0e-10));
}

TEST_CASE("Bytecode validates the opcode, lifecycle event and format version", "[Script][Bytecode]")
{
    using namespace Ant::Script;
    const auto legacy = DecodeScriptProgram(MakeBytecode(1, { { 0x11, { 1.0f, 2.0f, 3.0f } } }));
    REQUIRE(legacy.HasValue());
    REQUIRE(legacy.GetValue().m_Instructions.size() == 1);
    CHECK(legacy.GetValue().m_Instructions.front().m_Event == ScriptEvent::Tick);
    CHECK(legacy.GetValue().m_Instructions.front().m_Opcode == ScriptOpcode::TranslateRoot);

    const auto reject = [](std::uint8_t version, std::uint8_t header, std::string_view diagnostic)
    {
        const auto failure = DecodeScriptProgram(MakeBytecode(version, { { header, { 1.0f, 2.0f, 3.0f } } }));
        REQUIRE_FALSE(failure.HasValue());
        CHECK(failure.GetError().find(diagnostic) != std::string::npos);
    };
    reject(2, 0x1f, "unknown script opcode");
    reject(2, 0x31, "invalid script event"); // Undefined event ID.
    reject(2, 0x03, "invalid script event"); // Per-second binding during BeginPlay.
    reject(2, 0x23, "invalid script event"); // Per-second binding during EndPlay.
    reject(2, 0x04, "invalid script event"); // Rotation binding during BeginPlay.
    reject(1, 0x13, "unknown script opcode"); // Binding was introduced in bytecode v2.
    reject(3, 0x11, "unsupported script bytecode version");
}

TEST_CASE("Bytecode rejects nonfinite frame times before mutating the root", "[Script][Bytecode][Lifecycle]")
{
    using namespace Ant::Script;
    auto parsed = DecodeScriptProgram(MakeBytecode(2, { { 0x13, { 1.0f, 0.0f, 0.0f } } }));
    REQUIRE(parsed.HasValue());

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(RegisterRuntimeReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    auto& actor = RequireActor(world, world.SpawnActor("Invalid frame time"));
    auto& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    actor.SetRootComponent(&root);
    auto& script = actor.AddComponent<ScriptComponent>();
    auto backend = Ant::MakeShared<BytecodeScriptBackend>(
        Ant::MakeShared<ScriptProgram>(std::move(parsed.GetValue())));
    script.SetBackend(backend);

    world.BeginPlay();
    world.Tick(std::numeric_limits<double>::infinity());
    world.Tick(std::numeric_limits<double>::quiet_NaN());
    world.Tick(-1.0);
    world.EndPlay();

    const auto& diagnostics = script.GetDiagnostics().GetRecords();
    REQUIRE(diagnostics.size() == 3);
    CHECK(diagnostics.front().m_Message.find("deltaSeconds") != std::string::npos);
    CHECK(backend->GetSummary().m_Translations[1] == 0);
    CHECK(root.GetRelativeTransform().GetPosition().IsZero(0.0));
}

TEST_CASE(
    "Task4B stages ScriptName through the sealed component prepared branch",
    "[Script][Scene][Authoring][MutationBatch][Task4B][PropertyStage]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Script::RegisterRuntimeReflection(registry).m_bSuccess);
    Ant::Reflection::TypeInfo actorType(
        Ant::Reflection::TypeId::For<ScriptTestActor>(),
        "ScriptTestActor",
        "Tests",
        sizeof(ScriptTestActor));
    actorType.SetBaseType(
        Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
        "Actor");
    actorType.SetConstructible(true);
    REQUIRE(registry.RegisterType(std::move(actorType)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<ScriptTestActor>(
        "ScriptTestActor",
        &MakeScriptTestActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto actor = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "ScriptTestActor",
        .m_AuthoredName = "script-owner",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(actor.HasValue());
    auto component = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = actor.GetValue(),
            .m_ReflectedTypeName = "ScriptComponent",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(component.HasValue());
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "ScriptComponent",
        "ScriptName");
    REQUIRE(identity.has_value());

    const auto staged = batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = component.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "Scripts/Prepared"),
        });

    REQUIRE(staged.HasValue());
    const auto* candidate = dynamic_cast<const Ant::Script::ScriptComponent*>(
        batch.ResolveComponent(component.GetValue()));
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetScriptName() == "Scripts/Prepared");
    batch.Abort();
}

TEST_CASE(
    "ScriptName follows serialized authored revision and no-op policy",
    "[Script][Reflection][Task4][AuthoredRevision]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Script revision");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Script::ScriptComponent& script =
        actor.AddComponent<Ant::Script::ScriptComponent>();

    const std::uint64_t before = world.GetMutationRevision();
    script.SetScriptName("Gameplay.Authored");
    CHECK(script.GetScriptName() == "Gameplay.Authored");
    CHECK(world.GetMutationRevision() == before + 1);

    const std::uint64_t afterChange = world.GetMutationRevision();
    script.SetScriptName("Gameplay.Authored");
    CHECK(world.GetMutationRevision() == afterChange);

    Ant::Script::ScriptComponent detached;
    detached.SetScriptName("Detached.Script");
    CHECK(detached.GetScriptName() == "Detached.Script");
    CHECK(world.GetMutationRevision() == afterChange);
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

    const auto before = world.GetMutationRevision();
    const auto badCall = context.InvokeFunction("StaticMeshComponent.SetMaterialBaseColor",
        {Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(
            std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 1.0f))});
    CHECK_FALSE(badCall.m_bSuccess);
    CHECK(mesh.GetMaterialBaseColor().R() == Catch::Approx(0.2f));
    CHECK(world.GetMutationRevision() == before);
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
