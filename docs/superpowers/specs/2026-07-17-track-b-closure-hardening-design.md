# M9 Track B Closure Hardening Design

**Date:** 2026-07-17
**Status:** Implemented and verified
**Revision:** 6 - final whole-branch audit closure cross-reference
**Scope:** Close the three Track B audit gaps in Task 8, Task 11, and Task 15, then record the post-closure lifecycle and Actor-publication follow-ups.

## Context

The first Track B pass is green at the existing unit/integration and positive smoke layers, but the external completion-gate review found three semantic gaps:

1. `World::ReplaceContents` mutates the destination before all fallible publication work is complete, so a publication exception can leave a partially replaced World.
2. AntEditor and AntSandbox freeze registries containing Asset and Scene types, but not Script types; `ScriptComponent` therefore is not proven to consume the same process-owned frozen registry.
3. Renderer and EngineLoop failure tests use in-process hooks/fakes, while no real AntEditor/AntSandbox process proves the negative smoke contract.

This design treats those findings as blocking. Existing green tests remain useful regression evidence, but are not sufficient for Track B completion.

## Goals

- Every rejected scene load (`m_bPublished == false`) leaves the destination World's actor/component contents, handles, generations, play state, and lifecycle state unchanged.
- A successful scene replacement publishes once, preserves the established handle-remap contract, and does not duplicate lifecycle callbacks.
- Scene publication never has the old and new Worlds normally registered/playing at the same time.
- Callers can distinguish rejection from a committed replacement that completed with lifecycle warnings.
- Each executable owns exactly one mutable-during-composition, frozen-before-use `TypeRegistry` containing Asset, Scene, and Script metadata.
- Script contexts created from runtime `ScriptComponent` instances resolve that exact process registry without a second registry or global fallback.
- Real AntEditor and AntSandbox processes prove every renderer-stage failure exits nonzero, emits exactly one authoritative failure record, and includes the stage diagnostic.
- Existing positive D3D12/Null RHI smoke behavior remains unchanged.

## Non-goals

- A general multi-system transaction framework or rollback of arbitrary external side effects produced by user lifecycle callbacks.
- UE-style package/linker/reflection infrastructure.
- A global service locator for reflection state.
- A general-purpose production fault-injection interface.

## Options Considered

### Option A: Patch each call site locally

Catch exceptions around `ReplaceContents`, add Script registration independently in each executable, and add one generic failing smoke case.

This is small, but it cannot restore a World already mutated by publication, preserves registry-composition drift, and does not prove all renderer failure stages. It does not satisfy the completion gates.

### Option B: Targeted closure boundaries

Give scene publication a deferred-lifecycle staging path and an ordered no-allocation handoff, centralize runtime reflection composition, bind the registry through World ownership, and expose a smoke-only stage-failure selector exercised by process tests.

This directly closes the audited gaps while keeping changes within the existing module boundaries. This is the selected option.

### Option C: Broad foundation redesign

Introduce a generic transaction journal, a universal dependency-injection container, and type-erased reflected construction in one pass.

That could remove more historical debt, but it expands Track B into M10/M11-scale architecture work and adds unnecessary risk to a closure pass.

## Design 1: Transactional Scene Publication

### Publication phases

`SceneSerializer` will instantiate into a staging World created with deferred lifecycle. Actors and components receive ownership and staging handles, but staging does not dispatch `OnRegister`, `BeginPlay`, `EndPlay`, or `OnUnregister`. This removes the current register/unregister churn before publication.

`World::ReplaceContents` will then use explicit phases with one result object carrying the publication state, complete handle remap, and lifecycle diagnostics.

1. **Prepare in staging.** Build the final actor-slot layout, free-slot list, destination handles, generation values, and handle-remap vector entirely in the deferred staging World. All vector growth, validation, and other fallible allocation happens here. The destination is not touched.
2. **Accept or reject.** If preparation fails, return `m_bPublished == false` with an Error diagnostic. Once preparation succeeds, publication is committed conceptually: later lifecycle exceptions cannot turn the result back into a rejected load.
3. **Retire the old World.** If it was playing, dispatch old `EndPlay`, then unregister all old components. Dispatch is exception-contained per object and continues draining after a callback throws.
4. **Perform the no-throw handoff.** Swap the prebuilt level storage, rebind actor World pointers/handles, and install the prebuilt free-slot/remap state using operations that do not allocate or invoke callbacks.
5. **Activate the new World.** Register new components and, if the destination was playing before replacement, dispatch new `BeginPlay`. Dispatch is exception-contained per object.
6. **Destroy retired storage.** Clear the old storage without repeating lifecycle callbacks; its engine lifecycle flags were already transitioned in phase 3.

