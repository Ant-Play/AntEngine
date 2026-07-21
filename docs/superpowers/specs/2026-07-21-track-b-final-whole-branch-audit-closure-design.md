# Track B Final Whole-Branch Audit Closure Design

**Date:** 2026-07-21

**Status:** Implemented and verified

**Revision:** 3 - final whole-branch review closure

**Merge readiness:** Ready to merge

**Scope:** Close the finite blocker set found by the read-only review of `5a5b431..e34b8ae` without expanding M9 into later editor, renderer, or RHI milestones.

## Context

The first final whole-branch review found one Critical and eight Important issues that remain inside the written Track B contracts. Passing tests at `e34b8ae` do not close these paths because the missing cases are adversarial publication, lifecycle-retry, frozen-registry, and real-backend proof boundaries.

The closure is deliberately finite. It fixes:

1. replacement-source mutation or consumption after preparation;
2. handle aliasing caused by retirement-time slot growth;
3. stale staging-handle reuse after a successful handoff;
4. pending-kill staging Actors being resurrected;
5. Begin retry intent being confused with active Begin traversal;
6. immediate component Begin failure leaving a registered, unreachable component;
7. reflection catalog reuse accepting an incompatible canonical `TypeId` or factory result;
8. move assignment invalidating pointers published by a frozen `TypeRegistry`;
9. a D3D12 resize smoke that restores to the unchanged initial extent.

The adjacent review Minors are also closed: failed public instantiation returns no partial remap, registry binding is adopted or rejected atomically, and Inspector snapshots expose an explicit diagnostic for unregistered dynamic component types.

## Boundaries

This follow-up does not add full Inspector UI command routing, document transactions, mirrored-transform rasterizer PSOs, minimized-window scheduler throttling, a new memory allocator, a generic scene-size performance budget, or M11 serialization features. The original Task 14 absolute `1e-8` singular threshold and Task 12 stale-command retention remain the written M9 contracts and are not silently redefined here.

All work remains local to `G:\AntEngine\.worktrees\m9-foundation-closure`. No network, dependency download, push, merge, or worktree removal is part of this closure.

## Replacement Operand And Handle Semantics

### Source freeze

`World::ReplaceContents(World&& source)` treats both Worlds as transaction operands. A scoped, no-allocation source-in-flight flag is established before any preparation and remains active through retirement, handoff, activation, retired-storage cleanup, and the transaction-tail destroy drain.

While the flag is active:

- the source cannot be consumed by another `ReplaceContents` call;
- source `SpawnActor`, `DestroyActor`, and pending-destroy processing cannot mutate Actor storage;
- mutable source resolution is unavailable, and pre-held source Actor pointers cannot add components;
- the destination retains its existing replacement-in-progress protection;
- every early preparation failure releases the source flag without changing the destination.

An attempted mutation from a lifecycle callback may fail or throw through the existing callback-diagnostics boundary, but it cannot consume or alter the prepared source.
Const source queries remain available. The freeze covers engine-owned Actor and
component structure required by prepared remaps and warning capacity; arbitrary
private state changed by user callbacks is not transactionally rolled back.

### Generation reconciliation

Retirement callbacks may legitimately grow the old destination while lifecycle dispatch is suppressed. Therefore staged generations and published remaps are finalized only after retirement callbacks finish, using the destination's then-current slot generations. The remap vector and source slot extent are fully allocated before publication; post-retirement reconciliation only performs bounded, non-allocating writes.

This makes every handle issued by a retirement-time Spawn stale after handoff, including handles for slot indices that did not exist during initial preparation.
A destination-owned fresh-slot generation stream persists across replacement,
advances for every newly appended slot, and wraps without producing zero. It
therefore also protects retirement-only indices beyond both prepared operands
when those indices are appended again later.

### Consumed source

A successful replacement source is explicitly consumed. It remains destructible and query-safe, but cannot be used for Actor mutation or as another replacement operand. This prevents the source from recreating default slot generations and making old staging handles resolve to unrelated Actors.

### Pending-kill handoff

Rebinding an Actor never clears pending-kill state. Preparation records whether the source contains pending-kill Actors. They are not registered or begun after handoff and are drained at the transaction tail. Any returned published remap for such an Actor is already invalid when `ReplaceContents` returns, matching explicit destroy intent.

