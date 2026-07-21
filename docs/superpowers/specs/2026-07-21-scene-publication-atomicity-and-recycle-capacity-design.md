# Scene Publication Atomicity And Recycle Capacity Design

**Date:** 2026-07-21
**Status:** Proposed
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

A standalone local test executable replaces ordinary global allocation for that executable only. Its activation callback requests destruction and deferred processing, then arms a fail-on-next-allocation flag. With the audited implementation, transaction-tail free-list growth throws through `ReplaceContents() noexcept` and the child exits abnormally. With the invariant, the free list was reserved before activation and the probe exits normally.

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
  -> if World is already playing (or callback-time Begin is pending), DispatchBeginPlay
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

- A standalone activation-destroy probe fails if any ordinary allocation occurs after its lifecycle callback arms the failure flag.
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
