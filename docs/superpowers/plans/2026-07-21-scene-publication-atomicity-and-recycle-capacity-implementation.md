# Scene Publication Atomicity And Recycle Capacity Implementation Plan

**Status:** Implemented and verified

> **Historical execution transcript:** Every task and completion gate in this plan was completed at `4a6f689`. The unchecked boxes below preserve the originally authored execution sequence; they are not open work. The authoritative completion evidence is the `Closure Evidence` section and the linked design record.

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

- `tests/Scene/SceneRecycleNoAllocProbe.cpp` - standalone supported-MSVC allocation-signature probes for the AddActor and replacement recycle-capacity boundaries.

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

- [ ] **Step 1: Add standalone recycle-capacity allocation probes**

Create a minimal executable that replaces ordinary global `operator new` only within the probe. The mechanism must be allocation-signature-specific for the supported MSVC STL rather than claiming fail-any or fail-next allocation coverage; Debug Ant memory tracking performs caught 24/16/24-byte metadata allocations.

Provide two independent modes:

1. A live-World mode that targets the 4-byte first `std::uint32_t` recycle-vector growth and pins the `Level::AddActor()` one-slot reserve.
2. A replacement mode with retained destination Actor-slot extent two and dense staging extent one that targets the 8-byte recycle-vector growth and pins the full-published-count reserve in `World::ReplaceContents()`.

In the relevant lifecycle callback, each mode must:

1. capture its owner World and handle;
2. request `DestroyActor(handle)` and `ProcessPendingDestroy()`;
3. arm its thread-local supported allocation signature immediately before returning.

Register the modes independently as `AntSceneRecycleNoAllocProbe` and `AntSceneReplacementRecycleNoAllocProbe` in CTest. Each exits zero only when its publication/insertion succeeds, the destroy request is accepted, and the requested Actor is removed at the safe drain boundary.

- [ ] **Step 2: Build and verify RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
cmd.exe /d /c 'set ALL_PROXY=& set HTTP_PROXY=& set HTTPS_PROXY=& set PATH=& "G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe" --build --preset windows-vs2026-debug --target AntSceneRecycleNoAllocProbe --config Debug'
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R '^AntScene(Replacement)?RecycleNoAllocProbe$' --output-on-failure
```

Expected RED: the audited implementation lacks recycle capacity at the exercised boundary, so the matching supported allocation signature is reached and CTest reports that process mode failed. The two final modes are also mutation-checked independently: removing either reserve must fail only its respective mode.

- [ ] **Step 3: Implement the recycle-capacity invariant**

Add `EnsureActorRecycleCapacity` and call it before a new `m_ActorSlots` append. Keep the current registration dispatch in `Level::AddActor` for this task so the intermediate commit preserves immediate lifecycle behavior; Task 2 will move it and add rollback atomically. In `ReplaceContents`, reserve recycle capacity for the full `publishedSlotCount` before resizing slots, clearing/populating the free list, or mutating generation/remap state.

Do not reserve only the current free-slot count: activation callbacks can grow Actor slots before the transaction-tail drain.

- [ ] **Step 4: Rebuild and verify GREEN**

Rebuild `AntSceneRecycleNoAllocProbe` and `AntSceneTests`; rerun both probe modes plus:

```powershell
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[Scene][World][ReplaceContents][Transactional]'
& 'G:\AntEngine\.worktrees\m9-foundation-closure\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' '[DestroyReentrancy]'
```

Expected: both probe modes exit zero and existing replacement tests remain green.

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

Configure and build the complete Debug preset with proxy variables cleared. Run both allocation-signature probe modes, the new Spawn tag, pending-kill case, `[FailureRecovery]`, `[FailureVisibility]`, `[DestroyReentrancy]`, `[Transactional]`, and complete `AntSceneTests`. Record exact assertions/test-case counts.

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

---

## Closure Evidence

The plan was implemented by `7c4b3d2` (recycle capacity), `1f0dd70` (failed Actor publication rollback), `2c59145` (typed pending-kill preconstruction guard), and `4a6f689` (mutation-proven review coverage). The original recycle probe was RED at `0/1`; later independent mutations proved that only the 4-byte live-World mode depends on the AddActor reserve and only the 8-byte replacement mode depends on the full-published-count reserve. Spawn rollback was RED with `15` assertions and `9` failures across `2` cases, and the pending-kill typed path showed constructor/destructor counters `1/1` instead of `0/0`. The stale-slot-reference rollback mutation timed out with exit `124` before restoration passed `205/205`; removing the type-erased guard failed its exact test before restoration passed `12/12`.

Final focused evidence at `4a6f689` was: probes `2/2`; Spawn Transactional `220/3`; rollback Mutation `205/1`; pending-kill `12/1`; FailureRecovery `111/1`; FailureVisibility `122/2`; DestroyReentrancy `32/4`; Transactional `290/9`; and full Scene `711/50`, where each `assertions/cases` pair uses the same order as the detailed design.

The complete Debug configure/build exited `0`; Debug CTest passed `47/47`; the Editor/Sandbox negative matrix passed `8/8`; Editor D3D12 reported `3/3/6/6`, while Editor NullRHI, Sandbox D3D12, and Sandbox NullRHI each reported `3/3/6/3`; RelWithDebInfo `AntCoreTests` passed `1/1`; and diff/status hygiene was clean.

Task reviews were clean. The full implementation review of `849d096..2c59145` found no Critical or Important issues and three Minor regression/documentation gaps. Commit `4a6f689` closed all three with mutation proof, and its tests-only read-only review reported no findings with production blobs unchanged. This record does not claim a later whole-branch review.
