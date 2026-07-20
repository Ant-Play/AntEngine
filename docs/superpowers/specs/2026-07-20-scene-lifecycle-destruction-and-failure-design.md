# Scene Lifecycle Destruction And Failure Hardening Design

**Date:** 2026-07-20
**Status:** Approved for implementation
**Scope:** Close the post-Track-B lifecycle destruction reentrancy and ordinary-path failure-observability regressions.

## Context

Track B made committed `World::ReplaceContents` lifecycle failures non-fatal and reportable through `SceneLifecycleDiagnostics`. Two follow-up audit findings remain:

1. A user lifecycle callback can call `DestroyActor` followed by `ProcessPendingDestroy`. The current implementation immediately clears the Actor and its components while one of those objects is still executing, then the outer lifecycle traversal resumes through freed storage.
2. The diagnostics work catches every lifecycle exception. When no diagnostics collector is supplied by ordinary `AddComponent`, `BeginPlay`, or `EndPlay` paths, the exception is silently discarded even though no result or log tells the caller that lifecycle initialization failed.

Both findings are blocking. The fix must preserve committed replacement semantics without leaving the same destruction hazard or silent failure in ordinary runtime paths.

## Goals

- No Actor or component is physically destroyed while one of its lifecycle callbacks is on the stack.
- A callback may still request destruction; the Actor becomes pending kill immediately and is physically removed only at a safe flush boundary.
- Replacement retirement and activation remain exception-contained and return lifecycle Warnings after publication commits.
- Ordinary lifecycle calls preserve direct exception visibility to their caller.
- Destructors remain `noexcept` and contain lifecycle failures during unavoidable teardown.
- Existing lifecycle order, deferred staging, handle generation, and positive/negative smoke contracts remain unchanged.

## Non-goals

- A general event scheduler or arbitrary callback transaction framework.
- Rolling back external side effects performed by user lifecycle code.
- Changing `DestroyActor` from its existing pending-kill contract.
- Adding a global lifecycle error queue, global exception handler, or mandatory logging dependency.

## Options Considered

### Option A: Callback-depth guard, deferred flush, and split failure policy

Track active user lifecycle callbacks in `World`, defer physical destruction requested from inside those callbacks, and flush at an existing safe boundary. Use diagnostics presence as the explicit failure policy: collect when a committed replacement or no-throw teardown supplies diagnostics; otherwise propagate.

This closes both findings without adding a second public diagnostics system. This is the selected option.

### Option B: Guard only `ReplaceContents`

Reuse only `m_bContentsReplacementInProgress` to defer `ProcessPendingDestroy` during replacement. This is smaller, but the same use-after-free remains possible from ordinary `AddComponent`, `BeginPlay`, `EndPlay`, or tick callbacks.

This option is rejected because it fixes the reported reproduction rather than the underlying lifecycle invariant.

### Option C: Keep all lifecycle dispatch `noexcept` and add logging

Log failures when no diagnostics object is supplied. This avoids signature changes, but logging can be disabled or suppressed and does not provide a reliable programmatic outcome. A persistent World diagnostic queue would add a second stateful reporting API solely to avoid restoring the original exception contract.

This option is rejected as less explicit and more complex.

## Design 1: Callback Lifetime Guard

`World` owns a lifecycle-callback depth counter. A small scoped guard increments it immediately before invoking user code and decrements it after the callback returns or unwinds. The guard covers:

- Actor `OnBeginPlay` and `OnEndPlay`;
- component `OnRegister`, `OnUnregister`, `OnOwnerBeginPlay`, `OnOwnerTick`, and `OnOwnerEndPlay`.

It deliberately surrounds user callbacks rather than entire Actor/Level loops. This is the narrow invariant needed by `ProcessPendingDestroy`: a nonzero depth means at least one object in this World is executing user lifecycle code and must not be physically deleted.

`DestroyActor` continues to mark an Actor pending kill immediately. `World::ProcessPendingDestroy` behaves as follows:

1. If a lifecycle callback, replacement transaction, or pending-destroy flush is active, set a deferred-flush request and return without clearing storage.
2. Otherwise, process pending Actors normally.
3. While processing, keep a processing guard active. If teardown callbacks request another flush, repeat after the current pass so requests targeting an already-visited slot are not stranded.

Outside replacement, a request made inside a callback is serviced by the next safe explicit `ProcessPendingDestroy` or `EndFrame`. It is not auto-flushed at the end of `AddComponent`, because that API must not return a reference to a component that was destroyed in its own registration callback.

