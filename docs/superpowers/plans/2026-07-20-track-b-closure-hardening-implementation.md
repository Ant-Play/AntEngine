# M9 Track B Closure Hardening Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the remaining Task 8, Task 11, and Task 15 acceptance gaps with ordered scene publication, one frozen Asset/Scene/Script registry per process, and real negative Editor/Sandbox smoke proof.

**Architecture:** Scene loading builds a lifecycle-deferred staging World, prepares every allocation before committing, retires the old World before activating the new World, and reports rejection separately from post-commit lifecycle warnings. Scene owns a public, atomic component-reflection extension for factory and reverse-type registration; Script uses it and provides the shared runtime composition entry point consumed by Editor and Sandbox. Smoke-only CLI parsing maps a selected renderer stage to the existing frame-stage hook, while a CMake verifier checks the real process exit/result contract.

**Tech Stack:** C++20, CMake 3.26+, Catch2 3.4.0, Visual Studio 2026 multi-config presets, D3D12 RHI, Null RHI.

## Global Constraints

- Work only in `G:\AntEngine\.worktrees\m9-foundation-closure` on `codex/m9-foundation-closure`.
- Keep the existing `SceneSerializer::LoadWorld` overloads; M11 stable authored IDs, hierarchy, migration, atomic file save, and Prefab behavior remain deferred.
- `m_bPublished == false` always means the destination World is unchanged; post-commit lifecycle exceptions are Warnings and never Errors.
- Normal publication order is exactly `old EndPlay -> old Unregister -> storage handoff -> new Register -> new BeginPlay` with no staging lifecycle callbacks.
- Each process owns one `TypeRegistry`, registers Asset/Scene/Script before `Freeze()`, and passes non-owning references to consumers; do not add a global TypeRegistry.
- Component factories are non-capturing function pointers and the component catalog stores no TypeRegistry, World, or component pointers.
- `--smoke-fail-stage` is valid only with `--smoke-render`; non-smoke behavior and all positive smoke counters remain unchanged.
- Use `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` and the `windows-vs2026` / `windows-vs2026-debug` presets.

---

## File Structure

**Create:**

- `engine/Runtime/Scene/Public/SceneLifecycle.h` — lifecycle mode, stage warning records, and bounded warning collection shared by Actor/Level/World.
- `engine/Runtime/Scene/Private/SceneLifecycle.cpp` — allocation-before-commit warning reservation and no-throw warning recording.
- `engine/Runtime/Script/Public/ScriptReflection.h` — Script registration and whole-runtime reflection composition declarations.
- `engine/Runtime/Script/Private/ScriptReflection.cpp` — ScriptComponent metadata plus Asset/Scene/Script composition.
- `cmake/VerifyRenderSmokeFailure.cmake` — authoritative negative process verifier.

**Modify:**

- `engine/Runtime/Scene/Public/SceneReflection.h`, `engine/Runtime/Scene/Private/SceneReflection.cpp` — atomic component descriptor registration, factory lookup, and dynamic-type reverse lookup.
- `engine/Runtime/Scene/Public/{ActorComponent,Actor,Level,World}.h` and `engine/Runtime/Scene/Private/{ActorComponent,Actor,Level,World}.cpp` — deferred staging, exception-contained lifecycle dispatch, ordered replacement, and registry binding.
- `engine/Runtime/Scene/CMakeLists.txt` — publish `SceneLifecycle.h`.
- `engine/Runtime/Serialization/Public/{SerializationDiagnostics,SerializationResult}.h` and `engine/Runtime/Serialization/Private/SceneSerializer.cpp` — Warning helper, publication state, deferred staging, replacement diagnostics, and explicit unknown-component errors.
- `engine/Runtime/Script/{CMakeLists.txt,Public/ScriptComponent.h,Private/ScriptComponent.cpp}` — compile reflection support and resolve registry through the owning World.
- `engine/Editor/AntEditor/{CMakeLists.txt,Private/EditorContext.cpp}` — shared runtime composition, World binding, and publication-aware scene callers.
- `programs/AntEditor/{CMakeLists.txt,src/AntEditorRunMode.h,src/AntEditorListener.h,src/Main.cpp}` — Script link plus validated smoke failure selection and injection.
- `programs/Sandbox/{CMakeLists.txt,src/SandboxRunMode.h,src/SandboxAssetImporter.h,src/Main.cpp}` — same composition, binding, publication semantics, and smoke injection.
- `engine/Runtime/Renderer/Public/FirstLightRenderer.h`, `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp` — public stage token/name conversion used by both programs.
- `tests/{CMakeLists.txt,Scene/SceneReflectionTests.cpp,Scene/SceneLifecycleTests.cpp,Serialization/SceneSerializationTests.cpp,Script/ScriptComponentTests.cpp,Editor/EditorCoreTests.cpp,Editor/AntEditorRunModeTests.cpp,Sandbox/SandboxModeTests.cpp,Renderer/FirstLightRendererTests.cpp}` — focused RED/GREEN and integration proof.
- `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md` — final verified status/evidence only after every gate passes.

