# Scene Publication Atomicity And Recycle Capacity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to implement this plan task-by-task. Every production change follows superpowers:test-driven-development.

**Goal:** Eliminate replacement-tail allocation, withdraw Actors whose Spawn lifecycle publication fails, and reject pending-kill typed component insertion before construction.

**Architecture:** Maintain a Level-wide preallocated recycle-capacity invariant, make `Level::AddActor()` storage-only, and let `World::SpawnActorInternal()` transactionally cover registration and running-World BeginPlay with a no-throw rollback. Keep the typed component guard before allocation while retaining the type-erased defense.

**Tech Stack:** C++20, CMake 4.3.2, Visual Studio 2026, Catch2 3.4.0, CTest, D3D12 RHI, Null RHI.

## Global Constraints

- Work only in `G:\AntEngine\.worktrees\m9-foundation-closure` on `codex/m9-foundation-closure`.
- Do not access the network, download dependencies, push, create a remote PR, merge, or remove the worktree.
- Preserve `World::ReplaceContents(World&&) noexcept` and the existing `WorldReplacementResult` contract.
- Preserve `ActorHandle World::SpawnActor(...)`; a failed lifecycle publication throws the original exception and leaves no Actor owned by that call.
- Maintain `m_FreeActorSlots.capacity() >= m_ActorSlots.size()` at every externally visible Level state.
- Invalidate every handle observed from a failed Actor publication by advancing its slot generation before recycling.
- Contain cleanup exceptions during rollback without masking the original Spawn failure.
- Do not roll back arbitrary side effects performed by callbacks.
- Do not add public allocator injection or test-only methods to Scene production classes.
- Keep the existing type-erased pending-kill check after adding the typed preconstruction check.
- Use `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` and the `windows-vs2026` presets.
- Clear proxy variables in child build/test/smoke environments; all commands are local-only.
- Use `apply_patch` for file edits and preserve unrelated worktree changes.

---

## File Structure

**Create:**

- `tests/Scene/SceneRecycleNoAllocProbe.cpp` - standalone process proof that activation-tail recycling performs no ordinary heap allocation.

**Modify:**

- `tests/CMakeLists.txt` - build and register the standalone Scene probe.
- `engine/Runtime/Scene/Public/Level.h` - recycle-capacity and failed-insertion rollback declarations.
- `engine/Runtime/Scene/Private/Level.cpp` - invariant maintenance, storage-only insertion, and no-throw rollback.
- `engine/Runtime/Scene/Private/World.cpp` - replacement preallocation and unified Spawn lifecycle transaction.
- `engine/Runtime/Scene/Public/Actor.h` - typed pending-kill check before `MakeUnique`.
- `tests/Scene/SceneLifecycleTests.cpp` - Spawn rollback and component-construction regressions.
- `docs/superpowers/specs/2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md` - final status and proof.
- Prior Track B closure/lifecycle specs - append final follow-up evidence.

---

### Task 1: Make Actor Recycling Allocation-Free After Publication

**Files:**

- Create: `tests/Scene/SceneRecycleNoAllocProbe.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Private/Level.cpp`
- Modify: `engine/Runtime/Scene/Private/World.cpp`

**Interfaces:**

- Produces: private `Level::EnsureActorRecycleCapacity(std::size_t requiredSlotCount)`.
- Preserves: public Scene APIs and `ReplaceContents() noexcept`.
- Establishes: `m_FreeActorSlots.capacity() >= m_ActorSlots.size()`.

- [ ] **Step 1: Add the standalone post-activation allocation probe**

Create a minimal executable that replaces ordinary global `operator new` only within the probe. A component activation callback must:

1. capture its owner World and handle;
2. request `DestroyActor(handle)` and `ProcessPendingDestroy()`;
3. arm a thread-local fail-next-allocation flag immediately before returning.

The main function publishes a dense one-Actor deferred World, clears the flag immediately after `ReplaceContents()` returns, and exits zero only when publication succeeds, the destroy request was accepted, and destination Actor count is zero. Register the executable as `AntSceneRecycleNoAllocProbe` in CTest.