The required normal-path ordering is therefore:

```text
old EndPlay -> old Unregister -> storage handoff -> new Register -> new BeginPlay
```

The engine remains single-threaded across these phases, so no frame/tick observes the handoff window. There is no interval in which both Worlds are normally registered or playing. Lifecycle dispatch clears or establishes engine-owned state deterministically and captures callback exceptions. Arbitrary external side effects implemented inside a throwing callback remain outside the transaction boundary, as stated in the non-goals.

Retirement temporarily suppresses immediate lifecycle dispatch for actors or components created by old-World callbacks. Those additions remain lifecycle-silent and are destroyed with the retired storage, so a reentrant spawn cannot recreate old/new resource overlap. A separate replacement-in-progress guard spans retirement, handoff, activation, and retired-storage destruction; recursive `ReplaceContents` calls from either retirement or activation callbacks are rejected before they can invalidate the callback currently on the stack.

There is deliberately no rollback after lifecycle handoff begins. Re-registering and re-beginning the old World would duplicate lifecycle events and still could not roll back arbitrary external callback effects. Instead, the result contract distinguishes a rejected load from a committed load with lifecycle warnings.

Retirement dispatch clears the corresponding engine lifecycle flag before invoking a callback, so a throwing `EndPlay` or `OnUnregister` is not invoked again during destruction. Activation records a registered/begun state only after its callback returns successfully; a component whose registration fails is not sent `BeginPlay`. Each Level loop catches per-object failures and continues with the remaining actors/components.

### Error propagation

- `SceneLoadResult` gains `bool m_bPublished = false`.
- `SerializationDiagnostics` gains an `AddWarning` helper so post-commit lifecycle problems cannot accidentally be reported as Errors.
- Parse, validation, instantiation, or preparation rejection returns `m_bPublished == false`, at least one Error diagnostic, an empty remap, and an untouched destination World.
- Once lifecycle handoff starts, the returned result is `m_bPublished == true`; its remap describes the installed World.
- Old-World retirement and new-World activation exceptions are contained and added with `Warning` severity. They do not make `SerializationDiagnostics::HasErrors()` true and do not retroactively convert a committed replacement into a rejection.
- If allocation fails while converting a post-commit lifecycle warning, `LoadWorld` remains no-throw and increments a numeric dropped-diagnostic count instead of changing the publication result.
- All `LoadWorld` callers branch on `m_bPublished` when deciding whether the destination changed. They must not infer publication from `HasErrors()` alone.
- World/Level destruction must not allow lifecycle exceptions to escape.

### Required tests

- Every pre-publication rejection preserves an exact snapshot of the old World, including actor handles/generations and play/lifecycle state, and reports `m_bPublished == false`.
- A resource-owning test component registers a unique key in a test registry. Replacing an old and new component with the same key must produce the exact ordered trace `old EndPlay`, `old Unregister`, `new Register`, `new BeginPlay`, and the registry's peak owner count must remain one.
- Deferred staging dispatches no lifecycle callback before publication; a valid replacement invokes each old/new callback exactly once at the established boundary.
- A callback that throws after releasing its test resource cannot terminate the process or stop remaining cleanup. The result reports `m_bPublished == true`, retains the new World, contains a Warning, and has no Error diagnostics.
- A valid replacement still remaps every serialized actor reference.
- Existing parse, setter, unresolved-reference, duplicate-ID, and successful replacement tests remain green.

## Design 2: One Frozen Runtime Reflection Composition

### Composition API

The Script module will expose the top-level runtime composition function because it already sits above Reflection, Asset, and Scene in the dependency graph:

```text
RegisterRuntimeReflection(TypeRegistry&)
  -> RegisterAssetReflection
  -> RegisterSceneReflection
  -> RegisterScriptReflection
```

`RegisterScriptReflection` adds Script metadata, including `ScriptComponent`, before the caller freezes the registry. Core reflection primitives are intrinsic to `TypeRegistry`/`PropertyValue`; there is no separate set of Core engine types to register.

AntEditor and AntSandbox will both use this same composition entry point, validate the combined registration result, then call `Freeze()`. Their targets will link AntScript explicitly instead of silently composing smaller registries.

### Public component-reflection extension

Scene exposes one public registration boundary that installs the reflected type, construction factory, and reverse runtime-type mapping together:

