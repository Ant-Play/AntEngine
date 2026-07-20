# Scene Lifecycle Destruction And Failure Hardening Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Prevent lifecycle callbacks from destroying their active Actor/component stack frames and restore observable exceptions on ordinary lifecycle paths while retaining warning-only committed replacement behavior.

**Architecture:** `World` tracks active user lifecycle callback depth and defers physical pending-destroy processing until a safe boundary. Callback dispatch uses the presence of `SceneLifecycleDiagnostics` as an explicit policy: replacement/destructor paths collect and continue, while ordinary calls propagate the original exception.

**Tech Stack:** C++20, CMake 4.3.2, Visual Studio 2026, Catch2 3.4.0, D3D12 RHI, Null RHI.

## Global Constraints

- Work only in `G:\AntEngine\.worktrees\m9-foundation-closure` on `codex/m9-foundation-closure`.
- Do not access the network, download dependencies, push, or create a remote PR.
- Keep `DestroyActor` as an immediate pending-kill request; defer only physical storage removal.
- Never destroy an Actor/component while one of its user lifecycle callbacks is on the stack.
- Ordinary lifecycle calls propagate callback exceptions; committed replacement and destructor paths contain them through `SceneLifecycleDiagnostics`.
- `m_bPublished` never changes back to false after replacement publication commits.
- Use `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` and the `windows-vs2026` presets.
- Sanitize duplicate-case child environment variables for MSBuild with `cmd.exe /d /c 'set ALL_PROXY=& set PATH=& ...'`.
- Use `apply_patch` for file edits and preserve unrelated worktree changes.

---

## File Structure

**Create:**

- No production source files. Extend the existing Scene lifecycle boundary rather than adding a parallel subsystem.

**Modify:**

- `engine/Runtime/Scene/Public/World.h` - callback-scope type, callback depth, deferred-flush state, and internal drain declaration.
- `engine/Runtime/Scene/Private/World.cpp` - guarded public pending-destroy processing and replacement-tail drain.
- `engine/Runtime/Scene/Public/Actor.h` - centralize typed component insertion through the type-erased overload and update conditional-throw signatures.
- `engine/Runtime/Scene/Private/Actor.cpp` - scope Actor callbacks and implement ordinary-versus-collected failure dispatch.
- `engine/Runtime/Scene/Public/ActorComponent.h` - update conditional-throw lifecycle signatures.
- `engine/Runtime/Scene/Private/ActorComponent.cpp` - scope every user component callback and split propagation/collection behavior.
- `engine/Runtime/Scene/Public/Level.h` - allow pending-destroy diagnostics and conditional-throw lifecycle traversal.
- `engine/Runtime/Scene/Private/Level.cpp` - pass diagnostics into shutdown and make destructor teardown contained.
- `tests/Scene/SceneLifecycleTests.cpp` - destruction reentrancy, nested drain, ordinary propagation, replacement warning, and destructor regressions.
- `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md` - append final follow-up evidence after all gates pass.

---

### Task 1: Defer Physical Destruction Across Active Lifecycle Callbacks

**Files:**

- Modify: `tests/Scene/SceneLifecycleTests.cpp`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Private/World.cpp`
- Modify: `engine/Runtime/Scene/Public/Actor.h`
- Modify: `engine/Runtime/Scene/Private/Actor.cpp`
- Modify: `engine/Runtime/Scene/Private/ActorComponent.cpp`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Private/Level.cpp`

**Interfaces:**

- Produces: private `World::LifecycleCallbackScope` used only by friend `Actor` and `ActorComponent`.
- Produces: `World::ProcessPendingDestroyInternal(SceneLifecycleDiagnostics*)`.
- Changes: `Level::ProcessPendingDestroy(SceneLifecycleDiagnostics* diagnostics = nullptr)`.
- Preserves: public `DestroyActor`, `ProcessPendingDestroy`, `EndFrame`, and replacement result interfaces.

- [ ] **Step 1: Add replacement retirement/activation and ordinary callback destruction tests**

Add `DestroyRequestStage`, `DestroyRequestState`, and `DestroyRequestComponent`. The component stores the state by reference, appends `"retirement"` or `"activation"` events according to its stage, and uses only a local state pointer after requesting processing:

