# Scene Publication Atomicity And Recycle Capacity Design

**Date:** 2026-07-21
**Status:** Implemented and verified
**Revision:** 3 - replacement-operand and handle-history follow-up
**Scope:** Close the post-lifecycle-hardening audit findings around replacement-tail allocation, failed Actor publication, and pending-kill component construction.

## Context

The previous Track B follow-up established callback lifetime guards, deferred physical destruction, and observable ordinary lifecycle failures. A new audit found three remaining gaps:

1. `World::ReplaceContents()` is `noexcept`, but a newly published dense Level can have a zero-capacity free list. An activation callback may request destruction, after which the transaction-tail `ProcessPendingDestroy()` pushes the recycled slot and allocates after publication has committed.
2. `Level::AddActor()` publishes storage and increments the Actor count before immediate registration, while `World::SpawnActorInternal()` performs running-World BeginPlay after insertion. If either lifecycle step throws, the caller receives no handle but the partially initialized Actor remains in the World.
3. `Actor::AddComponent<T>()` constructs `T` before the type-erased overload rejects a pending-kill Actor, so a rejected call still performs constructor/destructor side effects.

These are publication-boundary defects. The repair must move every fallible allocation ahead of the relevant commit and make a failed Actor publication withdraw the Actor before the original exception reaches the caller.

## Goals

- Preserve `World::ReplaceContents(World&&) noexcept` without any free-list allocation after publication commits.
- Maintain a Level-wide invariant that every visible Actor slot can be recycled without allocating.
- Make immediate registration and running-World BeginPlay part of one `SpawnActor` publication transaction.
- On lifecycle failure, remove the failed Actor, decrement the count, invalidate any handle observed by the callback, and rethrow the original exception.
- Reject typed component insertion on a pending-kill Actor before constructing the component.
- Preserve deferred staging behavior, callback-time slot growth, lifecycle warning collection, and existing public return types.

## Non-goals

- Rolling back arbitrary side effects performed by user callbacks, including other Actors successfully spawned by those callbacks.
- Replacing `ActorHandle` with a public result/error wrapper.
- Changing committed replacement lifecycle failures from warnings into errors.
- Adding a public allocator-injection or test-only method to Scene production APIs.

## Options Considered

### Option A: Persistent recycle-capacity invariant and transactional spawn rollback

Maintain `m_FreeActorSlots.capacity() >= m_ActorSlots.size()` whenever Level state is externally visible. Reserve recycle capacity before growing the slot array and before replacement preparation. Move registration out of `Level::AddActor()` so `World::SpawnActorInternal()` can cover registration and BeginPlay with one catch boundary and call a no-throw Level rollback before rethrowing.

This is the selected option. It addresses the shared publication invariant rather than catching individual allocation sites.

### Option B: Catch allocation failure only in the replacement tail

Push the free slot before destructive mutation and catch a tail allocation failure. This can keep state coherent, but leaves a committed pending-kill Actor and requires a new post-publication error policy. Callback-time slot growth can also reopen the same allocation window elsewhere.

This option is rejected because it treats one call site rather than making recycling structurally allocation-free.

### Option C: Return a public `SpawnResult`

Publish the failed Actor handle together with a lifecycle error and require the caller to recover it. This is explicit but expands a stable public API and still leaves a partially initialized Actor reachable.

This option is rejected because the engine can safely withdraw the failed publication internally.

## Design 1: Actor Recycle Capacity Invariant

`Level` gains a private `EnsureActorRecycleCapacity(requiredSlotCount)` helper. It reserves the free-list storage needed to hold every Actor-slot index.

The helper runs at both slot-growth boundaries:

1. `Level::AddActor()` calls it with `m_ActorSlots.size() + 1` before appending a new Actor slot.
2. `World::ReplaceContents()` calls it on the staging Level with `publishedSlotCount` before resizing slots or mutating generations/remaps.

The resulting invariant is:

```text
m_FreeActorSlots.capacity() >= m_ActorSlots.size()
```

Reusing an existing free slot does not grow either vector. Clearing a Level reduces slot size to zero. Replacement swaps the slot vector and free-list vector together, so the invariant transfers with the storage. Callback-time Actor growth re-enters `Level::AddActor()` and preserves the invariant before the new slot becomes visible.

Consequently, both pending-destroy recycling and failed-spawn rollback can push one index without allocating. Replacement preparation remains the last fallible boundary; any reserve/resize failure returns `m_bPublished == false` with the existing preparation error.

### Allocation regression proof