- [ ] **Step 2: Build and verify RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
cmd.exe /d /c 'set ALL_PROXY=& set HTTP_PROXY=& set HTTPS_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneRecycleNoAllocProbe --config Debug'
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R '^AntSceneRecycleNoAllocProbe$' --output-on-failure
```

Expected RED: the audited implementation allocates while appending the first recycled index after activation and terminates through `ReplaceContents() noexcept`; CTest reports the probe failed.

- [ ] **Step 3: Implement the recycle-capacity invariant**

Add `EnsureActorRecycleCapacity` and call it before a new `m_ActorSlots` append. Keep the current registration dispatch in `Level::AddActor` for this task so the intermediate commit preserves immediate lifecycle behavior; Task 2 will move it and add rollback atomically. In `ReplaceContents`, reserve recycle capacity for the full `publishedSlotCount` before resizing slots, clearing/populating the free list, or mutating generation/remap state.

Do not reserve only the current free-slot count: activation callbacks can grow Actor slots before the transaction-tail drain.

- [ ] **Step 4: Rebuild and verify GREEN**

Rebuild `AntSceneRecycleNoAllocProbe` and `AntSceneTests`; rerun the probe plus:

```powershell
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][World][ReplaceContents][Transactional]'
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[DestroyReentrancy]'
```

Expected: probe exits zero and existing replacement tests remain green.

- [ ] **Step 5: Commit Task 1**

```powershell
git add tests/CMakeLists.txt tests/Scene/SceneRecycleNoAllocProbe.cpp engine/Runtime/Scene/Public/Level.h engine/Runtime/Scene/Private/Level.cpp engine/Runtime/Scene/Private/World.cpp
git commit -m "fix: preallocate actor recycle capacity"
```

---

### Task 2: Roll Back Failed `SpawnActor` Lifecycle Publication

**Files:**

- Modify: `tests/Scene/SceneLifecycleTests.cpp`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Private/Level.cpp`
- Modify: `engine/Runtime/Scene/Private/World.cpp`

**Interfaces:**

- Produces: private `Level::RollbackAddedActor(ActorHandle handle) noexcept`.
- Changes internally: `World::SpawnActorInternal()` dispatches immediate registration after storage insertion.
- Preserves: every public Spawn overload and deferred staging behavior.

- [ ] **Step 1: Add registration-failure rollback regression**

Add a constructor-populated Actor with an earlier tracking component and a later component whose `OnRegister()` records its owner handle then throws `spawn register failure`. Assert:

- `SpawnActor` throws the exact original message;
- World Actor count returns to the pre-call value;
- the recorded handle no longer resolves;
- earlier successful registration receives exactly one unregister;
- a later successful Spawn reuses the index with a different generation.

- [ ] **Step 2: Add running-World BeginPlay rollback regression**

Begin an empty World, then spawn an Actor whose `OnBeginPlay()` records its handle and throws `spawn begin failure`. Assert the same count/handle withdrawal, then spawn a successful counting Actor and prove it begins immediately.

- [ ] **Step 3: Build and verify RED**

Build `AntSceneTests` and run the new `[Scene][SpawnActor][Transactional]` tag.

Expected RED: both calls throw, but the audited implementation retains each failed Actor and leaked handle.

- [ ] **Step 4: Implement no-throw failed-insertion rollback**

Keep `Level::AddActor()` storage-only. Add `RollbackAddedActor(handle) noexcept` that validates index/generation, shuts down with a local zero-capacity diagnostics collector, reacquires the slot after callbacks, clears it, advances generation, pushes the index into the already-preallocated free list, and decrements count.

Wrap immediate `RegisterComponents()` and conditional `DispatchBeginPlay()` in one `World::SpawnActorInternal()` try/catch. On any exception, roll back and use `throw;` to preserve the active exception exactly.

- [ ] **Step 5: Verify GREEN and neighboring behavior**

Run:

```powershell
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][SpawnActor][Transactional]'
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[FailureVisibility]'
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[FailureRecovery]'
```

Expected: new rollback tests and prior lifecycle failure/recovery contracts pass.

- [ ] **Step 6: Commit Task 2**

```powershell
git add tests/Scene/SceneLifecycleTests.cpp engine/Runtime/Scene/Public/Level.h engine/Runtime/Scene/Private/Level.cpp engine/Runtime/Scene/Private/World.cpp
git commit -m "fix: roll back failed actor publication"
```