---

### Task 1: Make Component Reflection Extensible And Atomic

**Files:**

- Modify: `engine/Runtime/Scene/Public/SceneReflection.h`
- Modify: `engine/Runtime/Scene/Private/SceneReflection.cpp`
- Test: `tests/Scene/SceneReflectionTests.cpp`

**Interfaces:**

- Produces: `SceneComponentFactory`, `SceneComponentReflectionDescriptor`, and `RegisterSceneComponentReflection(TypeRegistry&, descriptor)`.
- Produces: exact dynamic-type lookup in `GetComponentReflectionTypeName` and existing `CreateComponentByTypeName` backed by the same catalog.
- Consumed by: Tasks 3 and 4 for hostile lifecycle types and ScriptComponent reflection.

- [ ] **Step 1: Write failing public-extension tests**

Add a test component, two non-capturing factories, and cases proving factory/reverse lookup, exact reuse in a fresh TypeRegistry, conflict rejection, registry failure rollback, and no silent fallback:

```cpp
namespace
{
    class RegisteredTestComponent final : public Ant::Scene::ActorComponent {};
    class ConflictingTestComponent final : public Ant::Scene::ActorComponent {};

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeRegisteredTestComponent()
    {
        return Ant::MakeUnique<RegisteredTestComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeConflictingTestComponent()
    {
        return Ant::MakeUnique<ConflictingTestComponent>();
    }

    Ant::Reflection::TypeInfo MakeTestComponentType(
        Ant::Reflection::TypeId id,
        std::string name)
    {
        Ant::Reflection::TypeInfo type(id, std::move(name), "Test", sizeof(RegisteredTestComponent));
        type.SetBaseType(Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>(), "ActorComponent");
        type.SetConstructible(true);
        return type;
    }
}

TEST_CASE("Scene component reflection registration is atomic and reversible by runtime type",
    "[Scene][Reflection][Registration]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        { MakeTestComponentType(Ant::Reflection::TypeId::For<RegisteredTestComponent>(), "RegisteredTestComponent"),
          std::type_index(typeid(RegisteredTestComponent)),
          &MakeRegisteredTestComponent }).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::ActorComponent> created =
        Ant::Scene::CreateComponentByTypeName(registry, "RegisteredTestComponent");
    REQUIRE(dynamic_cast<RegisteredTestComponent*>(created.get()) != nullptr);
    CHECK(Ant::Scene::GetComponentReflectionTypeName(*created) == "RegisteredTestComponent");

    Ant::Reflection::TypeRegistry freshRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(freshRegistry).m_bSuccess);
    CHECK(Ant::Scene::RegisterSceneComponentReflection(
        freshRegistry,
        { MakeTestComponentType(Ant::Reflection::TypeId::For<RegisteredTestComponent>(), "RegisteredTestComponent"),
          std::type_index(typeid(RegisteredTestComponent)),
          &MakeRegisteredTestComponent }).m_bSuccess);

    const Ant::Reflection::RegistrationResult conflict =
        Ant::Scene::RegisterSceneComponentReflection(
            freshRegistry,
            { MakeTestComponentType(Ant::Reflection::TypeId::For<ConflictingTestComponent>(), "RegisteredTestComponent"),
              std::type_index(typeid(ConflictingTestComponent)),
              &MakeConflictingTestComponent });
    CHECK_FALSE(conflict.m_bSuccess);

    ConflictingTestComponent unregistered;
    CHECK(Ant::Scene::GetComponentReflectionTypeName(unregistered).empty());

    Ant::Reflection::TypeInfo invalidType(
        Ant::Reflection::TypeId{},
        "FailedCatalogComponent",
        "Test",
        sizeof(ConflictingTestComponent));
    invalidType.SetConstructible(true);
    const Ant::Reflection::RegistrationResult failedRegistration =
        Ant::Scene::RegisterSceneComponentReflection(
            freshRegistry,
            { std::move(invalidType),
              std::type_index(typeid(ConflictingTestComponent)),
              &MakeConflictingTestComponent });
    CHECK_FALSE(failedRegistration.m_bSuccess);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        freshRegistry, "FailedCatalogComponent") == nullptr);
    CHECK(Ant::Scene::GetComponentReflectionTypeName(unregistered).empty());
}
```

