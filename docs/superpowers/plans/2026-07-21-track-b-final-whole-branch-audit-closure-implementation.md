# Track B Final Whole-Branch Audit Closure Implementation Plan

**Status:** Implemented and verified

**Design:** `docs/superpowers/specs/2026-07-21-track-b-final-whole-branch-audit-closure-design.md`

> **Execution record:** Tasks 1-4, the local Task 5 completion gates, and the final whole-branch merge-readiness review are complete. This plan is retained as the historical execution transcript and closure record.

> **For agentic workers:** REQUIRED SUB-SKILLS: use `superpowers:test-driven-development` for every behavior change, `superpowers:subagent-driven-development` task by task, and `superpowers:requesting-code-review` after every task.

**Goal:** Remove the one Critical and eight Important blockers from the final `5a5b431..e34b8ae` review and close the three adjacent Minors without expanding M9 scope.

**Constraints:** Work only in `G:\AntEngine\.worktrees\m9-foundation-closure`; use `apply_patch`; preserve unrelated changes; no network, push, merge, reset, checkout, or worktree removal. Use local CMake 4.3.2 and clear proxy variables in child build/test processes.

## Task 1: Freeze Replacement Source And Close Handle Publication Gaps

**Modify:**

- `engine/Runtime/Scene/Public/World.h`
- `engine/Runtime/Scene/Private/World.cpp`
- `engine/Runtime/Scene/Private/Actor.cpp`
- `tests/Scene/SceneLifecycleTests.cpp`

### RED

Add focused `[Scene][World][ReplaceContents][OperandSafety]` regressions that prove the audited code fails for:

1. an old retirement callback directly spawning/destroying/flushing the prepared source;
2. an old retirement callback passing that source to a third World's `ReplaceContents`;
3. a retirement-time Spawn handle whose slot is outside the pre-retirement destination extent and aliases a published Actor;
4. reuse of a successfully consumed source making an old staging handle resolve again;
5. a pending-kill staging Actor being registered/begun instead of drained.

Record exact failed assertions/cases before production edits.

### GREEN

- Add a scoped source-in-flight guard and consumed-source state.
- Reject source mutation/consumption throughout the transaction.
- Reconcile staged generations and remaps after retirement without allocation.
- Preserve pending-kill during `SetWorldAndHandle` and request a tail drain.
- Keep `ReplaceContents() noexcept`, existing public signatures, callback diagnostics, ordered handoff, and recycle-capacity invariants.

Run the focused filter, `[DestroyReentrancy]`, `[Transactional]`, and complete `AntSceneTests`. Commit as `fix: freeze scene replacement operands`.

## Task 2: Separate Active Begin Traversal And Clean Failed Component Begin

**Modify:**

- `engine/Runtime/Scene/Public/World.h`
- `engine/Runtime/Scene/Private/World.cpp`
- `engine/Runtime/Scene/Private/Actor.cpp`
- `tests/Scene/SceneLifecycleTests.cpp`
- lifecycle/publication design docs if wording needs precision

### RED

Add focused `[Scene][Lifecycle][FinalAudit]` regressions:

1. fail ordinary Begin, then from a later external registration callback nested-Spawn; prove the nested Actor must not Begin until explicit Begin retry;
2. add a component to an already playing Actor whose register succeeds and owner Begin throws; prove the original exception is visible, cleanup unregister runs once, the component remains owned/unregistered/not begun, and later World shutdown does not duplicate cleanup;
3. make unregister cleanup throw and prove the original owner-Begin exception remains primary.

### GREEN

- Add an exception-safe active-Begin-traversal scope separate from pending intent.
- Gate Spawn auto-Begin on playing or active traversal only.
- On immediate owner-Begin failure, contain unregister cleanup and rethrow the original exception.

Run the new filter, `[FailureRecovery]`, `[FailureVisibility]`, `[DestroyReentrancy]`, `[Transactional]`, and complete `AntSceneTests`. Commit as `fix: close lifecycle retry publication gaps`.