```cpp
enum class DestroyRequestStage
{
    Register,
    Unregister,
};

struct DestroyRequestState
{
    std::vector<std::string> m_Events;
    bool m_bDestroyAccepted = false;
};

class DestroyRequestComponent final : public Ant::Scene::ActorComponent
{
public:
    DestroyRequestComponent(DestroyRequestStage stage, DestroyRequestState& state)
        : m_Stage(stage), m_State(state) {}

    ~DestroyRequestComponent() override
    {
        m_State.m_Events.push_back(
            m_Stage == DestroyRequestStage::Register
                ? "activation Destroy"
                : "retirement Destroy");
    }

protected:
    void OnRegister() override
    {
        if (m_Stage == DestroyRequestStage::Register)
        {
            RequestDestroy("activation CallbackBegin", "activation CallbackEnd");
        }
    }

    void OnUnregister() override
    {
        if (m_Stage == DestroyRequestStage::Unregister)
        {
            RequestDestroy("retirement CallbackBegin", "retirement CallbackEnd");
        }
    }

private:
    void RequestDestroy(const char* beginEvent, const char* endEvent)
    {
        DestroyRequestState* state = &m_State;
        Ant::Scene::Actor* owner = GetOwner();
        Ant::Scene::World* world = owner->GetWorld();
        const Ant::Scene::ActorHandle ownerHandle = owner->GetHandle();
        state->m_Events.push_back(beginEvent);
        state->m_bDestroyAccepted = world->DestroyActor(ownerHandle);
        world->ProcessPendingDestroy();
        state->m_Events.push_back(endEvent);
    }

    DestroyRequestStage m_Stage;
    DestroyRequestState& m_State;
};
```

Add these concrete test sections:

```cpp
TEST_CASE(
    "World replacement defers destruction requested by lifecycle callbacks",
    "[Scene][World][ReplaceContents][Transactional][DestroyReentrancy]")
{
    SECTION("retirement unregister")
    {
        DestroyRequestState state;
        Ant::Scene::World destination;
        Ant::Scene::Actor& oldActor =
            *destination.ResolveActor(destination.SpawnActor("Old"));
        oldActor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Unregister, state);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SpawnActor("New");
        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(staging));

        REQUIRE(result.m_bPublished);
        CHECK(state.m_bDestroyAccepted);
        CHECK(state.m_Events == std::vector<std::string>{
            "retirement CallbackBegin",
            "retirement CallbackEnd",
            "retirement Destroy",
        });
        CHECK(destination.GetActorCount() == 1);
    }

    SECTION("activation register")
    {
        DestroyRequestState state;
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor& newActor =
            *staging.ResolveActor(staging.SpawnActor("New"));
        newActor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Register, state);

        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(staging));

        REQUIRE(result.m_bPublished);
        CHECK(state.m_bDestroyAccepted);
        CHECK(state.m_Events == std::vector<std::string>{
            "activation CallbackBegin",
            "activation CallbackEnd",
            "activation Destroy",
        });
        CHECK(destination.GetActorCount() == 0);
    }
}

TEST_CASE(
    "Ordinary component registration defers requested destruction until EndFrame",
    "[Scene][Lifecycle][DestroyReentrancy]")
{
    DestroyRequestState state;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor& actor = *world.ResolveActor(handle);

    Ant::Scene::ActorComponent& component =
        actor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Register, state);

    CHECK(component.GetOwner() == &actor);
    CHECK(actor.IsPendingKill());
    CHECK(state.m_Events == std::vector<std::string>{
        "activation CallbackBegin",
        "activation CallbackEnd",
    });
    world.EndFrame();
    CHECK(world.ResolveActor(handle) == nullptr);
    CHECK(state.m_Events.back() == "activation Destroy");
}
```

Add a two-Actor teardown helper that records current/max unregister depth. Actor at the later slot destroys an earlier-slot Actor and calls `ProcessPendingDestroy`; require maximum depth `1` and final actor count `0` to prove iterative draining instead of recursive teardown.

- [ ] **Step 2: Build and run the new tests to verify RED**

Run:

```powershell
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneTests --config Debug'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[DestroyReentrancy]'
```

Expected: the current implementation either fails the callback-before-destructor ordering, reports nested unregister depth greater than one, or terminates from use-after-free. Do not change production code until this failure is observed.