- [ ] **Step 2: Run the focused test and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSceneTests
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][Reflection][Registration]'
```

Expected: compile failure because `SceneComponentReflectionDescriptor` and `RegisterSceneComponentReflection` do not exist.

- [ ] **Step 3: Implement the public descriptor and atomic catalog**

Expose this API in `SceneReflection.h`:

```cpp
using SceneComponentFactory = Ant::UniquePtr<ActorComponent> (*)();

struct SceneComponentReflectionDescriptor
{
    Ant::Reflection::TypeInfo m_TypeInfo;
    std::type_index m_RuntimeType;
    SceneComponentFactory m_Factory = nullptr;
};

[[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneComponentReflection(
    Ant::Reflection::TypeRegistry& registry,
    SceneComponentReflectionDescriptor descriptor);
```

In `SceneReflection.cpp`, replace the private `std::function` factory map and hard-coded cast chain with two catalog indexes:

```cpp
struct ComponentCatalogEntry
{
    std::type_index m_RuntimeType;
    SceneComponentFactory m_Factory = nullptr;
};

std::map<std::string, ComponentCatalogEntry>& ComponentCatalogByName();
std::map<std::type_index, std::string>& ComponentCatalogByRuntimeType();
```

Preflight both indexes, reuse identical catalog entries across fresh registries, reject conflicts, stage new catalog entries before `TypeRegistry::RegisterType`, and erase only newly staged entries when registration fails. Convert built-in ActorComponent/SceneComponent/StaticMeshComponent/CameraComponent/DirectionalLightComponent registration to this API. `GetComponentReflectionTypeName` returns an empty string for an unknown exact dynamic type.

- [ ] **Step 4: Run Scene reflection tests and confirm GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSceneTests
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][Reflection]'
```

Expected: all Scene reflection tests pass.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Scene/Public/SceneReflection.h engine/Runtime/Scene/Private/SceneReflection.cpp tests/Scene/SceneReflectionTests.cpp
git commit -m "refactor: expose scene component reflection registration"
```

---

### Task 2: Publish Worlds With Deferred, Ordered Lifecycle

**Files:**

- Create: `engine/Runtime/Scene/Public/SceneLifecycle.h`
- Create: `engine/Runtime/Scene/Private/SceneLifecycle.cpp`
- Modify: `engine/Runtime/Scene/CMakeLists.txt`
- Modify: `engine/Runtime/Scene/Public/ActorComponent.h`
- Modify: `engine/Runtime/Scene/Private/ActorComponent.cpp`
- Modify: `engine/Runtime/Scene/Public/Actor.h`
- Modify: `engine/Runtime/Scene/Private/Actor.cpp`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Private/Level.cpp`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Private/World.cpp`
- Test: `tests/Scene/SceneLifecycleTests.cpp`

**Interfaces:**

- Produces: `WorldLifecycleMode::{Immediate,Deferred}`.
- Produces: `SceneLifecycleStage`, `SceneLifecycleWarning`, bounded `SceneLifecycleDiagnostics`.
- Produces: `WorldReplacementResult { m_bPublished, m_HandleRemaps, m_LifecycleDiagnostics, m_ErrorMessage }`.
- Consumed by: Task 3 to populate `SceneLoadResult`.

- [ ] **Step 1: Write failing lifecycle ordering tests**

Add a resource-owner component whose callbacks append exact events and maintain current/peak ownership:

```cpp
struct ResourceLeaseState
{
    std::vector<std::string> m_Events;
    int m_Owners = 0;
    int m_PeakOwners = 0;
};

class ResourceOwningComponent final : public Ant::Scene::ActorComponent
{
public:
    ResourceOwningComponent(ResourceLeaseState& state, std::string prefix)
        : m_State(state), m_Prefix(std::move(prefix)) {}

protected:
    void OnRegister() override
    {
        ++m_State.m_Owners;
        m_State.m_PeakOwners = std::max(m_State.m_PeakOwners, m_State.m_Owners);
        m_State.m_Events.push_back(m_Prefix + " Register");
    }
    void OnUnregister() override
    {
        m_State.m_Events.push_back(m_Prefix + " Unregister");
        --m_State.m_Owners;
    }
    void OnOwnerBeginPlay() override { m_State.m_Events.push_back(m_Prefix + " BeginPlay"); }
    void OnOwnerEndPlay() override { m_State.m_Events.push_back(m_Prefix + " EndPlay"); }

private:
    ResourceLeaseState& m_State;
    std::string m_Prefix;
};

TEST_CASE("World replacement has no lifecycle overlap and deferred staging stays silent",
    "[Scene][World][ReplaceContents][Transactional]")
{
    ResourceLeaseState state;
    Ant::Scene::World destination;
    auto& oldActor = *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<ResourceOwningComponent>(state, "old");
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    auto& newActor = *staging.ResolveActor(staging.SpawnActor("New"));
    newActor.AddComponent<ResourceOwningComponent>(state, "new");
    CHECK(state.m_Events == std::vector<std::string>{ "old Register", "old BeginPlay" });

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));
    REQUIRE(result.m_bPublished);
    CHECK(state.m_Events == std::vector<std::string>{
        "old Register", "old BeginPlay", "old EndPlay", "old Unregister",
        "new Register", "new BeginPlay" });
    CHECK(state.m_PeakOwners == 1);
    CHECK(state.m_Owners == 1);
}
```

Add a throwing cleanup component and assert `ReplaceContents` does not throw, publishes the new World, records a lifecycle warning, and does not invoke the failed cleanup callback twice during retired storage destruction.

- [ ] **Step 2: Run the lifecycle filter and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSceneTests
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][World][ReplaceContents]'
```