```cpp
using SceneComponentFactory = Ant::UniquePtr<ActorComponent> (*)();

struct SceneComponentReflectionDescriptor
{
    Ant::Reflection::TypeInfo m_TypeInfo;
    std::type_index m_RuntimeType;
    SceneComponentFactory m_Factory = nullptr;
};

[[nodiscard]] Ant::Reflection::RegistrationResult RegisterSceneComponentReflection(
    Ant::Reflection::TypeRegistry& registry,
    SceneComponentReflectionDescriptor descriptor);
```

The implementation maintains a process-lifetime catalog of stateless factory function pointers plus `runtime type -> reflected type name` entries. It never stores a `TypeRegistry*`, World, component, or captured module object; the process-owned `TypeRegistry` remains the authoritative metadata source and gates construction.

Registration rules are explicit:

- Preflight checks both the reflected name and runtime type before mutating either catalog index.
- An identical catalog entry from a different fresh `TypeRegistry` composition reuses the process entry. A conflicting name, runtime type, or factory fails without changing the catalog or caller registry.
- For a new catalog entry, both catalog indexes are staged first; `TypeRegistry::RegisterType` runs last. If type registration fails or throws, the staged catalog entries are removed, so callers never observe half-registration.
- `TypeRegistry::RegisterType` retains a strong failure guarantee for its own owning/index containers; the component boundary tests both sides of this combined transaction.
- A constructible descriptor requires a non-null, non-capturing factory. A non-constructible base type may omit it.
- Registration occurs only during module composition before `TypeRegistry::Freeze()`. Late registration is rejected without catalog mutation.
- Static-linked component modules are process-lifetime in this milestone. Factories cannot capture state, entries are not unregistered, and hot module unload is explicitly out of scope. The catalog is destroyed only after application-owned Worlds and registries have been destroyed.

`CreateComponentByTypeName` first validates the authoritative `TypeRegistry` entry, then uses the catalog factory. `GetComponentReflectionTypeName` uses the exact dynamic `std::type_index` lookup instead of the current hard-coded cast chain; an unregistered dynamic type produces an explicit serialization/inspection diagnostic rather than silently falling back to `ActorComponent`.

`RegisterSceneReflection` uses this boundary for built-in Scene components, and `RegisterScriptReflection` uses the same boundary for `ScriptComponent`. This avoids a Scene-to-Script dependency cycle while making ScriptComponent construction and reverse type naming available to Serialization, Inspector, and Script.

### ScriptComponent registry binding

World gains a non-owning `TypeRegistry` binding. The executable-owned registry outlives the World:

- EditorContext binds its composed registry to its World.
- AntSandbox binds its composed registry to its World.
- SceneSerializer binds the same registry to its staging World before instantiation.
- `ScriptComponent::CreateContext` resolves the owning World's registry. The current explicit test override may remain for focused unit tests, but there is no empty/global fallback in an application path.

This makes dynamically created and deserialized ScriptComponents consume the same frozen registry used by Inspector and Serialization.

### Required tests

- Combined composition contains Asset, Scene, and Script types and rejects late registration after `Freeze()`.
- `ScriptComponent` can be serialized and deserialized through the registered Scene component extension.
- Exact descriptor reuse across fresh TypeRegistries succeeds; conflicting duplicate name/runtime/factory registrations fail atomically.
- A failed type registration leaves neither a factory-only entry nor a reverse-name-only entry, and an unregistered dynamic component type produces a diagnostic.
- A ScriptContext created by an Editor/Sandbox-style composed World holds the exact same registry address as the process owner.
- EditorContext tests prove the registry is frozen and includes `ScriptComponent`.
- The shared composition helper is used by both executable sources so their type sets cannot drift silently.

## Design 3: Real Negative Smoke Authority

### Failure selection

Add a smoke-only command-line option:

```text
--smoke-fail-stage=sync-world|viewport-allocation|graph-execution|submit
```

Rules:

- It is accepted only with `--smoke-render`.
- It installs the existing renderer stage hook before the first frame and fails the selected stage deterministically.
- It is not exposed as a normal runtime feature and does not change non-smoke behavior.
- Positive smoke runs install no failure hook.

### Process contract

A dedicated CMake verification script will launch each real executable with Null RHI and one selected failure stage. For each run it requires:

- a nonzero process exit code;
- exactly one `SmokeResult` record;
- `success=false` in that record;
- zero completed frames in the authoritative counters;
- the expected stage name and renderer diagnostic;
- no contradictory `success=true` record.

Null RHI makes the negative lane deterministic and CI-friendly while still exercising the real executable, listener, EngineLoop, renderer, and shutdown path. Existing Editor/Sandbox D3D12 and Null RHI positive tests remain separate.