## Task 3: Harden Reflection Identity And Registry Publication

**Modify:**

- `engine/Runtime/Scene/Private/SceneReflection.cpp`
- `engine/Runtime/Reflection/Public/TypeRegistry.h`
- `engine/Editor/AntEditor/Public/EditorContext.h`
- `engine/Editor/AntEditor/Private/EditorContext.cpp`
- `engine/Runtime/Scene/Public/World.h`
- `engine/Runtime/Scene/Private/World.cpp`
- `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- `engine/Editor/AntEditor/Public/EditorInspectorModel.h`
- `engine/Editor/AntEditor/Private/EditorInspectorModel.cpp`
- focused Reflection/Scene/Serialization/Editor tests

### RED

Add regressions for:

1. same catalog name/runtime/factory with a mismatched canonical `TypeId`;
2. a factory returning the wrong dynamic component type;
3. compile-time rejection of `TypeRegistry` move assignment;
4. loading a ScriptComponent into an unbound World and creating a ScriptContext from the adopted registry;
5. mismatched destination/source registries rejecting before mutation;
6. failed public `InstantiateDocument` returning an empty remap;
7. an unregistered dynamic component producing an explicit Inspector diagnostic.

### GREEN

- Store and validate catalog `TypeId`; validate factory results.
- Delete `TypeRegistry` move assignment and remove the mutable Editor registry accessor.
- Make registry adoption/mismatch validation part of replacement preparation and commit before activation.
- Clear failed instantiation remaps.
- Add an Inspector row diagnostic/placeholder without adding new editing UI.

Run `AntReflectionTests`, `AntSceneTests`, `AntSerializationTests`, `AntScriptTests`, and `AntEditorTests`. Commit as `fix: preserve frozen reflection identity`.

## Task 4: Make Resize Smoke Exercise Backend Resize

**Modify:**

- `programs/AntEditor/src/AntEditorListener.h`
- `programs/AntEditor/src/AntEditorRunMode.h`
- `programs/Sandbox/src/Main.cpp`
- `programs/Sandbox/src/SandboxRunMode.h`
- associated CMake/test files

### RED

Update run-mode/source/behavior expectations first so the audited five-frame same-extent path fails. Require six bounded frames and exact resize counters `suspended=2`, `applied=2`, `presented=4`.

### GREEN

Run the `960x540 -> zero -> zero -> 1280x720 -> render -> render` sequence in Editor and Sandbox. Preserve ordinary window-resize behavior and existing render-smoke output authority.

Run focused run-mode tests, `AntEditorD3D12ResizeSmoke`, `AntSandboxNullRHIResizeSmoke`, renderer resize tests, and relevant D3D12 RHI tests. Commit as `test: exercise real backend resize recovery`.

## Task 5: Documentation, Completion Gates, And Final Review

- Amend the new design and this plan to `Implemented and verified` with commits, RED/GREEN evidence, exact test counts, process counters, and review outcomes.
- Cross-reference the closure from the Track B, lifecycle, and publication designs without deleting historical evidence.
- Run complete Debug configure/build and CTest, focused suites, eight negative process tests, four direct positive render smokes, both resize smokes, RelWithDebInfo `AntCoreTests`, and static hygiene.
- Request a new read-only whole-branch review of `git merge-base master HEAD..HEAD`. Fix every Critical/Important finding within this written scope before claiming completion.
- Commit documentation as `docs: close final Track B audit`.
- Leave the branch/worktree intact; do not merge or push without explicit user authorization.

## Execution Record

### Task 1 - replacement operands and handles

- Commits: `5298246`, followed by review amendment `c35ed74`.
- RED: initial OperandSafety `5/5` cases failed with `19/38` failed assertions; the amendment RED had `4/7` cases and `11/65` assertions fail.
- GREEN: OperandSafety `65/7`, DestroyReentrancy `32/4`, Transactional `290/9`.
- Review: the first review's two Important findings and one Minor test-specificity finding were closed in `c35ed74`; final re-review reported no Critical, Important, or Minor finding.

### Task 2 - Begin retry and component publication

- Commit: `a7f06ca`.
- RED: Lifecycle FinalAudit `3/3` cases failed with `4/31` failed assertions.
- GREEN: Lifecycle FinalAudit `31/3`, FailureRecovery `111/1`, FailureVisibility `122/2`, DestroyReentrancy `32/4`, Transactional `290/9`.
- Review: independent task review reported no Critical, Important, or Minor finding.

### Task 3 - reflection and registry identity

- Commit: `5e44ff0`.
- RED: all seven new FinalAudit regressions failed at the intended boundaries. Reflection ran `2` assertions in `1` case with `1` failed assertion; combined Scene ran `51` assertions in `6` cases with `12` failed assertions across `3` failed cases; Serialization ran `17` assertions in `2` failed cases with `5` failed assertions; Editor ran `9` assertions in `1` failed case with `2` failed assertions.
- GREEN: Reflection FinalAudit `2/1`, combined Scene FinalAudit `55/6`, Serialization FinalAudit `17/2`, Editor FinalAudit `12/1`; complete Reflection `174/8`, Scene `831/63`, Serialization `460/28`, Script `42/5`, and Editor `645/60`.
- Review: one Important Inspector-consumption gap and one Minor creation-guard coverage gap were fixed; final re-review reported no finding.

### Task 4 - real resize recovery

- Commit: `bddd6ba`.
- RED: the five-frame Editor and Sandbox implementations failed `2/4` and `2/5` observed assertions. The first integrated process run then failed because `ResizeSmokeResult` collided with the authoritative `SmokeResult` token; its source regression failed Editor `1/20` and Sandbox `1/21`. A later review-driven Sandbox max-frame regression failed `1/22` and proved the explicit non-default input was ignored.
- GREEN: complete Editor passed `662/60`, complete Sandbox `148/23`, Renderer resize `35/4`, D3D12 resize `13/4`, complete Renderer `573/52`, and complete D3D12 RHI `363/57`. Ordinary render processes passed `4/4`; Editor D3D12 and Sandbox NullRHI resize processes passed `2/2`, each with `suspended=2 applied=2 presented=4`. Final re-review reported no Critical, Important, or Minor finding.

### Task 5 - fresh local completion gates

At `bddd6ba`, Debug configure and the complete build succeeded; Debug CTest passed `47/47`; the eight negative real processes passed `8/8`; the four ordinary positive render smokes passed `4/4`; both resize processes passed `2/2`; and RelWithDebInfo `AntCoreTests` passed `1/1`. The fresh focused results were OperandSafety `65/7`, Lifecycle FinalAudit `31/3`, FailureRecovery `111/1`, FailureVisibility `122/2`, DestroyReentrancy `32/4`, Transactional `290/9`, Reflection FinalAudit `2/1`, Serialization FinalAudit `17/2`, and Editor FinalAudit `12/1`. Static diff/status hygiene was clean.

The independent docs/spec review initially reported one Important stale Begin-condition sentence and two Minor evidence/rendering gaps. All three were corrected, and read-only re-review reported no remaining Critical, Important, or Minor finding.

After the documentation closure at `d523e51`, a fresh independent read-only whole-branch review inspected `5a5b4316c3820309894a3055a651830fd322d78d..d523e519342ae8e14f2f3df51024a0f397079a56`. It reported no Critical, Important, or Minor finding and concluded **Ready to merge**. The reviewer did not rerun builds or processes; it independently inspected the live code, tests, and documentation against the supplied final-HEAD execution evidence.

## Related Records

- [Final closure design](../specs/2026-07-21-track-b-final-whole-branch-audit-closure-design.md)
- [Track B closure design](../specs/2026-07-17-track-b-closure-hardening-design.md)
- [Lifecycle hardening design](../specs/2026-07-20-scene-lifecycle-destruction-and-failure-design.md)
- [Publication atomicity design](../specs/2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md)
