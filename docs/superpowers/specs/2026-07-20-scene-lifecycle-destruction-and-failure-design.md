# Scene Lifecycle Destruction And Failure Hardening Design

**Date:** 2026-07-20
**Status:** Implemented and verified
**Revision:** 4 - final Begin-retry publication semantics
**Scope:** Close the post-Track-B lifecycle destruction reentrancy and ordinary-path failure-observability regressions.

## Context

Track B made committed `World::ReplaceContents` lifecycle failures non-fatal and reportable through `SceneLifecycleDiagnostics`. The post-closure audit identified two blocking follow-up findings:

1. A user lifecycle callback could call `DestroyActor` followed by `ProcessPendingDestroy`. The audited implementation immediately cleared the Actor and its components while one of those objects was still executing, then the outer lifecycle traversal resumed through freed storage.
2. The diagnostics work caught every lifecycle exception. When no diagnostics collector was supplied by ordinary `AddComponent`, `BeginPlay`, or `EndPlay` paths, the exception was silently discarded even though no result or log told the caller that lifecycle initialization failed.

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

The same callback-depth invariant also guards whole-World replacement. `ReplaceContents` rejects an ordinary callback-time request before preparation or publication with `cannot replace a World during a lifecycle callback`. The destination and staging Worlds remain unchanged, so replacement cannot bypass pending-destroy deferral by clearing the callback-owning storage directly.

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

No-throw destruction remains a separate boundary. `World`, `Level`, Actor, and ActorComponent destructors invoke shutdown with an internal diagnostics collector, preventing termination while still using the same contained dispatch path. These destructor-local diagnostics are not presented as a recoverable runtime result; callers that need an observable result must use the ordinary lifecycle APIs before destruction.

### Resumable aggregate transitions

Direct exception propagation means a World transition may stop after some Actor or component callbacks have completed. The aggregate state therefore distinguishes fully playing from begin-pending and end-pending:

- An ordinary Begin failure leaves the World non-playing and begin-pending. Tick and external spawn auto-begin remain disabled. A later `BeginPlay` resumes traversal; successful Actor/component callbacks are skipped by their per-object flags, while the failed and not-yet-visited callbacks run.
- The first End attempt immediately makes the World non-playing and end-pending. If a callback throws, a later `EndPlay` resumes unfinished teardown. Component teardown flags are cleared before callbacks, so successful and throwing teardown callbacks are not repeated; later components, the Actor callback, and later Actors still run.
- Active lifecycle callbacks cannot recursively enter `BeginPlay` or `EndPlay` on the same World.
- Destruction completes either pending transition with an internal collector. Replacement treats begin-pending as resume-play intent, treats end-pending as stopped intent, and completes old-World teardown before handoff.

Actor state follows the same cursor model. A successful Actor `OnBeginPlay` is not repeated when a later component begin fails, but component traversal is revisited. Actor end-pending remains set across component failure and clears immediately before Actor `OnEndPlay`, preventing a throwing Actor teardown callback from running twice.

## Error And State Semantics

- A failed ordinary `AddComponent` on an existing Actor leaves the component owned by that Actor but not registered, matching the current engine-owned flag transition. The caller receives the original exception and can decide whether to destroy the owning Actor. This ordinary ownership rule does not describe constructor-populated registration or immediate Begin failure inside `World::SpawnActor`; that publication transaction is withdrawn atomically by the later follow-up below.
- A failed ordinary Actor `OnBeginPlay` leaves that Actor not begun and the World non-playing with resumable begin intent.
- A failed ordinary component begin leaves the Actor callback completed but the World non-playing; retry revisits component traversal without duplicating successful callbacks.
- End/unregister flags are cleared before invoking user callbacks. World/Actor end-pending cursors allow retry to reach unfinished teardown without invoking the same successful or failing callback twice.
- A committed replacement never changes back to `m_bPublished == false` because of a lifecycle callback failure.
- Pending destruction requested during replacement may remove a newly published Actor at the transaction-tail drain. Its handle then resolves invalid, which is consistent with the callback's explicit destroy request.

## Required Tests

### Destruction reentrancy

- Retirement `OnUnregister` destroys its owning Actor and calls `ProcessPendingDestroy`; prove the callback returns before the component destructor runs, remaining retirement callbacks run, and replacement publishes.
- Activation `OnRegister` performs the same request; prove the callback and outer activation traversal finish before destruction, the pending Actor is removed at the transaction tail, and replacement publishes.
- An ordinary lifecycle callback that requests processing does not destroy its component before `AddComponent` returns; `EndFrame` later removes the pending Actor.
- A teardown callback that makes another pending-destroy request is drained without recursion or a stranded earlier slot.
- An ordinary callback-time `ReplaceContents` request is rejected before mutation; the destination survives and the same staging World can be published later at a safe boundary.

### Failure visibility

- Ordinary `AddComponent` propagates an `OnRegister` exception.
- Ordinary `BeginPlay` propagates Actor/component begin exceptions.
- Ordinary `EndPlay` propagates Actor/component end exceptions.
- The equivalent replacement registration/unregistration failures remain Warnings, do not become Errors, do not escape, and keep `m_bPublished == true`.
- Destructor paths remain non-throwing.
- Begin/End failures leave resumable aggregate state: Tick stays disabled between attempts, completed callbacks are not duplicated, and unfinished callbacks are reached on retry.
- Reentrant Begin/End calls from inside callbacks do not recurse.
- Partial-Begin destruction and partial-Begin/partial-End replacement preserve the documented teardown and resume-play intent.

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

## Implementation And Verification Evidence