- [ ] **Step 3: Add the private callback and drain state to World**

In `World.h`, add friend access for `ActorComponent` and this private scoped callback type:

```cpp
class LifecycleCallbackScope final
{
public:
    explicit LifecycleCallbackScope(World* world) noexcept
        : m_World(world)
    {
        if (m_World != nullptr)
        {
            ++m_World->m_LifecycleCallbackDepth;
        }
    }

    ~LifecycleCallbackScope() noexcept
    {
        if (m_World != nullptr)
        {
            --m_World->m_LifecycleCallbackDepth;
        }
    }

private:
    World* m_World = nullptr;
};
```

Add:

```cpp
void ProcessPendingDestroyInternal(SceneLifecycleDiagnostics* diagnostics);

std::size_t m_LifecycleCallbackDepth = 0;
bool m_bProcessingPendingDestroy = false;
bool m_bPendingDestroyFlushRequested = false;
```

- [ ] **Step 4: Scope every user lifecycle callback**

Construct `World::LifecycleCallbackScope` immediately around Actor `OnBeginPlay`/`OnEndPlay` and component `OnRegister`, `OnUnregister`, `OnOwnerBeginPlay`, `OnOwnerTick`, and `OnOwnerEndPlay`. Resolve the World before invoking user code:

```cpp
World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
World::LifecycleCallbackScope lifecycleScope(world);
OnRegister();
```

Do not surround entire Actor/Level loops; the counter represents active user callback frames only.

- [ ] **Step 5: Defer and iteratively drain pending destruction**

Implement public dispatch:

```cpp
void World::ProcessPendingDestroy()
{
    if (m_LifecycleCallbackDepth != 0
        || m_bContentsReplacementInProgress
        || m_bProcessingPendingDestroy)
    {
        m_bPendingDestroyFlushRequested = true;
        return;
    }

    ProcessPendingDestroyInternal(nullptr);
}
```

The internal function clears the request before each pass, sets and reliably restores `m_bProcessingPendingDestroy`, invokes `m_PersistentLevel.ProcessPendingDestroy(diagnostics)`, and repeats while a nested callback requested another pass. On an ordinary-path exception, restore the processing flag before rethrowing.

Change Level processing to call:

```cpp
actor->Shutdown(diagnostics);
```

At the end of `ReplaceContents`, after `replacement.m_PersistentLevel.Clear(...)` and before clearing `m_bContentsReplacementInProgress`, drain only when `m_bPendingDestroyFlushRequested` is true, supplying `&result.m_LifecycleDiagnostics`.

- [ ] **Step 6: Run destruction tests and the existing transactional suite to verify GREEN**

Run:

```powershell
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneTests --config Debug'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[DestroyReentrancy]'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][World][ReplaceContents][Transactional]'
```

Expected: all new destruction tests pass; the existing transactional suite remains green with unchanged publication ordering and resource peak.

- [ ] **Step 7: Commit the lifetime fix**

```powershell
git add engine/Runtime/Scene tests/Scene/SceneLifecycleTests.cpp
git commit -m "fix: defer destruction across lifecycle callbacks"
```

---

### Task 2: Restore Ordinary Lifecycle Exception Visibility

**Files:**

- Modify: `tests/Scene/SceneLifecycleTests.cpp`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Private/World.cpp`
- Modify: `engine/Runtime/Scene/Public/Actor.h`
- Modify: `engine/Runtime/Scene/Private/Actor.cpp`
- Modify: `engine/Runtime/Scene/Public/ActorComponent.h`
- Modify: `engine/Runtime/Scene/Private/ActorComponent.cpp`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Private/Level.cpp`

**Interfaces:**

- Policy: non-null `SceneLifecycleDiagnostics*` means collect-and-continue; null means propagate.
- Changes: `World::BeginPlay()` and `World::EndPlay()` are no longer `noexcept`.
- Changes: internal Actor/Component/Level lifecycle dispatch capable of null-diagnostics propagation is no longer `noexcept`.
- Preserves: `World`, `Level`, Actor, and ActorComponent destructors remain `noexcept`.

- [ ] **Step 1: Add ordinary propagation and contained replacement tests**

Add throwing helpers with exact messages:

```cpp
class ThrowingRegisterComponent final : public Ant::Scene::ActorComponent
{
protected:
    void OnRegister() override
    {
        throw std::runtime_error("ordinary register failure");
    }
};
```

Add these explicit Actor/component helpers:

```cpp
class ThrowingBeginPlayActor final : public Ant::Scene::Actor
{
public:
    using Actor::Actor;
protected:
    void OnBeginPlay() override
    {
        throw std::runtime_error("ordinary begin failure");
    }
};

class ThrowingOwnerBeginPlayComponent final : public Ant::Scene::ActorComponent
{
protected:
    void OnOwnerBeginPlay() override
    {
        throw std::runtime_error("ordinary component begin failure");
    }
};

class ThrowingEndPlayActor final : public Ant::Scene::Actor
{
public:
    using Actor::Actor;
protected:
    void OnEndPlay() override
    {
        throw std::runtime_error("ordinary actor end failure");
    }
};

class ThrowingOwnerEndPlayComponent final : public Ant::Scene::ActorComponent
{
protected:
    void OnOwnerEndPlay() override
    {
        throw std::runtime_error("ordinary component end failure");
    }
};
```

Then add separate sections so each path begins with a fresh World:

```cpp
CHECK_THROWS_WITH(
    actor.AddComponent<ThrowingRegisterComponent>(),
    "ordinary register failure");
CHECK_THROWS_WITH(world.BeginPlay(), "ordinary begin failure");
CHECK_THROWS_WITH(world.BeginPlay(), "ordinary component begin failure");
CHECK_THROWS_WITH(world.EndPlay(), "ordinary actor end failure");
CHECK_THROWS_WITH(world.EndPlay(), "ordinary component end failure");
```

Add a replacement test with a deferred staging `ThrowingRegisterComponent` and require:

```cpp
REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));
REQUIRE(result.m_bPublished);
REQUIRE(result.m_LifecycleDiagnostics.GetWarnings().size() == 1);
CHECK(result.m_LifecycleDiagnostics.GetWarnings().front().m_Stage ==
      Ant::Scene::SceneLifecycleStage::ComponentRegister);
```

Add a scope-based destructor regression containing an unregister-throwing component and require the scope to exit with `REQUIRE_NOTHROW`.

- [ ] **Step 2: Build and run propagation tests to verify RED**

Run:

```powershell
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneTests --config Debug'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[FailureVisibility]'
```

Expected: ordinary register/begin/end `CHECK_THROWS_WITH` assertions fail because the current null-diagnostics path catches and discards each exception. Replacement/destructor characterization sections should remain green.

- [ ] **Step 3: Make diagnostics presence the explicit dispatch policy**

For every Actor/component lifecycle callback, implement the same structure:

```cpp
World::LifecycleCallbackScope lifecycleScope(world);
if (diagnostics == nullptr)
{
    OnRegister();
    m_bRegistered = true;
    return;
}

try
{
    OnRegister();
    m_bRegistered = true;
}
catch (...)
{
    AddComponentLifecycleWarning(
        diagnostics,
        SceneLifecycleStage::ComponentRegister,
        *this);
}
```

Apply the same policy to Actor begin/end and all component lifecycle stages. Keep state transitions in their current positions: register/begin flags are set only after success; end/unregister flags are cleared before user teardown callbacks.

- [ ] **Step 4: Update conditional-throw signatures and centralize AddComponent**

Remove `noexcept` from lifecycle functions that may receive null diagnostics. Public signatures become:

```cpp
void World::BeginPlay();
void World::EndPlay();
```

Update Actor, ActorComponent, and Level private declarations consistently. Refactor the typed template to delegate:

```cpp
template <typename TComponent, typename... TArgs>
TComponent& AddComponent(TArgs&&... args)
{
    static_assert(std::is_base_of_v<ActorComponent, TComponent>);
    auto component = Ant::MakeUnique<TComponent>(std::forward<TArgs>(args)...);
    TComponent* componentPtr = component.get();
    AddComponent(std::move(component));
    return *componentPtr;
}
```

The type-erased overload remains the one implementation for pending-kill checks, owner/handle assignment, insertion, register, and owner-begin dispatch.

- [ ] **Step 5: Keep all destructor boundaries contained**