This creates eight negative process tests: four stages for AntEditor and four for AntSandbox.

## Verification Matrix

| Gate | Focused proof | Full proof |
|---|---|---|
| Task 8 | Scene rejection, publication ordering, and lifecycle-warning tests | Full CTest plus positive Editor/Sandbox smoke |
| Task 11 | Reflection, Scene serialization, Script, and EditorCore tests | Both executable builds and full CTest |
| Task 15 | Eight real negative process tests | Full CTest plus four existing positive D3D12/Null runs |

Completion requires configure/build success, all focused tests, full CTest, and the real positive/negative smoke matrix. A green unit suite without the process lanes is not sufficient.

### Completion evidence

Verified on 2026-07-20 at implementation commit `29fc502`:

- `windows-vs2026` configure and the complete Debug build succeeded.
- Full Debug CTest passed `45/45`, including all eight real `AntEditor`/`AntSandbox` negative process combinations for `sync-world`, `viewport-allocation`, `graph-execution`, and `submit`.
- Each negative-process verifier observed exit code `12`, exactly one `success=false` `SmokeResult` with zero counters, the injected-stage diagnostic, and no contradictory success record.
- Manual positive smoke passed with exact authoritative counters:
  - `AntEditor --smoke-render --rhi=d3d12 --rhi-validation=required`: `frames=3 presented=3 draws=6 passes=6`.
  - `AntEditor --smoke-render --rhi=null`: `frames=3 presented=3 draws=6 passes=3`.
  - `AntSandbox --smoke-render --rhi=d3d12 --rhi-validation=required`: `frames=3 presented=3 draws=6 passes=3`.
  - `AntSandbox --smoke-render --rhi=null`: `frames=3 presented=3 draws=6 passes=3`.
- RelWithDebInfo `AntCoreTests` passed `1/1`; `git diff --check` passed.
- Both applications use `RegisterRuntimeReflection`; neither directly composes Asset/Scene-only registries.
- Independent code review after the mutation, allocation-failure, destruction-order, retirement-spawn, and recursive-publication fixes reported no remaining Critical or Important findings.

These gates close the three previously partial Track B items: Task 8 transactional Scene publication, Task 11 one frozen Asset/Scene/Script registry, and Task 15 real positive/negative smoke authority.

### Post-closure lifecycle audit follow-up

A later audit found two regressions at the boundary introduced by the Task 8 lifecycle-warning work:

1. A lifecycle callback could request and immediately process destruction, releasing its own Actor/component storage before the callback returned. A callback could also bypass that pending-destroy guard by synchronously replacing the entire World.
2. Ordinary `AddComponent`, `BeginPlay`, and `EndPlay` calls supplied no diagnostics collector, but the dispatch layer still caught and silently discarded their callback exceptions. Restoring propagation then exposed partial Begin/End state that was not resumable.

The follow-up closes those findings with World callback-depth guards, iterative deferred destruction, callback-time replacement rejection, an explicit diagnostics-presence failure policy, no-throw destructor collectors, and resumable begin-pending/end-pending aggregate state. Focused tests cover ordinary and replacement paths, nested teardown, retry without duplicate callbacks, lifecycle reentrancy, partial-Begin destruction, and partial-Begin/partial-End replacement intent.

Verified locally on 2026-07-20 at follow-up implementation head `7103e50`:

- Implementation commits: `2d6470d`, `862b6f8`, `5baaa52`, `e672259`; recovery-boundary test commit: `7103e50`.
- Focused Scene tests passed: Recovery `111/111`, Failure Visibility `122/122`, Destroy Reentrancy `32/32`, and Transactional replacement `70/70`.
- Complete `AntSceneTests` passed `483` assertions in `47` cases.
- Complete Debug configure/build succeeded and full CTest passed `45/45`.
- All eight real negative Editor/Sandbox renderer-stage process tests passed `8/8`.
- Positive process smoke retained exact counters: Editor D3D12 `3/3/6/6`; Editor NullRHI, Sandbox D3D12, and Sandbox NullRHI each `3/3/6/3` for frames/presented/draws/passes.
- RelWithDebInfo `AntCoreTests` passed `1/1`; `git diff --check` passed.
- Task-scoped reviews were clean. Final independent review of `6cc37a6..7103e50` reported no Critical or Important code findings and assessed the range `Ready to merge`; its single documentation Minor was corrected in the follow-up design revision.