A standalone local test executable replaces ordinary global allocation for that executable only. The probe is deliberately allocation-signature-specific for the supported MSVC STL; it does not claim to fail an arbitrary or simply the next ordinary allocation. Debug Ant memory tracking performs caught 24/16/24-byte metadata allocations, so a broad fail-next mechanism would measure the tracker rather than the recycle-vector boundary.

Two independent process modes pin the two reserve sites:

1. The live-World mode targets the 4-byte first `std::uint32_t` free-list growth after a normal `Level::AddActor()` insertion. Removing only the AddActor reserve makes this mode fail while the replacement mode still passes.
2. The replacement mode starts with a retained destination Actor-slot extent of two and a dense staging extent of one, then targets the 8-byte free-list growth. Removing only the full-published-count reserve in `World::ReplaceContents()` makes this mode fail while the live-World mode still passes.

Both callbacks request destruction and deferred processing before arming their supported allocation signature. With the invariant, the relevant free-list capacity exists before the Actor becomes visible or publication commits, and both child processes exit normally.

This is a real process-boundary assertion and does not add allocator hooks or test-only methods to production classes.

## Design 2: Atomic `SpawnActor` Publication

`Level::AddActor()` becomes storage-only:

1. Reserve recycle capacity if a new slot is required.
2. Select/reuse a slot and bind World/handle.
3. Publish the unique pointer and increment Actor count.
4. Return the handle without dispatching user lifecycle code.

`World::SpawnActorInternal()` then owns the lifecycle publication sequence:

```text
insert Actor
  -> if lifecycle is immediate, RegisterComponents
  -> if World is already playing (or a Begin traversal is actively executing), DispatchBeginPlay
  -> return handle
```

If registration or BeginPlay throws, `Level::RollbackAddedActor(handle) noexcept`:

- resolves the exact slot/generation;
- shuts down the Actor with a local `SceneLifecycleDiagnostics`, containing cleanup exceptions without allocating;
- reacquires the slot after callbacks, clears the Actor, advances generation, appends the index to the preallocated free list, and decrements count.

Generation advances even for the newest slot. A callback may have observed its owner handle before throwing; generation invalidation guarantees that leaked handle cannot resolve if the slot is later reused. The original lifecycle exception is rethrown unchanged after rollback.

Other callback side effects are intentionally retained. In particular, separately successful nested spawns are not rolled back with the failed Actor.

## Design 3: Pending-Kill Construction Guard

The typed `Actor::AddComponent<T>()` performs the existing pending-kill assertion immediately after the type constraint and before `MakeUnique<T>()`. The type-erased overload keeps its current check as a defensive boundary for callers supplying an already-created component.

This makes the typed path reject without constructor or destructor side effects while preserving identical error text and behavior for the type-erased path.

## Required Tests

### Replacement tail

- The standalone live-World process mode targets the supported 4-byte first recycle-vector growth and independently pins the `Level::AddActor()` reserve.
- The standalone replacement process mode targets the supported 8-byte recycle-vector growth from retained extent two plus dense staging extent one and independently pins the full-published-count `ReplaceContents()` reserve.
- Dense staging publication followed by transaction-tail destruction publishes successfully and removes the requested Actor.
- Existing activation/retirement slot-growth and destruction-reentrancy tests remain green.

### Spawn rollback

- A constructor-added component that throws during registration exposes its owner handle, then proves `SpawnActor` throws the original message, Actor count returns to its prior value, the leaked handle is invalid, earlier registration is shut down, and the slot is reusable only with an advanced generation.
- A fully begun World spawning an Actor whose `OnBeginPlay` throws proves the same withdrawal and handle invalidation, then successfully spawns a replacement Actor that begins immediately.

### Pending-kill component construction

- A pending-kill Actor rejects typed component insertion while constructor and destructor counters both remain zero.
- The existing type-erased defensive check remains present.

## Expected Files

- `engine/Runtime/Scene/Public/Level.h`
- `engine/Runtime/Scene/Private/Level.cpp`
- `engine/Runtime/Scene/Private/World.cpp`
- `engine/Runtime/Scene/Public/Actor.h`
- `tests/Scene/SceneLifecycleTests.cpp`
- `tests/Scene/SceneRecycleNoAllocProbe.cpp`
- `tests/CMakeLists.txt`
- Track B lifecycle/closure design evidence documents.

## Verification Gates