## Lifecycle Failure Semantics

`m_bBeginPlayPending` remains resumable intent. A separate scoped active-Begin-traversal flag represents the interval in which `Level::BeginPlay` is actually executing and is restored during exception unwind. Spawn auto-Begin is permitted only for an already playing World or an actively traversing Begin; it is disabled between failed attempts.

For `Actor::AddComponent` in a playing World:

- registration failure remains caller-visible and leaves the owned component unregistered;
- if registration succeeds but immediate owner Begin throws, cleanup dispatches unregister through a zero-capacity diagnostics collector so cleanup failure cannot replace the original exception;
- the component remains owned but is unregistered and not begun;
- the original Begin exception is rethrown.

## Reflection And Registry Semantics

Each component catalog entry stores the canonical reflected `TypeId`, runtime `type_index`, and factory. Reuse requires all three to match. Creation also verifies that the selected registry entry has the same canonical `TypeId` and that a non-null factory result has the exact registered dynamic type before returning it to Serialization.

`TypeRegistry` remains movable by construction for value composition, but move assignment is deleted. A frozen application registry therefore cannot be overwritten and invalidate published `TypeInfo*` values. `EditorContext` exposes only a const registry accessor after composition.

World registry binding participates in replacement preparation:

- a null destination adopts a non-null source binding at commit before activation;
- equal bindings are preserved;
- two different non-null bindings reject before destination mutation;
- a failed publication leaves the original destination binding unchanged.

`SceneSerializer::LoadWorld` continues binding its staging World to the supplied registry, so public unbound destinations adopt it and mismatched destinations reject deterministically.

## Real Resize Proof

The resize smoke must force at least one changed non-zero D3D12 extent. Both applications run a bounded six-frame sequence:

1. request `960x540` and render;
2. request zero and suspend;
3. remain zero and suspend;
4. restore to `1280x720` and render;
5. render;
6. render and validate.

Expected counters are two suspended frames, two applied non-zero resizes, and four completed/presented frames. Because the first resize differs from the initial `1280x720`, D3D12 must execute its synchronization, buffer release, `ResizeBuffers`, RTV recreation, and depth resize path.

## Adjacent Minor Closure

- `InstantiateDocument` clears outward remaps on every failure while leaving caller-owned staging explicitly disposable.
- Inspector component rows carry a diagnostic string and a visible placeholder when runtime component metadata is absent.
- The implementation plan is historical execution syntax; completion evidence, not unchecked boxes, is authoritative until final closure updates it.

## Acceptance

Each implementation batch begins with a focused failing regression on `e34b8ae`, then passes its focused suite and an independent read-only task review. Final closure requires:

- complete Debug configure/build;
- complete Debug CTest;
- focused Scene, Serialization, Reflection, Editor, Renderer, and resize process gates;
- the eight real negative Editor/Sandbox frame-stage processes;
- four positive Editor/Sandbox D3D12/NullRHI render smokes;
- D3D12 and NullRHI resize smokes with the new exact counters;
- RelWithDebInfo `AntCoreTests`;
- `git diff --check`, clean status, and a fresh whole-branch review with no Critical or Important findings.

## Implementation And TDD Evidence

The finite implementation landed in five reviewable commits:

- `5298246` froze replacement operands, reconciled published generations, consumed successful sources, and drained pending-kill staging Actors;
- `c35ed74` closed the Task 1 review findings by preserving fresh-slot generation history beyond both prepared extents and rejecting structural mutation through mutable resolution or pre-held Actors;
- `a7f06ca` separated active Begin traversal from retry intent and contained immediate component-Begin cleanup failures;
- `5e44ff0` preserved reflection identity, registry publication, failed-remap, and Inspector diagnostic contracts;
- `bddd6ba` made Editor D3D12 and Sandbox NullRHI resize recovery exercise the six-frame changed-extent protocol.

The corresponding RED/GREEN cycles were observed before accepting production behavior:

- Task 1 began with `5/5` failing OperandSafety cases and `19/38` failed assertions. Its review amendment began with `4/7` failing cases and `11/65` failed assertions. Restored production passed `65` assertions in `7` cases; final task review reported no Critical, Important, or Minor finding.
- Task 2 began with `3/3` failing Lifecycle FinalAudit cases and `4/31` failed assertions. Restored production passed `31/3`; independent task review reported no finding.
- Task 3 began with all seven new FinalAudit regressions failing at their intended boundaries: Reflection ran `2` assertions in `1` case with `1` failed assertion; combined Scene ran `51` assertions in `6` cases with `12` failed assertions across `3` failed cases; Serialization ran `17` assertions in `2` failed cases with `5` failed assertions; Editor ran `9` assertions in `1` failed case with `2` failed assertions. Restored production passed Reflection `2/1`, combined Scene FinalAudit `55/6`, Serialization `17/2`, and Editor `12/1`. The first review found one Important display-consumption gap and one Minor direct-guard coverage gap; both were fixed, and re-review reported no finding.
- Task 4 first failed the Editor and Sandbox six-frame/source expectations at `2/4` and `2/5` failed assertions. The result-token regression then failed Editor `1/20` and Sandbox `1/21`; independent review later produced a Sandbox max-frame RED at `1/22`. Restored production passed complete Editor `662/60`, complete Sandbox `148/23`, Renderer resize `35/4`, D3D12 resize `13/4`, complete Renderer `573/52`, complete D3D12 RHI `363/57`, ordinary render processes `4/4`, and resize processes `2/2`. Final re-review reported no Critical, Important, or Minor finding and marked the task ready.

## Fresh Local Completion Evidence

The controller reran the completion matrix at `bddd6ba` on 2026-07-21:

- `windows-vs2026` Debug configure and complete build succeeded; full Debug CTest passed `47/47`.
- Focused Scene results were OperandSafety `65/7`, Lifecycle FinalAudit `31/3`, FailureRecovery `111/1`, FailureVisibility `122/2`, DestroyReentrancy `32/4`, and Transactional `290/9`, expressed as `assertions/cases`.
- Focused cross-subsystem results were Reflection FinalAudit `2/1`, Serialization FinalAudit `17/2`, and Editor FinalAudit `12/1`.
- The eight real Editor/Sandbox negative frame-stage processes passed `8/8`.
- The four ordinary positive Editor/Sandbox D3D12/NullRHI render smokes passed `4/4` with their established authoritative counters.
- Both resize processes passed `2/2`: AntEditor D3D12 and AntSandbox NullRHI each reported exactly `suspended=2 applied=2 presented=4`. Their authoritative render records remained Editor `frames=4 presented=4 draws=8 passes=8` and Sandbox `frames=4 presented=4 draws=8 passes=4`.
- RelWithDebInfo `AntCoreTests` passed `1/1`; `git diff --check` and branch-status hygiene were clean.

This evidence verifies the implementation and local gates. Merge readiness is established separately by the final whole-branch review below rather than inferred from test results alone.

An independent docs/spec review of this closure record initially found one Important stale Begin-condition sentence in the prior publication design and two Minor evidence/rendering gaps. The sentence and both documentation gaps were corrected; read-only re-review reported no remaining Critical, Important, or Minor finding. This documentation review was distinct from, and did not substitute for, the final whole-branch code review.

## Final Whole-Branch Review

After the documentation closure at `d523e51`, a fresh independent read-only review inspected the exact range `5a5b4316c3820309894a3055a651830fd322d78d..d523e519342ae8e14f2f3df51024a0f397079a56`. It rechecked the original one Critical and eight Important blockers, the adjacent Minor closures, their non-vacuous regressions, and the complete Track B contract. The review reported no Critical, Important, or Minor finding and concluded **Ready to merge**.

The reviewer did not rerun builds, tests, configuration, or runtime processes. It independently inspected the live diff, source, tests, and documentation and treated the final-HEAD execution matrix above as supplied verification evidence.

## Related Records

- [M9 Track B Closure Hardening Design](2026-07-17-track-b-closure-hardening-design.md)
- [Scene Lifecycle Destruction And Failure Hardening Design](2026-07-20-scene-lifecycle-destruction-and-failure-design.md)
- [Scene Publication Atomicity And Recycle Capacity Design](2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md)
- [Final Whole-Branch Audit Closure Implementation Plan](../plans/2026-07-21-track-b-final-whole-branch-audit-closure-implementation.md)