Expected: compile failure for the missing lifecycle mode/result, followed by current staging registration counts failing once declarations exist.

- [ ] **Step 3: Add lifecycle types and deferred dispatch**

Create `SceneLifecycle.h` with:

```cpp
enum class WorldLifecycleMode { Immediate, Deferred };
enum class SceneLifecycleStage
{
    ActorBeginPlay,
    ActorEndPlay,
    ComponentRegister,
    ComponentUnregister,
    ComponentBeginPlay,
    ComponentEndPlay,
};

struct SceneLifecycleWarning
{
    SceneLifecycleStage m_Stage;
    ActorHandle m_ActorHandle;
    ComponentHandle m_ComponentHandle;
};

class SceneLifecycleDiagnostics final
{
public:
    void Reserve(std::size_t capacity);
    void Add(SceneLifecycleWarning warning) noexcept;
    const std::vector<SceneLifecycleWarning>& GetWarnings() const noexcept;
    std::size_t GetDroppedWarningCount() const noexcept;
private:
    std::vector<SceneLifecycleWarning> m_Warnings;
    std::size_t m_DroppedWarningCount = 0;
};
```

`World(WorldLifecycleMode mode = Immediate)` exposes `IsLifecycleDeferred()`. `Level::AddActor` and both Actor component-add paths skip registration in a deferred World. Lifecycle loops accept an optional diagnostics sink, catch per callback, and continue. Retirement flags are cleared before callbacks; activation flags are stored only after successful callbacks.

- [ ] **Step 4: Replace mutable publication with prepare/ordered handoff**

Change the World API to:

```cpp
struct WorldReplacementResult
{
    bool m_bPublished = false;
    std::vector<WorldActorHandleRemap> m_HandleRemaps;
    SceneLifecycleDiagnostics m_LifecycleDiagnostics;
    std::string m_ErrorMessage;
};

[[nodiscard]] WorldReplacementResult ReplaceContents(World&& replacement) noexcept;
```

Prepare slot growth, free slots, generations, warning capacity, and handle remaps inside the replacement before touching the destination. On preparation exception, return `m_bPublished=false`. After preparation, perform old EndPlay/unregister, no-throw swap/rebind, new register/BeginPlay, and callback-free retired storage clear in the exact approved order.

- [ ] **Step 5: Run Scene lifecycle tests and confirm GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSceneTests
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene]'
```

Expected: all Scene tests pass; the replacement trace has no duplicate or overlapping registration.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Scene tests/Scene/SceneLifecycleTests.cpp
git commit -m "fix: make world publication lifecycle ordered"
```

---

### Task 3: Make SceneLoad Publication State Unambiguous

**Files:**

- Modify: `engine/Runtime/Serialization/Public/SerializationDiagnostics.h`
- Modify: `engine/Runtime/Serialization/Public/SerializationResult.h`
- Modify: `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Modify: `programs/Sandbox/src/SandboxAssetImporter.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Test: `tests/Serialization/SceneSerializationTests.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`
- Test: `tests/Sandbox/SandboxModeTests.cpp`

**Interfaces:**

- Consumes: `WorldLifecycleMode::Deferred` and `WorldReplacementResult` from Task 2.
- Produces: `SceneLoadResult::m_bPublished` and `SerializationDiagnostics::AddWarning`.

- [ ] **Step 1: Add RED publication-state tests**

