# M9 Track B Closure Hardening Design

**Date:** 2026-07-17
**Status:** Proposed
**Scope:** Close the three remaining Track B audit gaps in Task 8, Task 11, and Task 15.

## Context

The first Track B pass is green at the existing unit/integration and positive smoke layers, but the external completion-gate review found three semantic gaps:

1. `World::ReplaceContents` mutates the destination before all fallible publication work is complete, so a publication exception can leave a partially replaced World.
2. AntEditor and AntSandbox freeze registries containing Asset and Scene types, but not Script types; `ScriptComponent` therefore is not proven to consume the same process-owned frozen registry.
3. Renderer and EngineLoop failure tests use in-process hooks/fakes, while no real AntEditor/AntSandbox process proves the negative smoke contract.

This design treats those findings as blocking. Existing green tests remain useful regression evidence, but are not sufficient for Track B completion.

## Goals

- Every failed scene load leaves the destination World's actor/component contents, handles, generations, play state, and lifecycle state unchanged.
- A successful scene replacement publishes once, preserves the established handle-remap contract, and does not duplicate lifecycle callbacks.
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

Give scene publication a prepared/no-allocation transition with rollback, centralize runtime reflection composition, bind the registry through World ownership, and expose a smoke-only stage-failure selector exercised by process tests.

This directly closes the audited gaps while keeping changes within the existing module boundaries. This is the selected option.

### Option C: Broad foundation redesign

Introduce a generic transaction journal, a universal dependency-injection container, and type-erased reflected construction in one pass.

That could remove more historical debt, but it expands Track B into M10/M11-scale architecture work and adds unnecessary risk to a closure pass.

## Design 1: Transactional Scene Publication

### Publication phases

`World::ReplaceContents` will be split into explicit phases with one result object carrying either the complete handle remap or a publication diagnostic.

1. **Prepare in staging.** Build the final actor-slot layout, free-slot list, destination handles, generation values, and handle-remap vector entirely in the staging World. All vector growth, validation, and other fallible allocation happens here. The destination is not touched.
2. **Detach staging lifecycle.** Unregister staging components before transfer. An exception here fails the load while the destination remains untouched; staging cleanup is exception-contained because staging is disposable.
3. **Provisional no-allocation swap.** Swap the already prepared level storage and rebind actor World pointers/handles using no-throw operations. The old destination storage remains intact in the staging World and has not received `EndPlay` or unregister callbacks.
4. **Activate the candidate.** Register the new components and, when the destination was already playing, dispatch `BeginPlay`. Any exception is captured. Partially activated candidate objects receive compensating end/unregister calls, the storage swap is reversed, actors are rebound, and the old destination is restored without invoking its lifecycle callbacks.
5. **Finalize and retire.** Only successful candidate activation commits the replacement result. The old storage is then retired through exception-contained per-object cleanup so one throwing callback cannot abort the process or prevent the remaining objects from being drained.

The engine remains single-threaded across these phases; no frame/tick may observe the provisional swap. The guarantee is structural World atomicity plus compensating lifecycle dispatch for the candidate. Arbitrary side effects implemented inside user callbacks remain outside the transaction boundary, as stated in the non-goals.

### Error propagation

- Preparation, staging-detach, or candidate-activation failure returns a failed replacement result.
- `SceneSerializer::LoadWorld` converts that result into a scene-load diagnostic and does not publish handle remaps.
- Retirement exceptions occur only after a successful commit. They are contained and reported as cleanup diagnostics; they do not retroactively convert a committed load into a failed load.
- World/Level destruction must not allow lifecycle exceptions to escape.

### Required tests

- A component whose `OnRegister` throws during candidate activation causes `LoadWorld` to fail and preserves an exact snapshot of the old World, including actor handles/generations and play/lifecycle state.
- A throwing candidate cannot prevent staging cleanup or terminate the test process.
- A valid replacement still remaps every serialized actor reference and invokes register/begin/end/unregister exactly once at the established boundary.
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

### ScriptComponent construction and registry binding

Scene component reflection will expose its existing component-factory/type-name extension point so AntScript can register `ScriptComponent` without creating a Scene-to-Script dependency cycle. This is factory metadata only; the authoritative `TypeRegistry` remains process-owned and non-global.

World gains a non-owning `TypeRegistry` binding. The executable-owned registry outlives the World:

- EditorContext binds its composed registry to its World.
- AntSandbox binds its composed registry to its World.
- SceneSerializer binds the same registry to its staging World before instantiation.
- `ScriptComponent::CreateContext` resolves the owning World's registry. The current explicit test override may remain for focused unit tests, but there is no empty/global fallback in an application path.

This makes dynamically created and deserialized ScriptComponents consume the same frozen registry used by Inspector and Serialization.

### Required tests

- Combined composition contains Asset, Scene, and Script types and rejects late registration after `Freeze()`.
- `ScriptComponent` can be serialized and deserialized through the registered Scene component extension.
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
| Task 8 | Scene serialization replacement/rollback tests | Full CTest plus positive Editor/Sandbox smoke |
| Task 11 | Reflection, Scene serialization, Script, and EditorCore tests | Both executable builds and full CTest |
| Task 15 | Eight real negative process tests | Full CTest plus four existing positive D3D12/Null runs |

Completion requires configure/build success, all focused tests, full CTest, and the real positive/negative smoke matrix. A green unit suite without the process lanes is not sufficient.

## Delivery Boundaries

Implementation will be split into reviewable commits:

1. Transactional scene publication and rollback tests.
2. Shared frozen runtime reflection composition and ScriptComponent serialization/binding tests.
3. Real process-level negative smoke injection and CTest authority checks.
4. Final completion-gate documentation update only after all verification is green.