---

### Task 3: Reject Pending-Kill Typed Components Before Construction

**Files:**

- Modify: `tests/Scene/SceneLifecycleTests.cpp`
- Modify: `engine/Runtime/Scene/Public/Actor.h`

**Interfaces:**

- Preserves: typed and type-erased `AddComponent` signatures and assertion text.
- Adds no new public method.

- [ ] **Step 1: Strengthen the pending-kill regression**

Add a component with constructor/destructor counters. Call typed `AddComponent` on a pending-kill Actor under `ScopedThrowingAssertHandler`, then assert both counters remain zero in addition to the existing exception and component-count checks.

- [ ] **Step 2: Build and verify RED**

Run the exact `Pending kill actors reject new components` test case.

Expected RED: the assertion still throws, but the audited typed template has already constructed and destroyed the component, so both counters are one.

- [ ] **Step 3: Move the typed check before allocation**

In `Actor::AddComponent<T>()`, perform the same pending-kill `ANT_CHECKF` immediately after the base-type `static_assert` and before `MakeUnique`. Retain the type-erased overload check unchanged.

- [ ] **Step 4: Verify GREEN and commit**

Rerun the exact test and complete `AntSceneTests`, then commit:

```powershell
git add engine/Runtime/Scene/Public/Actor.h tests/Scene/SceneLifecycleTests.cpp
git commit -m "fix: reject pending kill component construction"
```

---

### Task 4: Completion Gates, Independent Review, And Evidence

**Files:**

- Modify: `docs/superpowers/specs/2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md`
- Modify: `docs/superpowers/specs/2026-07-20-scene-lifecycle-destruction-and-failure-design.md`
- Modify: `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md`

- [ ] **Step 1: Run complete Debug configure/build and focused Scene gates**

Configure and build the complete Debug preset with proxy variables cleared. Run the no-allocation probe, new Spawn tag, pending-kill case, `[FailureRecovery]`, `[FailureVisibility]`, `[DestroyReentrancy]`, `[Transactional]`, and complete `AntSceneTests`. Record exact assertions/test-case counts.

- [ ] **Step 2: Run full Debug CTest**

Run the complete `windows-vs2026-debug` CTest preset with `--output-on-failure`. Record the exact pass count.

- [ ] **Step 3: Run real-process negative and positive smoke gates**

Run the eight existing Editor/Sandbox negative render-stage CTests for `sync-world`, `viewport-allocation`, `graph-execution`, and `submit`.

Run the four direct positive commands for Editor D3D12 validation-required, Editor NullRHI, Sandbox D3D12 validation-required, and Sandbox NullRHI. Require the established exact counters:

- Editor D3D12: `frames=3 presented=3 draws=6 passes=6`.
- Editor NullRHI: `frames=3 presented=3 draws=6 passes=3`.
- Sandbox D3D12: `frames=3 presented=3 draws=6 passes=3`.
- Sandbox NullRHI: `frames=3 presented=3 draws=6 passes=3`.

Remove generated `AntEditorDebugUI.ini` with `apply_patch` if present.

- [ ] **Step 4: Run RelWithDebInfo and static hygiene gates**

Configure RelWithDebInfo, build `AntCoreTests`, run its CTest (`1/1`), and run `git diff --check`.

- [ ] **Step 5: Request independent review**

Review the complete follow-up range. Require explicit assessment of:

- recycle-capacity invariant coverage across AddActor, replacement, swap, clear, pending destroy, and rollback;
- absence of fallible work after replacement publication relevant to the audited path;
- rollback behavior under callback-time slot growth and cleanup failures;
- handle generation invalidation and Actor count consistency;
- preservation of deferred staging and ordinary lifecycle exception visibility;
- pending-kill preconstruction behavior and retained type-erased defense.

Resolve every Critical/Important finding with a failing regression before closure.

- [ ] **Step 6: Update evidence and commit closure**

Set the new design to `Implemented and verified`. Append implementation commits, RED/GREEN evidence, focused counts, full CTest, negative/positive process results, RelWithDebInfo, static hygiene, and independent-review verdict. Cross-reference the closure from the two prior Track B specs.

Commit the evidence, then prove a clean worktree. Do not merge or push without explicit user instruction.