Extend every transactional rejection table assertion with:

```cpp
CHECK_FALSE(result.m_bPublished);
CHECK_FALSE(result.m_Remap.ResolveActor(
    Ant::Serialization::SceneObjectId(1)).IsValid());
CheckTransactionalDestinationUnchanged(world, snapshot);
```

Extend valid replacement assertions with:

```cpp
REQUIRE(result.m_bPublished);
CHECK_FALSE(result.m_Diagnostics.HasErrors());
```

Register a constructible test component whose `OnRegister` throws during post-commit activation. Load its scene into a seeded World and assert:

```cpp
REQUIRE_NOTHROW(result = Ant::Serialization::SceneSerializer::LoadWorld(text, world, registry));
REQUIRE(result.m_bPublished);
CHECK_FALSE(result.m_Diagnostics.HasErrors());
REQUIRE_FALSE(result.m_Diagnostics.GetRecords().empty());
CHECK(result.m_Diagnostics.GetRecords().back().m_Severity ==
      Ant::Serialization::SerializationDiagnosticSeverity::Warning);
CHECK(world.GetActorCount() == 1);
```

- [ ] **Step 2: Run transactional tests and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSerializationTests AntEditorTests AntSandboxModeTests
& '.\out\build\windows-vs2026\tests\Debug\AntSerializationTests.exe' '[Serialization][Scene][Transactional]'
```

Expected: compile failure because `m_bPublished` and `AddWarning` do not exist.

- [ ] **Step 3: Implement result and diagnostic semantics**

Add:

```cpp
void SerializationDiagnostics::AddWarning(
    std::string message,
    std::size_t line = 0,
    SceneObjectId objectId = {});

struct SceneLoadResult
{
    bool m_bPublished = false;
    SceneDocument m_Document;
    SceneObjectRemap m_Remap;
    SerializationDiagnostics m_Diagnostics;
};
```

Construct `World stagingWorld(WorldLifecycleMode::Deferred)`, instantiate, call `ReplaceContents`, and only publish remaps when `replacement.m_bPublished` is true. Convert each `SceneLifecycleWarning` and any dropped-warning count to Warning diagnostics. For an empty reverse component type name, emit `unregistered dynamic component type` instead of a blank/fallback type.

- [ ] **Step 4: Update all application callers to branch on publication**

For every `SceneLoadResult`, replace publication decisions based solely on diagnostics with:

```cpp
if (!loadResult.m_bPublished)
{
    return failure;
}
```

In `EditorContext::LoadSceneAsset`, do not clear `m_World` after a rejected load. Remove the pre-publication `ClearWorld(m_World)` and let `LoadWorld` replace the existing World atomically. Keep later asset-resolution rollback scoped to a World that was actually published.

- [ ] **Step 5: Run focused consumers and confirm GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSerializationTests AntEditorTests AntSandboxModeTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntSerializationTests|AntEditorTests|AntSandboxModeTests' --output-on-failure
```

Expected: all three test executables pass.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Serialization engine/Editor/AntEditor/Private/EditorContext.cpp programs/Sandbox/src tests/Serialization tests/Editor tests/Sandbox
git commit -m "fix: make scene publication state explicit"
```

---

### Task 4: Compose And Bind One Frozen Asset/Scene/Script Registry

**Files:**

- Create: `engine/Runtime/Script/Public/ScriptReflection.h`
- Create: `engine/Runtime/Script/Private/ScriptReflection.cpp`
- Modify: `engine/Runtime/Script/CMakeLists.txt`
- Modify: `engine/Runtime/Script/Private/ScriptComponent.cpp`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Private/World.cpp`
- Modify: `engine/Editor/AntEditor/CMakeLists.txt`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Script/ScriptComponentTests.cpp`
- Test: `tests/Serialization/SceneSerializationTests.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

**Interfaces:**

- Consumes: `RegisterSceneComponentReflection` from Task 1.
- Produces: `RegisterScriptReflection(TypeRegistry&)` and `RegisterRuntimeReflection(TypeRegistry&)`.
- Produces: `World::SetTypeRegistry` / `World::GetTypeRegistry` non-owning binding.

- [ ] **Step 1: Add RED composition and ScriptComponent round-trip tests**

Add Script tests:

```cpp
TEST_CASE("Runtime reflection composition freezes Asset Scene and Script together",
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
```

Change the backend recorder to store `&context.GetTypeRegistry()`. Bind a registry to World, omit `ScriptComponent::SetRegistry`, and assert the backend sees the exact same address. Add a Serialization round trip with `ScriptComponent ScriptName="Gameplay.Test"` and prove the loaded component type/name.