- Each behavioral regression is observed failing for the expected reason before its production fix.
- The standalone no-allocation process probe passes.
- Focused `[SpawnActor][Transactional]`, pending-kill, replacement transactional, destruction-reentrancy, failure-recovery, and failure-visibility tests pass.
- Complete Debug configure/build and full CTest pass.
- All eight real Editor/Sandbox negative render-stage process tests pass.
- All four Editor/Sandbox D3D12/NullRHI positive smoke commands retain exact frame/draw/pass counters.
- RelWithDebInfo `AntCoreTests` pass.
- `git diff --check` is clean and independent review reports no Critical or Important findings.

All verification is local. No network access, dependency download, push, or remote PR operation is required.

## Implementation And Verification Evidence

Implemented in four reviewable commits:

- `7c4b3d2` - established the persistent Actor recycle-capacity invariant.
- `1f0dd70` - made failed Actor lifecycle publication roll back storage, count, and handle generation before rethrowing the original exception.
- `2c59145` - rejected pending-kill typed component insertion before construction.
- `4a6f689` - closed all three independent-review Minor coverage points with mutation-proven regressions and the second allocation-signature probe.

The RED and mutation evidence was observed before accepting the corresponding production behavior:

- The original standalone recycle probe reported `0/1`; later reserve-boundary mutations independently made only their respective live-World or replacement probe fail.
- The audited Spawn rollback tests ran `15` assertions with `9` failures across `2` cases because the failed Actors, counts, and handles remained published.
- The pending-kill typed path constructed and destroyed the rejected component once (`1/1`) instead of the required zero side effects (`0/0`).
- Reusing the pre-`Shutdown` Actor-slot reference after callback-time slot growth caused deterministic non-completion; a bounded five-second runner terminated the mutation with exit `124`. Restored production passed `205/205`.
- Removing only the type-erased pending-kill guard failed the exact regression; restored production passed `12/12`.

Final focused results at `4a6f689` were:

- standalone recycle probes: `2/2`;
- `[Scene][SpawnActor][Transactional]`: `220` assertions in `3` cases;
- `[Scene][SpawnActor][Transactional][Mutation]`: `205` assertions in `1` case;
- pending-kill component rejection: `12` assertions in `1` case;
- `[FailureRecovery]`: `111` assertions in `1` case;
- `[FailureVisibility]`: `122` assertions in `2` cases;
- `[DestroyReentrancy]`: `32` assertions in `4` cases;
- `[Transactional]`: `290` assertions in `9` cases;
- complete `AntSceneTests`: `711` assertions in `50` cases.

Completion gates on the same head all passed:

- `windows-vs2026` configure and complete Debug build exited `0`.
- Full Debug CTest passed `47/47`; the focused real-process negative matrix passed `8/8` across AntEditor and AntSandbox `sync-world`, `viewport-allocation`, `graph-execution`, and `submit` failures.
- Positive smoke counters were exact: AntEditor D3D12 validation-required `3/3/6/6`; AntEditor NullRHI, AntSandbox D3D12 validation-required, and AntSandbox NullRHI each `3/3/6/3` for frames/presented/draws/passes.
- RelWithDebInfo `AntCoreTests` passed `1/1`; `git diff --check` passed and branch status was clean.

Task-scoped reviews reported no findings. The full implementation review of `849d096..2c59145` reported no Critical or Important findings and three Minor regression/documentation points. Commit `4a6f689` closed all three with mutation proof; its tests-only read-only review reported no findings and confirmed the accepted production blobs were unchanged. A later whole-branch review is intentionally not claimed here.

## 2026-07-21 Final Replacement-Publication Follow-up

The later whole-branch audit found additional transaction-operand and handle-history boundaries beyond this design's original three defects. Commits `5298246` and `c35ed74` freeze both replacement operands through transaction-tail cleanup, consume successful sources, preserve pending-kill intent, block structural source mutation, reconcile published generations after retirement, and retain fresh-slot generation history even for retirement-only indices beyond both prepared extents.

The focused OperandSafety suite passed `65` assertions in `7` cases after two TDD cycles. The first task review's two Important findings and one Minor assertion-specificity finding were closed in `c35ed74`; final re-review reported no Critical, Important, or Minor finding. Fresh local completion gates at `bddd6ba` retained Transactional `290/9`, DestroyReentrancy `32/4`, and full Debug CTest `47/47`.

The authoritative final scope and remaining lifecycle/reflection/resize evidence are in [Track B Final Whole-Branch Audit Closure Design](2026-07-21-track-b-final-whole-branch-audit-closure-design.md) and its [implementation plan](../plans/2026-07-21-track-b-final-whole-branch-audit-closure-implementation.md). Those records include the final read-only review of `5a5b431..d523e51`, which reported no Critical, Important, or Minor finding and concluded Ready to merge.