During `ReplaceContents`, the transaction tail is a safe explicit boundary. After retirement, handoff, activation, and retired-storage destruction have completed, the World drains any requested pending destruction while the replacement reentrancy guard is still active. Teardown warnings from this drain are appended to the replacement diagnostics. The transaction guard is cleared only after the drain finishes.

This establishes the ordering:

```text
callback requests destroy
  -> Actor becomes pending kill
  -> callback and outer lifecycle traversal return
  -> safe boundary drains pending destroy
  -> component/Actor storage is released
```

## Design 2: Explicit Lifecycle Failure Policy

The existing optional `SceneLifecycleDiagnostics*` becomes an intentional policy boundary:

- **Collector supplied:** catch callback exceptions, record the appropriate lifecycle stage, continue the lifecycle drain, and do not throw. `ReplaceContents` always uses this mode after publication commits.
- **No collector supplied:** do not catch the callback exception; let it propagate to the ordinary caller.

Lifecycle dispatch functions that may run without a collector are therefore no longer declared `noexcept`. Public `World::BeginPlay` and `World::EndPlay` regain observable failure propagation. `Actor::AddComponent` continues returning its existing reference on success and propagates a registration or owner-begin exception on failure.

The templated `Actor::AddComponent<T>` delegates lifecycle insertion to the existing type-erased overload so both component-add paths share one dispatch and failure policy.

No-throw destruction remains a separate boundary. `World`, `Level`, and Actor destructors invoke shutdown with an internal diagnostics collector, preventing termination while still using the same contained dispatch path. These destructor-local diagnostics are not presented as a recoverable runtime result; callers that need an observable result must use the ordinary lifecycle APIs before destruction.

## Error And State Semantics

- A failed ordinary `OnRegister` leaves the component owned by its Actor but not registered, matching the current engine-owned flag transition. The caller receives the original exception and can decide whether to destroy the owning Actor.
- A failed ordinary Actor `OnBeginPlay` leaves that Actor not begun; the World retains its existing begun state, matching the pre-Track-B public contract.
- End/unregister flags are cleared before invoking user callbacks, so retrying teardown does not invoke the same failing callback twice.
- A committed replacement never changes back to `m_bPublished == false` because of a lifecycle callback failure.
- Pending destruction requested during replacement may remove a newly published Actor at the transaction-tail drain. Its handle then resolves invalid, which is consistent with the callback's explicit destroy request.

## Required Tests

### Destruction reentrancy

- Retirement `OnUnregister` destroys its owning Actor and calls `ProcessPendingDestroy`; prove the callback returns before the component destructor runs, remaining retirement callbacks run, and replacement publishes.
- Activation `OnRegister` performs the same request; prove the callback and outer activation traversal finish before destruction, the pending Actor is removed at the transaction tail, and replacement publishes.
- An ordinary lifecycle callback that requests processing does not destroy its component before `AddComponent` returns; `EndFrame` later removes the pending Actor.
- A teardown callback that makes another pending-destroy request is drained without recursion or a stranded earlier slot.

### Failure visibility

- Ordinary `AddComponent` propagates an `OnRegister` exception.
- Ordinary `BeginPlay` propagates Actor/component begin exceptions.
- Ordinary `EndPlay` propagates Actor/component end exceptions.
- The equivalent replacement registration/unregistration failures remain Warnings, do not become Errors, do not escape, and keep `m_bPublished == true`.
- Destructor paths remain non-throwing.

## Expected Files

- `engine/Runtime/Scene/Public/World.h`
- `engine/Runtime/Scene/Private/World.cpp`
- `engine/Runtime/Scene/Public/Actor.h`
- `engine/Runtime/Scene/Private/Actor.cpp`
- `engine/Runtime/Scene/Public/ActorComponent.h`
- `engine/Runtime/Scene/Private/ActorComponent.cpp`
- `engine/Runtime/Scene/Public/Level.h`
- `engine/Runtime/Scene/Private/Level.cpp`
- `tests/Scene/SceneLifecycleTests.cpp`
- `docs/superpowers/specs/2026-07-17-track-b-closure-hardening-design.md`

## Verification Gates

- Each new regression test is observed failing for the expected reason before production code changes.
- Focused Scene lifecycle and transactional tests pass.
- Complete Debug configure/build and full CTest pass.
- All eight real negative Editor/Sandbox render-failure tests remain green.
- All four real Editor/Sandbox D3D12/NullRHI positive smoke commands retain their exact counters.
- RelWithDebInfo `AntCoreTests` pass.
- `git diff --check` is clean and independent review reports no Critical or Important findings.

All verification is local. No network access, dependency download, push, or remote PR operation is required.