In `World::~World`, `Level::~Level`, and `Actor::~Actor`, construct a local zero-capacity `SceneLifecycleDiagnostics` and pass its address to teardown:

```cpp
SceneLifecycleDiagnostics diagnostics;
EndPlayInternal(&diagnostics);
m_PersistentLevel.Clear(&diagnostics);
```

The collector's no-allocation dropped-warning accounting keeps these destructors `noexcept`. Do not route ordinary public calls through this collector.

- [ ] **Step 6: Run propagation, destruction, and full Scene tests to verify GREEN**

Run:

```powershell
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneTests --config Debug'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[FailureVisibility]'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[DestroyReentrancy]'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe'
```

Expected: every focused and complete AntSceneTests case passes with no unexpected warnings or termination.

- [ ] **Step 7: Commit the failure-policy fix**

```powershell
git add engine/Runtime/Scene tests/Scene/SceneLifecycleTests.cpp
git commit -m "fix: preserve ordinary lifecycle failures"
```

---

### Task 3: Verify And Record Track B Follow-up Closure

**Files:**

- Modify: `docs/superpowers/specs/2026-07-20-scene-lifecycle-destruction-and-failure-design.md`
- Modify: `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md`

**Interfaces:**

- Consumes: Tasks 1 and 2 implementation commits.
- Produces: current completion evidence without changing executable behavior.

- [ ] **Step 1: Configure and build the complete Debug tree**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --config Debug'
```

Expected: configure and every Debug target succeed.

- [ ] **Step 2: Run full and focused process CTest**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --test-dir '.\out\build\windows-vs2026' -C Debug --output-on-failure
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --test-dir '.\out\build\windows-vs2026' -C Debug -R 'Ant(Editor|Sandbox)RenderFailure_' --output-on-failure
```

Expected: full CTest is 100% green and all eight negative real-process combinations pass.

- [ ] **Step 3: Run all four positive real-process smoke commands**

Run each command separately and require exit code zero:

```powershell
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=d3d12 --rhi-validation=required
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=null
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --rhi=d3d12 --rhi-validation=required
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --rhi=null
```

Expected counters:

- Editor D3D12: `frames=3 presented=3 draws=6 passes=6`.
- Editor NullRHI: `frames=3 presented=3 draws=6 passes=3`.
- Sandbox D3D12: `frames=3 presented=3 draws=6 passes=3`.
- Sandbox NullRHI: `frames=3 presented=3 draws=6 passes=3`.

Delete the generated untracked `AntEditorDebugUI.ini` with `apply_patch` if the Editor D3D12 smoke creates it.

- [ ] **Step 4: Run RelWithDebInfo and static hygiene gates**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026-relwithdebinfo
cmd.exe /d /c 'set ALL_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-relwithdebinfo --target AntCoreTests --config RelWithDebInfo'
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-relwithdebinfo -R '^AntCoreTests$' --output-on-failure
git diff --check
```

Expected: `AntCoreTests` passes `1/1` and no whitespace errors are reported.

- [ ] **Step 5: Request independent read-only code review**

Review the full branch diff from `6cc37a6` through the implementation head. Require explicit assessment of:

- callback-scope coverage and lifetime;
- deferred flush termination and exception restoration;
- replacement-tail retirement/activation behavior;
- ordinary propagation versus collected warnings;
- destructor no-throw boundaries.

Resolve every Critical/Important finding with a failing regression test before proceeding.

- [ ] **Step 6: Update design status and evidence**

Set the follow-up design to `Implemented and verified`. Append the implementation commit hashes, focused assertion counts, full CTest count, eight negative process result, four positive exact counters, RelWithDebInfo result, static hygiene, and independent-review verdict. Add a short follow-up section to the Track B closure design stating that the P1/P2 re-audit regressions are closed.

- [ ] **Step 7: Commit closure evidence and prove a clean branch**

```powershell
git add docs/superpowers/specs/2026-07-20-scene-lifecycle-destruction-and-failure-design.md docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md
git commit -m "docs: close lifecycle follow-up audit"
git status --short --branch
git log --oneline --decorate -10
```

Expected: clean `codex/m9-foundation-closure` worktree; do not merge, push, or remove the worktree without explicit user instruction.