This closes the P1 lifecycle-destruction and P2 ordinary-failure/state-recovery regressions without changing the previously verified Task 11 reflection or Task 15 process-smoke contracts. All work and verification remained local; no network, dependency download, push, or remote PR operation was used.

### Post-lifecycle Actor publication atomicity follow-up

A later 2026-07-21 audit found three publication-boundary defects after the lifecycle follow-up:

1. `ReplaceContents() noexcept` could still reach free-list allocation in the transaction-tail pending-destroy drain because published Actor-slot extent was not backed by equal recycle capacity.
2. `World::SpawnActor` could publish Actor storage and count before constructor-added registration or immediate Begin threw, leaving an Actor and observed handle in the World even though the caller received no handle.
3. The typed pending-kill `AddComponent<T>` path constructed `T` before the type-erased boundary rejected it.

The closure establishes a persistent `m_FreeActorSlots.capacity() >= m_ActorSlots.size()` invariant at AddActor and replacement preparation, makes `Level::AddActor` storage-only with World-owned registration/Begin rollback, invalidates failed-publication handles by advancing generation, and moves the typed pending-kill guard before construction while retaining the type-erased defense. Commits were `7c4b3d2`, `1f0dd70`, `2c59145`, and tests-only mutation closure `4a6f689`.

The two recycle probes are intentionally supported-MSVC allocation-signature-specific rather than fail-any-allocation claims: the 4-byte live-World mode independently pins the AddActor reserve, while the retained-extent-two/dense-staging-one 8-byte replacement mode independently pins the full-published-count reserve. Mutation proof also covered callback-time slot growth during rollback: reusing a stale pre-`Shutdown` slot reference was terminated by the bounded runner with exit `124`, while restored production passed `205/205`. Removing the type-erased pending-kill guard failed its exact test before restoration passed `12/12`.

Fresh final evidence at the newer head `4a6f689` supersedes only the counts for this follow-up and preserves the historical 2026-07-20 evidence above:

- probes `2/2`; Spawn Transactional `220` assertions in `3` cases; rollback Mutation `205/1`; pending-kill `12/1`; FailureRecovery `111/1`; FailureVisibility `122/2`; DestroyReentrancy `32/4`; Transactional `290/9`; full Scene `711/50`;
- complete Debug configure/build exited `0`, full CTest passed `47/47`, and the real negative Editor/Sandbox matrix passed `8/8`;
- positive counters remained AntEditor D3D12 `3/3/6/6` and AntEditor NullRHI, AntSandbox D3D12, and AntSandbox NullRHI `3/3/6/3` each;
- RelWithDebInfo `AntCoreTests` passed `1/1`, with clean diff/status hygiene at the verified head.

Task reviews were clean. The full implementation review of `849d096..2c59145` reported no Critical or Important findings and three Minor regression/documentation gaps. Commit `4a6f689` closed all three with independent mutation proof, and its tests-only read-only review reported no findings with production blobs unchanged. This section does not claim a later final whole-branch review. The detailed design and evidence live in [Scene Publication Atomicity And Recycle Capacity Design](2026-07-21-scene-publication-atomicity-and-recycle-capacity-design.md).

### 2026-07-21 final whole-branch audit closure

The next finite audit pass closed replacement-operand freezing and handle-history gaps, Begin-retry publication gaps, reflection/registry identity gaps, and the same-extent D3D12 resize proof defect. Implementation commits are `5298246`, `c35ed74`, `a7f06ca`, `5e44ff0`, and `bddd6ba`. Fresh local gates at `bddd6ba` passed Debug CTest `47/47`, the negative process matrix `8/8`, ordinary positive render smoke `4/4`, resize smoke `2/2` with exact `suspended=2 applied=2 presented=4`, and RelWithDebInfo `AntCoreTests` `1/1`.

The authoritative scope, task RED/GREEN evidence, test counts, and final review are in [Track B Final Whole-Branch Audit Closure Design](2026-07-21-track-b-final-whole-branch-audit-closure-design.md) and its [implementation plan](../plans/2026-07-21-track-b-final-whole-branch-audit-closure-implementation.md). The final read-only review of `5a5b431..d523e51` reported no Critical, Important, or Minor finding and concluded Ready to merge.

## Delivery Boundaries

Implementation was split into reviewable commits:

1. Transactional scene rejection, ordered lifecycle handoff, and publication-state tests.
2. Shared frozen runtime reflection composition and ScriptComponent serialization/binding tests.
3. Real process-level negative smoke injection and CTest authority checks.
4. Final completion-gate documentation update only after all verification is green.