- [ ] **Step 2: Run Script/Serialization/Editor tests and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntScriptTests AntSerializationTests AntEditorTests
```

Expected: compile failure because Script reflection registration and World registry binding do not exist.

- [ ] **Step 3: Implement Script reflection and shared composition**

Declare:

```cpp
[[nodiscard]] Ant::Reflection::RegistrationResult RegisterScriptReflection(
    Ant::Reflection::TypeRegistry& registry);
[[nodiscard]] Ant::Reflection::RegistrationResult RegisterRuntimeReflection(
    Ant::Reflection::TypeRegistry& registry);
```

Register `ScriptComponent` as a constructible ActorComponent-derived type with serializable/editable `ScriptName`, using `RegisterSceneComponentReflection` and a non-capturing factory. `RegisterRuntimeReflection` sequentially calls Asset, Scene, and Script registration but leaves `Freeze()` to the application owner.

- [ ] **Step 4: Bind Worlds and Script contexts to the process registry**

Add:

```cpp
void World::SetTypeRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
const Ant::Reflection::TypeRegistry* World::GetTypeRegistry() const noexcept;
```

`ScriptComponent::CreateContext` resolves the explicit unit-test override first, then `GetOwner()->GetWorld()->GetTypeRegistry()`. `SceneSerializer` binds the caller registry to its deferred staging World. EditorContext and Sandbox bind their composed member registry to their member World after construction.

- [ ] **Step 5: Replace both executable composition copies and link AntScript**

Editor and Sandbox registry factories become:

```cpp
Ant::Reflection::TypeRegistry registry;
Ant::Reflection::RegistrationResult registration =
    Ant::Script::RegisterRuntimeReflection(registry);
if (registration.m_bSuccess)
{
    registration = registry.Freeze();
}
```

Add `Ant::Script` to AntEditorCore, AntEditor, AntSandbox, AntSerializationTests, and any focused test target that directly includes Script reflection.

- [ ] **Step 6: Run focused tests and confirm GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntScriptTests AntSerializationTests AntEditorTests AntSandboxModeTests AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntScriptTests|AntSerializationTests|AntEditorTests|AntSandboxModeTests' --output-on-failure
```

Expected: focused tests pass and both applications link successfully.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Script engine/Runtime/Scene engine/Editor/AntEditor programs/AntEditor programs/Sandbox tests
git commit -m "fix: compose one frozen runtime reflection registry"
```

---

### Task 5: Wire Smoke-Only Renderer Stage Failure Selection

**Files:**

- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `programs/AntEditor/src/AntEditorRunMode.h`
- Modify: `programs/AntEditor/src/AntEditorListener.h`
- Modify: `programs/AntEditor/src/Main.cpp`
- Modify: `programs/Sandbox/src/SandboxRunMode.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Renderer/FirstLightRendererTests.cpp`
- Test: `tests/Editor/AntEditorRunModeTests.cpp`
- Test: `tests/Sandbox/SandboxModeTests.cpp`

**Interfaces:**

- Produces: `ParseFirstLightFrameStage(std::string_view)` and `GetFirstLightFrameStageToken(stage)`.
- Produces: optional `m_SmokeFailureStage` plus run-mode validation error in both programs.

- [ ] **Step 1: Add RED parser and run-mode tests**

Test all four tokens and invalid/non-smoke use:

```cpp
CHECK(Ant::Render::ParseFirstLightFrameStage("sync-world") ==
      Ant::Render::FirstLightFrameStage::SyncWorld);
CHECK(Ant::Render::ParseFirstLightFrameStage("viewport-allocation") ==
      Ant::Render::FirstLightFrameStage::ViewportAllocation);
CHECK(Ant::Render::ParseFirstLightFrameStage("graph-execution") ==
      Ant::Render::FirstLightFrameStage::GraphExecution);
CHECK(Ant::Render::ParseFirstLightFrameStage("submit") ==
      Ant::Render::FirstLightFrameStage::Submit);
CHECK_FALSE(Ant::Render::ParseFirstLightFrameStage("unknown").has_value());
```

For Editor and Sandbox, parse `--smoke-render --smoke-fail-stage=submit` and require a valid selected stage; parse the stage flag without `--smoke-render` and require a non-empty run-mode error.

- [ ] **Step 2: Run parser tests and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntEditorTests AntSandboxModeTests
```

Expected: compile failure for missing stage-token API and run-mode fields.

- [ ] **Step 3: Implement public stage token conversion and validated CLI parsing**

Add to `FirstLightRenderer.h`:

```cpp
[[nodiscard]] std::optional<FirstLightFrameStage> ParseFirstLightFrameStage(
    std::string_view token) noexcept;
[[nodiscard]] std::string_view GetFirstLightFrameStageToken(
    FirstLightFrameStage stage) noexcept;
```

Both run modes store `std::optional<FirstLightFrameStage> m_SmokeFailureStage` and `std::string m_ErrorMessage`. Only `--smoke-render` accepts `--smoke-fail-stage=<token>`; missing/unknown values set the error. Both `main` functions reject invalid run modes before constructing the listener.

- [ ] **Step 4: Install the existing renderer hook from each listener**

Before `FirstLightRenderer::Init`, add:

```cpp
if (m_RunMode.m_SmokeFailureStage.has_value())
{
    const Ant::Render::FirstLightFrameStage failureStage =
        *m_RunMode.m_SmokeFailureStage;
    rendererDesc.m_FrameStageHook =
        [failureStage](Ant::Render::FirstLightFrameStage stage)
        {
            if (stage != failureStage)
            {
                return Ant::Status::Success();
            }
            return Ant::Status::Failure(
                "injected smoke failure stage=" +
                std::string(Ant::Render::GetFirstLightFrameStageToken(stage)));
        };
}
```

Refactor SandboxListener to retain the complete `SandboxRunMode`, matching AntEditorListener, so CLI state cannot drift across its constructor argument list.

- [ ] **Step 5: Run focused tests and confirm GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntEditorTests AntSandboxModeTests AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntRendererTests|AntEditorTests|AntSandboxModeTests' --output-on-failure
```

Expected: focused tests pass and both real binaries build.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Renderer programs/AntEditor programs/Sandbox tests
git commit -m "test: inject smoke-only renderer stage failures"
```

---

### Task 6: Add Eight Real Negative Process Tests

**Files:**

- Create: `cmake/VerifyRenderSmokeFailure.cmake`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `programs/Sandbox/CMakeLists.txt`

**Interfaces:**

- Consumes: real `AntEditor` / `AntSandbox` CLI from Task 5.
- Produces: eight CTest entries covering four stages per executable.

- [ ] **Step 1: Add the eight tests before the verifier exists**

Inside each program's Windows test block, add:

```cmake
foreach(smoke_failure_stage IN ITEMS
    sync-world
    viewport-allocation
    graph-execution
    submit)
  string(REPLACE "-" "_" smoke_failure_test_suffix "${smoke_failure_stage}")
  add_test(
    NAME AntEditorRenderFailure_${smoke_failure_test_suffix}
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_SMOKE_PROGRAM=AntEditor"
      "-DANT_SMOKE_FAILURE_STAGE=${smoke_failure_stage}"
      -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmokeFailure.cmake"
  )
endforeach()
```

Use `AntSandbox` / `AntSandboxRenderFailure_...` for the Sandbox loop.

- [ ] **Step 2: Configure and confirm RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'Ant(Editor|Sandbox)RenderFailure_' --output-on-failure
```

Expected: all eight tests fail because `VerifyRenderSmokeFailure.cmake` is absent.

- [ ] **Step 3: Implement the negative verifier**

Create a script that executes:

```cmake
foreach(required_variable IN ITEMS
    ANT_SMOKE_EXECUTABLE
    ANT_SMOKE_PROGRAM
    ANT_SMOKE_FAILURE_STAGE)
  if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
    message(FATAL_ERROR "Negative render smoke verifier requires ${required_variable}")
  endif()
endforeach()

execute_process(
  COMMAND "${ANT_SMOKE_EXECUTABLE}"
    --smoke-render
    --rhi=null
    "--smoke-fail-stage=${ANT_SMOKE_FAILURE_STAGE}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE standard_output
  ERROR_VARIABLE standard_error
  TIMEOUT 30
)
string(CONCAT output "${standard_output}" "${standard_error}")

if(NOT "${result}" STREQUAL "12")
  message(FATAL_ERROR "Expected listener tick exit 12, got '${result}'\n${output}")
endif()

set(expected_record
  "SmokeResult program=${ANT_SMOKE_PROGRAM} success=false frames=0 presented=0 draws=0 passes=0")
string(REGEX MATCHALL
  "SmokeResult program=${ANT_SMOKE_PROGRAM}[^\r\n]*"
  smoke_records
  "${output}")
list(LENGTH smoke_records smoke_record_count)
if(NOT smoke_record_count EQUAL 1)
  message(FATAL_ERROR "Expected exactly one failed SmokeResult\n${output}")