Verified locally on 2026-07-20 at implementation head `7103e50`:

- `2d6470d` - deferred physical destruction across lifecycle callbacks and added iterative pending-destroy draining.
- `862b6f8` - rejected callback-time `ReplaceContents` before mutation or publication.
- `5baaa52` - restored ordinary lifecycle exception propagation while retaining replacement/destructor collectors.
- `e672259` - added resumable World/Actor Begin and End state after ordinary failures.
- `7103e50` - added direct recovery-boundary tests for lifecycle reentrancy, partial-Begin destruction, and partial-Begin/partial-End replacement.

The implementation followed RED/GREEN regression cycles for destruction reentrancy, callback-time replacement, ordinary failure visibility, and aggregate transition recovery. Final focused Scene results were:

- `[FailureRecovery]`: `111` assertions in `1` test case.
- `[FailureVisibility]`: `122` assertions in `2` test cases.
- `[DestroyReentrancy]`: `32` assertions in `4` test cases.
- `[Transactional]`: `70` assertions in `6` test cases.
- Complete `AntSceneTests`: `483` assertions in `47` test cases.

Final completion gates on the same head:

- `windows-vs2026` configure and the complete Debug build succeeded.
- Full Debug CTest passed `45/45`.
- The focused real-process negative matrix passed `8/8` across AntEditor and AntSandbox `sync-world`, `viewport-allocation`, `graph-execution`, and `submit` failures.
- Positive real-process smoke counters were exact:
  - AntEditor D3D12 validation-required: `frames=3 presented=3 draws=6 passes=6`.
  - AntEditor NullRHI: `frames=3 presented=3 draws=6 passes=3`.
  - AntSandbox D3D12 validation-required: `frames=3 presented=3 draws=6 passes=3`.
  - AntSandbox NullRHI: `frames=3 presented=3 draws=6 passes=3`.
- RelWithDebInfo `AntCoreTests` passed `1/1`.
- `git diff --check` passed and the implementation worktree was clean before this evidence-only update.
- Task-scoped destruction and failure-policy reviews reported no Critical, Important, or Minor findings after amendments.
- Final independent review of `6cc37a6..7103e50` reported no Critical or Important code findings and assessed the range `Ready to merge`. Its only Minor finding was the stale failure-state sentence corrected in this revision.

## 2026-07-21 Actor Publication Atomicity Follow-up

A subsequent publication-boundary audit found that the ordinary failure policy above was insufficient for an Actor being created by `World::SpawnActor`: `Level::AddActor` had already published the Actor before constructor-added component registration or an immediate running-World Begin callback could throw. The caller received no handle, but the Actor, count, and potentially observed callback handle remained live. The same audit found an allocation window in replacement-tail recycling and typed pending-kill construction occurring before rejection.

The follow-up in [Scene Publication Atomicity And Recycle Capacity Design](2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md) establishes the distinction explicitly:

- An ordinary `AddComponent` failure on an already-owned Actor remains caller-visible and leaves that supplied component owned by the existing Actor.
- Registration failure from constructor-added components, or immediate Begin failure, while `World::SpawnActor` is publishing a new Actor now triggers a no-throw rollback. The failed Actor is removed, the Actor count is restored, and any handle observed by callbacks is invalidated by advancing the slot generation before the original exception is rethrown.
- Successful nested callback spawns remain owned by the World; rollback is scoped to the failed Actor and does not attempt to undo arbitrary user side effects.

Implementation commits were `7c4b3d2`, `1f0dd70`, `2c59145`, and mutation-coverage closure `4a6f689`. At `4a6f689`, focused Spawn Transactional tests passed `220` assertions in `3` cases, rollback Mutation passed `205` in `1`, pending-kill rejection passed `12` in `1`, and full Scene passed `711` in `50`. Complete Debug CTest passed `47/47`, the real negative process matrix passed `8/8`, all four positive smoke counters remained exact, and RelWithDebInfo `AntCoreTests` passed `1/1`. The full implementation review found no Critical or Important issues and three Minor proof/documentation gaps; `4a6f689` closed all three with mutation evidence and its tests-only review reported no findings. No later whole-branch review is claimed in this follow-up record.

## 2026-07-21 Final Begin-Retry Follow-up

Commit `a7f06ca` makes the aggregate-state rule above unambiguous: an ordinary Actor `OnBeginPlay` failure leaves that Actor **not begun**, leaves the World **non-playing**, and preserves only pending retry intent. Pending intent is not active traversal, so a nested Actor spawned from an unrelated later registration callback is not auto-begun before an explicit `BeginPlay` retry. This supersedes any interpretation that a failed ordinary Actor callback leaves the Actor begun or the World playing.

The same follow-up contains immediate component-Begin failure after successful registration: unregister cleanup runs once through contained diagnostics, the component remains owned but unregistered and not begun, and the original Begin exception stays primary even if cleanup throws. Lifecycle FinalAudit passed `31` assertions in `3` cases; FailureRecovery passed `111/1`, FailureVisibility `122/2`, DestroyReentrancy `32/4`, and Transactional `290/9`. Independent task review reported no finding.

The broader replacement, reflection, and real-resize closure is recorded in [Track B Final Whole-Branch Audit Closure Design](2026-07-21-track-b-final-whole-branch-audit-closure-design.md) and its [implementation plan](../plans/2026-07-21-track-b-final-whole-branch-audit-closure-implementation.md). That closure has verified local gates at `bddd6ba`; the final read-only review of `5a5b431..d523e51` reported no Critical, Important, or Minor finding and concluded Ready to merge.
