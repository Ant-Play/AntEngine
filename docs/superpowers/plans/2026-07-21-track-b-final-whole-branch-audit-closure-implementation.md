# Track B Final Whole-Branch Audit Closure Implementation Plan

**Status:** In progress  
**Design:** `docs/superpowers/specs/2026-07-21-track-b-final-whole-branch-audit-closure-design.md`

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