endif()
list(GET smoke_records 0 actual_record)
if(NOT "${actual_record}" STREQUAL "${expected_record}")
  message(FATAL_ERROR "Unexpected failed SmokeResult '${actual_record}'\n${output}")
endif()
if(output MATCHES "SmokeResult program=${ANT_SMOKE_PROGRAM} success=true")
  message(FATAL_ERROR "Negative smoke emitted a success record\n${output}")
endif()

string(FIND "${output}"
  "injected smoke failure stage=${ANT_SMOKE_FAILURE_STAGE}"
  injected_failure_position)
if(injected_failure_position EQUAL -1)
  message(FATAL_ERROR "Injected stage diagnostic was not found\n${output}")
endif()

if(ANT_SMOKE_FAILURE_STAGE STREQUAL "sync-world")
  set(renderer_stage_name "SyncWorld")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "viewport-allocation")
  set(renderer_stage_name "viewport allocation")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "graph-execution")
  set(renderer_stage_name "graph execution")
elseif(ANT_SMOKE_FAILURE_STAGE STREQUAL "submit")
  set(renderer_stage_name "submit")
else()
  message(FATAL_ERROR "Unsupported failure stage '${ANT_SMOKE_FAILURE_STAGE}'")
endif()
string(FIND "${output}" "${renderer_stage_name} failed" renderer_failure_position)
if(renderer_failure_position EQUAL -1)
  message(FATAL_ERROR "Renderer stage diagnostic was not found\n${output}")
endif()
```

The script deliberately permits the expected EngineLoop and SmokeResult Error records while rejecting contradictory success output.

- [ ] **Step 4: Build and confirm all eight negative processes GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'Ant(Editor|Sandbox)RenderFailure_' --output-on-failure
```

Expected: `8/8` tests pass.

- [ ] **Step 5: Re-run positive process lanes**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'Ant(Editor|Sandbox)(RenderSmoke|NullRHISmoke)' --output-on-failure
```

Expected: all positive Editor/Sandbox D3D12 and Null RHI render smoke tests pass with unchanged exact counters.

- [ ] **Step 6: Commit**

```powershell
git add cmake/VerifyRenderSmokeFailure.cmake programs/AntEditor/CMakeLists.txt programs/Sandbox/CMakeLists.txt
git commit -m "test: prove real process frame failures"
```

---

### Task 7: Run The Complete Closure Gate And Record Evidence

**Files:**

- Modify: `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md`

**Interfaces:**

- Consumes: all previous tasks.
- Produces: verified Track B completion evidence; no completion wording is allowed before every command passes.

- [ ] **Step 1: Configure and build the entire Debug tree**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: configure and complete Debug build succeed.

- [ ] **Step 2: Run full CTest**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: 100% pass, including the eight new real negative process tests.

- [ ] **Step 3: Run all four real positive smoke commands manually**

Run:

```powershell
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=d3d12 --rhi-validation=required
if ($LASTEXITCODE -ne 0) { throw 'AntEditor D3D12 smoke failed' }
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=null
if ($LASTEXITCODE -ne 0) { throw 'AntEditor NullRHI smoke failed' }
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --rhi=d3d12 --rhi-validation=required
if ($LASTEXITCODE -ne 0) { throw 'AntSandbox D3D12 smoke failed' }
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --rhi=null
if ($LASTEXITCODE -ne 0) { throw 'AntSandbox NullRHI smoke failed' }
```

Expected: each process exits zero and emits exactly one `success=true` SmokeResult with its established counters.

- [ ] **Step 4: Run static hygiene checks**

Run:

```powershell
git diff --check
rg -n "RegisterAssetReflection|RegisterSceneReflection" engine/Editor/AntEditor/Private/EditorContext.cpp programs/Sandbox/src/Main.cpp
rg -n "RegisterRuntimeReflection" engine/Editor/AntEditor/Private/EditorContext.cpp programs/Sandbox/src/Main.cpp
```

Expected: no whitespace errors; application sources use `RegisterRuntimeReflection` and no longer compose Asset/Scene-only registries.

- [ ] **Step 5: Update the design evidence only after all gates pass**

Change the design status to `Implemented and verified`, record the final commit/test count, list the four positive smoke commands, and state that all eight negative stage/process combinations exited with code 12 and one failed SmokeResult.

- [ ] **Step 6: Commit the verified closure record**

```powershell
git add docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md
git commit -m "docs: close Track B completion gates"
```

- [ ] **Step 7: Final repository proof**

Run:

```powershell
git status --short --branch
git log --oneline --decorate -12
```

Expected: clean `codex/m9-foundation-closure` worktree with the implementation and closure commits at HEAD.
