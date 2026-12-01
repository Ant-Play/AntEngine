# Phase 2 Roadmap

Phase 2 turns the engine from a validated first-phase runtime/editor skeleton into a usable project, asset, editor, renderer, and game-runtime foundation. The reference point is UE 5.8 source-level design, but the route deliberately avoids copying UE's older complexity before AntEngine has the pressure that justifies it.

M9.0 is inserted before the original M9-M16 sequence. It is not a feature detour. It is the Core foundation pass that makes the rest of Phase 2 cheaper and more coherent.

Related documents:

- [Milestone 8 Reflection, Serialization, And Script Prototype](milestone-8-reflection-serialization-script-prototype.md)
- [Milestone 7 Landing Plan](milestone-7-landing-plan.md)
- [Module Map](module-map.md)
- [Core Diagnostics Big Alignment](core-diagnostics-big-alignment.md)

## Phase 2 Target

By the end of Phase 2, AntEngine should be able to:

- open an engine project with explicit content roots;
- scan, identify, and load project assets through engine-owned asset handles;
- author, save, reopen, and edit a scene in AntEditor;
- undo and redo common editor changes;
- serialize world, actor, component, material, texture, and prefab-like references without raw pointer conventions;
- render a small PBR-lit scene with stable renderer-side scene data, shadows, and ambient baseline lighting;
- run a simple game/script lifecycle from a project scene;
- stage enough content to launch a small runtime build from cooked/staged project data.

This is still not "UE complete". It is the point where the engine has real workflows instead of isolated demos.

## Architecture Principles

- Core owns the engine vocabulary for allocation, pointer ownership, logging, identity, handles, and references.
- Public Runtime APIs should not expose STL smart pointer ownership after M9.0, except documented platform/vendor boundaries.
- Handles and soft references carry identity. Smart pointers carry local ownership. Do not mix those roles.
- Reflection and serialization are metadata services, not a reason to clone the whole UObject system early.
- Editor workflows should prove runtime capabilities instead of living as UI-only demos.
- Renderer-owned scene data should be separate from authoring/world data.
- RenderGraph/RHI owns GPU resource lifetime and transitions. CPU pointer lifetime is not enough.
- Every milestone must keep both `AntSandbox` and `AntEditor` smoke paths healthy.
- UE is the reference for mature subsystem boundaries, not a template to copy wholesale.

## Sequence

```text
M9.0  Core Foundation
M9    Project And AssetRegistry-lite
M10   Editor Document And Transaction
M11   Prefab-lite
M12   RenderGraph And RHI 2.0
M13   Shader Binding And PBR-lite
M14   Visibility And Renderer Scene
M15   Shadows And Ambient Baseline
M16   Script/Game Runtime And Cook/Stage
```

The order matters. Project and asset identity must exist before editor documents can reliably save references. M10 editor documents, transactions, and Scene v2 persistence must exist before Prefab-lite grows. RenderGraph/RHI cleanup should happen before PBR, shadows, and renderer-scene scale-up. Script/game runtime should come after assets, scenes, and basic rendering have stable contracts.

Two audit gates refine this sequence without creating new milestones:

- **M9 Pre-Merge Gate:** project/process failure propagation, strict project and metadata JSON, lossless metadata, staged registry refresh, transactional asset loads, and optional asset-reference round trips must close before the M9 branch merges.
- **Post-M9 Foundation Closure Gate:** after M9 merges and before M10 starts, close transactional scene loading, bounded Memory/Log/TypeRegistry behavior, the existing inspector-undo identity bug, zero-extent resize, normal transforms, and authoritative smoke results.

The executable task sequence and exact proof commands live in [Milestone 9 Audit Hardening And Foundation Closure](../superpowers/plans/2026-07-10-m9-audit-hardening-and-foundation-closure.md).

These gates repair contracts already exposed by the current engine. They do not implement M10 EditorDocument transactions, M11 stable authored identity/prefabs, M12 graph/RHI expansion, or M13 shader/PBR infrastructure ahead of their milestones.

## Milestone 9.0: Core Foundation

### Goal

Harden Core before higher-level systems take dependencies on weak ownership and diagnostic patterns. M9.0 should make allocation, pointer ownership, logging, identity, and handle/reference vocabulary explicit.

This milestone is not the main Phase 2 feature milestone. It is a foundation insert before M9 Project And AssetRegistry-lite. Its job is to stop Asset, Scene, Editor, RenderGraph, Script, and future GC work from growing on top of accidental `std` ownership patterns.

Status on 2026-07-08: M9.0 is implemented in code and smoke paths. Core now owns memory diagnostics, pointer vocabulary, rich logging, identity/result primitives, handle tables, and public Runtime/AntEditor ownership boundaries. Final verification used `windows-vs2026-debug`: full CTest passed 24/24, public ownership grep produced no hits, and Sandbox/AntEditor smoke tests emit memory summary diagnostics.

Status on 2026-07-09: Core Diagnostics Big Alignment extends M9.0 with explicit
diagnostics build gates, assert/ensure report hooks, self-registering log
categories, startup log commands, a log redirector, structured log fields,
local diagnostics reports, and AntEditor diagnostics panels. This is a deeper
follow-up to the Core foundation. It does not replace Milestone 9 Project And
AssetRegistry-lite.

Audit status on 2026-07-10: M9.0 remains historically closed, but its implemented
surface has bounded-overhead and lifetime follow-ups. The Post-M9 Foundation
Closure Gate must prove release/counters-only memory behavior, exception-safe
tracking recursion, bounded log storage, and stable/frozen TypeRegistry nodes
before M10 builds more systems on those contracts. This is closure debt, not a
new foundation milestone.

### UE Reference

- `FMemory`, `FMalloc`, low-level memory tracking, malloc leak detection.
- `TUniquePtr`, `TSharedPtr`, `TSharedRef`, `TWeakPtr`, `TRefCountPtr`.
- `UE_LOG`, log categories, output devices, fatal flushing.
- Weak object pointers, soft object references, reference collectors.

Copy the separation between allocator ownership, pointer ownership, object handles, asset references, and logging sinks. Avoid copying the full UObject global object array, GC clusters, full binned allocator, and macro-heavy logging/reflection style before AntEngine needs that weight.

### Target Core Shape

```text
Core
  Memory
    Memory.h
    MemoryTag.h
    MemoryScope.h
    MemoryStats.h
    MemoryTracker.h
  Templates
    UniquePtr.h
    SharedPtr.h
    SharedRef.h
    WeakPtr.h
    IntrusivePtr.h
    ObserverPtr.h
    RefCounting.h
    PointerCasts.h
  Logging
    Log.h
    LogRecord.h
    LogSink.h
    LogCategory.h
    LogRegistry.h
    LogFormatter.h
  Misc
    SourceLocation.h
    Result.h
    Guid.h
    Name.h
  Handles
    Handle.h
    HandleTable.h
    ReferenceCollector.h
```

Core must stay below Asset, Scene, Renderer, RHI, Editor, and Script. Platform/vendor ownership wrappers can still exist at platform boundaries; for example, D3D12 COM objects can keep `Microsoft::WRL::ComPtr`.

### Workstream 1: AntMemory

Purpose:

- Add an engine-owned allocation and diagnostic layer that every later Core facility can use.
- Give pointer types, logs, asset loading, editor operations, and tests access to allocation stats and leak reports.

Candidate files:

- `engine/Runtime/Core/Public/Memory/Memory.h`
- `engine/Runtime/Core/Public/Memory/MemoryTag.h`
- `engine/Runtime/Core/Public/Memory/MemoryScope.h`
- `engine/Runtime/Core/Public/Memory/MemoryStats.h`
- `engine/Runtime/Core/Public/Memory/MemoryTracker.h`
- `engine/Runtime/Core/Private/Memory/Memory.cpp`
- `engine/Runtime/Core/Private/Memory/MemoryTracker.cpp`

Required behavior:

- `Ant::Memory::Malloc`, `Realloc`, `Free`, `AlignedMalloc`, and `AlignedFree`.
- Allocation metadata in debug/development builds: pointer, size, alignment, tag, file, line, thread id, and allocation sequence.
- Global and per-tag stats: live bytes, peak bytes, allocation count, free count, and leak count.
- Scope tagging through a cheap RAII marker such as `ANT_MEMORY_SCOPE`.
- Leak reporting at test/application shutdown.
- Unknown-free and double-free diagnostics in checked builds.
- Recursion guard so logging memory problems does not recursively allocate forever.
- Release builds may compile most tracking down to cheap counters or no tracking, but the public API stays stable.

Rules:

- Do not build a custom binned allocator in M9.0.
- Keep the backing allocator replaceable, even if the first implementation delegates to CRT allocation.
- Memory tracker code must be usable before logging is fully online.
- Avoid static initialization and shutdown-order traps.

Verification:

- Unit tests for allocation/free, realloc growth/shrink, aligned allocation, tag counters, and peak counters.
- Unit tests for intentional leak reporting through an isolated tracker.
- Unit tests for unknown-free and double-free diagnostics where the build mode supports them.
- Sandbox and AntEditor smoke runs emit a memory summary in development builds.

### Workstream 2: AntPtr

Purpose:

- Replace ad hoc `std` smart pointer ownership at public Runtime boundaries with engine-owned pointer semantics.
- Make pointer allocations visible to `AntMemory`.
- Create a vocabulary that future GC/handles/asset refs can coexist with instead of fighting.

Candidate files:

- `engine/Runtime/Core/Public/Templates/UniquePtr.h`
- `engine/Runtime/Core/Public/Templates/SharedPtr.h`
- `engine/Runtime/Core/Public/Templates/SharedRef.h`
- `engine/Runtime/Core/Public/Templates/WeakPtr.h`
- `engine/Runtime/Core/Public/Templates/IntrusivePtr.h`
- `engine/Runtime/Core/Public/Templates/ObserverPtr.h`
- `engine/Runtime/Core/Public/Templates/RefCounting.h`
- `engine/Runtime/Core/Public/Templates/PointerCasts.h`

Required behavior:

- `Ant::UniquePtr<T>` with move-only ownership, custom deleter support, `Release`, `Reset`, and array specialization if needed.
- `Ant::SharedPtr<T>` with strong and weak control blocks allocated through `AntMemory`.
- `Ant::SharedRef<T>` as a non-null shared reference.
- `Ant::WeakPtr<T>` with safe pin/lock behavior.
- `Ant::EnableSharedFromThis<T>`.
- `Ant::IntrusivePtr<T>` and `Ant::RefCountedBase` for explicit intrusive lifetimes.
- `Ant::ObserverPtr<T>` for explicit non-owning access.
- `Ant::MakeUnique`, `Ant::MakeShared`, `Ant::MakeSharedInPlace`, and `Ant::MakeRef`.
- Pointer cast helpers: static, const, dynamic where RTTI/build settings allow it.
- Thread-safe and not-thread-safe reference-counting modes.

Rules:

- `SharedPtr` is for real shared ownership. It is not the default object model for actors/components.
- Actor/component lifetime should remain owner plus handle/reference oriented.
- Assets should move toward `AssetHandle` and soft references in M9.
- D3D12 COM ownership may keep `ComPtr`; that is a platform boundary.
- Internal transitional use of STL smart pointers is acceptable only when isolated and documented during migration.

Verification:

- Unit tests for construction, move, reset, release, custom deleter, and array ownership if supported.
- Unit tests for strong/weak count transitions and stale weak pointers.
- Unit tests for `SharedRef` null rejection and `EnableSharedFromThis`.
- Thread-safe retain/release stress test for atomic mode.
- Unit tests proving pointer allocations appear in `AntMemory` stats and leak reports.
- Grep gate for STL smart pointers in Runtime public headers with a documented exception list.

### Workstream 3: AntLog 2.0

Purpose:

- Make logging useful enough for Core diagnostics, asset loading, editor operations, renderer debugging, and future cook/stage tools.
- Keep call sites readable and filtered logs cheap.
- Use C++20 `std::format` behind an Ant logging facade if the compiler/build gate confirms support.

Candidate files:

- `engine/Runtime/Core/Public/Logging/Log.h`
- `engine/Runtime/Core/Public/Logging/LogRecord.h`
- `engine/Runtime/Core/Public/Logging/LogSink.h`
- `engine/Runtime/Core/Public/Logging/LogCategory.h`
- `engine/Runtime/Core/Public/Logging/LogRegistry.h`
- `engine/Runtime/Core/Public/Logging/LogFormatter.h`
- `engine/Runtime/Core/Private/Logging/ConsoleLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/FileLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/DebuggerLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/RingBufferLogSink.cpp`

Required behavior:

- Category declaration/definition helpers.
- Runtime category verbosity overrides.
- Sink fan-out: console, debugger, file, and in-memory ring buffer.
- Source location support using C++20 `std::source_location` or a small fallback wrapper.
- Log record fields: timestamp, sequence, thread id, category, verbosity, file, line, function, message.
- Lazy formatting so filtered-out logs do not evaluate expensive formatting.
- Formatting facade based on `std::format`, hidden behind Ant APIs.
- Fatal/error flush path.
- Boot backlog before full sink setup.
- Safe integration with memory leak reports.

Rules:

- Filtered logs must be cheap.
- Logging must not become a mandatory allocation source inside memory-tracker critical paths.
- Avoid copying UE's macro volume. Keep the small API pleasant to use.
- File sink paths should be configurable and friendly to tests.

Verification:

- Existing log tests keep passing.
- Unit tests for filtered lazy formatting with side-effect guards.
- Unit tests for category runtime override.
- Unit tests for multiple sinks receiving the same record.
- Unit tests for ring-buffer ordering and capacity.
- Unit tests for file sink output in a temporary test directory.
- Fake-sink test for fatal flush behavior.
- AntEditor Log Console visibly distinguishes severity rows by verbosity color
  without changing Core log record or sink formats.

### Workstream 4: Core Identity And Results

Purpose:

- Add small primitives that prevent Asset, Scene, Editor, Serialization, and Script from inventing conflicting versions later.

Candidate files:

- `engine/Runtime/Core/Public/Misc/SourceLocation.h`
- `engine/Runtime/Core/Public/Misc/Result.h`
- `engine/Runtime/Core/Public/Misc/Guid.h`
- `engine/Runtime/Core/Public/Misc/Name.h`

Required behavior:

- `Ant::SourceLocation` wrapper used by logging, assert, and memory diagnostics.
- `Ant::Result<T, E>` or `Ant::Status` pattern for recoverable engine operations.
- `Ant::Guid` for project, asset, scene, prefab, and object identity.
- `Ant::Name` or `Ant::NameId` as a compact interned name primitive if current code needs stable category/property/resource names.

Rules:

- Do not build UE-scale `FName` complexity unless profiling or serialization pressure proves it.
- Avoid exceptions as the primary runtime error model.
- Keep these primitives independent of Asset and Scene.

Verification:

- Unit tests for success/error result flow.
- Unit tests for GUID parse/format/compare.
- Unit tests for name interning stability if `Name` lands in M9.0.

### Workstream 5: Handle And Reference Foundation

Purpose:

- Create the bridge between pointer ownership and future GC/reference tracking.
- Give M9 asset references, M10 editor documents and scene persistence, M11 Prefab-lite, and later GC a common reference shape.

Candidate files:

- `engine/Runtime/Core/Public/Handles/Handle.h`
- `engine/Runtime/Core/Public/Handles/HandleTable.h`
- `engine/Runtime/Core/Public/Handles/ReferenceCollector.h`

Required behavior:

- Typed handle with index, generation, and invalid/null state.
- Small handle table with generation validation.
- Weak handle lookup that fails safely after destruction.
- `ReferenceCollector` interface that later systems can implement for object/asset reference enumeration.
- Initial object/asset handle vocabulary, even if the full asset manager lands in M9.

Rules:

- Do not call this GC yet.
- Do not migrate every object to handles in one broad edit unless the path is small and testable.
- Keep handle invalidation deterministic and easy to debug.

Verification:

- Unit tests for create/destroy/reuse generation behavior.
- Unit tests for invalid and stale handles.
- Unit tests for basic reference collection traversal with fake objects.

### Workstream 6: Runtime Migration

Purpose:

- Move public ownership contracts over to Ant pointer/reference vocabulary after the foundation is tested.
- Leave private implementation details alone unless changing them gives real diagnostic or boundary value.

Target modules:

- `engine/Runtime/Core`
- `engine/Runtime/Application`
- `engine/Runtime/Asset`
- `engine/Runtime/Scene`
- `engine/Runtime/RHI`
- `engine/Runtime/Renderer`
- `engine/Editor/AntEditor`

Rules:

- Public owning pointers use Ant pointer types.
- Non-owning access is explicit as raw pointer, reference, `ObserverPtr`, or handle, depending on lifetime.
- Shared services use `SharedPtr` or `SharedRef` only where real shared ownership exists.
- RHI resource APIs document whether CPU ownership and GPU lifetime are separate.
- Closed milestone docs can keep historical wording; this roadmap controls forward work.

Verification:

```powershell
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" engine/Runtime/*/Public engine/Editor/AntEditor/Public
```

Any remaining hit must be documented as an explicit exception.

### Non-Goals

- No full garbage collector.
- No UObject-compatible global object system.
- No full asset registry and cook pipeline.
- No editor transaction system.
- No full RenderGraph rewrite.
- No replacement of all STL containers.
- No custom binned allocator.
- No serialization versioning overhaul.

### Done When

- `AntMemory` allocation APIs, stats, tags, and leak reports are implemented and tested.
- `AntPtr` full pointer family is implemented and tested.
- `AntLog 2.0` supports categories, sinks, source location, lazy formatting, runtime filtering, and fatal flush.
- Core identity/result primitives are available where needed by the migration.
- Handle/reference foundations exist and are tested without claiming full GC.
- Runtime public headers no longer casually expose STL smart pointer ownership, except documented platform/vendor boundaries.
- `AntSandbox` and `AntEditor` smoke paths pass with memory/log diagnostics enabled.
- AntEditor Log Console preserves filters and shows warning/error severity with
  distinct row colors.
- High-frequency renderer success paths do not spam default-visible `Display`
  rows into AntEditor Log Console.
- AntEditor Log Console keeps a larger bounded history, shows
  filtered/total/dropped counts, and exposes text, category, and severity
  filters through a compact toolbar/table layout.

## Milestone 9: Project And AssetRegistry-lite

### Goal

Introduce a real project and asset identity layer. The engine needs a way to answer "what project is open", "where is content", "what asset is this", "how do I store a reference to it", and "how do I load it" before editor persistence and prefab workflows can be reliable.

### UE Reference

- `.uproject` descriptors and engine/project plugin discovery.
- Asset Registry concepts: asset data, package path, object path, class/type, tags.
- Soft object paths and asset identifiers.
- Asset Manager as the high-level policy layer above raw loading.

Copy the separation between asset metadata, loaded asset objects, and soft references. Avoid copying UE package/linker complexity in this milestone.

### Proposed Modules And Files

- `engine/Runtime/Project`
  - `ProjectDescriptor.h`
  - `ProjectPaths.h`
  - `ProjectContext.h`
- `engine/Runtime/Asset`
  - `AssetId.h`
  - `AssetPath.h`
  - `AssetData.h`
  - `AssetRegistry.h`
  - `AssetManager.h`
  - `AssetHandle.h`
  - `AssetImporter.h`
- `engine/Editor/AntEditor`
  - project-open state;
  - asset browser model backed by registry data;
  - refresh/rescan command.

### Data Flow

```text
.antproject
  -> ProjectDescriptor
  -> content roots
  -> AssetRegistry scan
  -> AssetData records
  -> AssetManager load request
  -> importer/runtime asset object
  -> AssetHandle returned to Scene/Renderer/Editor
```

### Workstreams

- Project descriptor: define `.antproject` JSON with project name, engine version, content roots, startup scene, and optional module list.
- Project context: one runtime/editor object that owns the current project paths and exposes normalized content-relative paths.
- Asset identity: add `AssetId`, `AssetPath`, and stable metadata fields. Use GUIDs where persistence needs stability and paths where user-facing references need readability.
- Registry scan: scan content roots, parse sidecar metadata where available, and produce `AssetData` without loading every asset.
- Import stubs: provide import/load boundaries for current mesh, texture, material, and scene-related assets without building a full content pipeline.
- Loaded cache: `AssetManager` owns loaded runtime assets and returns handles or references, not raw shared pointer conventions.
- Editor asset browser: show registry results, type, path, id, load state, and simple rescan.
- Serialization hook: scene/material references should serialize asset identity, not process-local pointers.
- Descriptor and metadata schemas: parse one strict JSON representation with explicit versions, typed required fields, duplicate-field rejection, forward-compatible unknown fields, and file/JSON-path diagnostics.
- Metadata persistence: load and save asset id, type, tags, and dependencies without semantic loss; the registry snapshot also preserves the normalized source path inferred from the content root; file replacement publishes only a completely written and validated sidecar.
- Registry and load transactions: build refreshes and dependency loads in staging state, publish only valid snapshots, and roll back every cache/reference acquisition made by a failed request.

### Boundaries

- `Project` may depend on Core.
- `Asset` may depend on Core, Project, Reflection/Serialization where needed.
- Scene may store asset references, but Asset should not depend on Scene.
- Renderer consumes loaded renderable assets through Asset/Scene boundaries, not by scanning project folders.
- Project, registry, and asset-load validation must complete before mutating ProjectContext, the published AssetRegistry snapshot, or the loaded-asset cache.

### Non-Goals

- No full UE package format.
- No dependency graph cooking.
- No background import farm.
- No hot reload of assets beyond explicit rescan/reload.
- No editor thumbnail renderer unless it falls out cheaply from existing renderer paths.

### Verification

- Unit tests for project descriptor parse, path normalization, content root validation, and invalid project errors.
- Unit tests for asset id/path parse, compare, and serialization.
- Asset registry tests with a fake content tree.
- Asset manager tests for load, cache hit, release/unload, missing asset, and wrong type.
- Schema tests for malformed, duplicate, missing, wrong-typed, overflowed, escaped, unsupported-version, and unknown JSON fields with path-qualified diagnostics.
- Metadata load-save-load tests preserve ids, types, tags, and dependencies; registry rescans preserve normalized source paths; fatal rescans preserve the previous registry snapshot.
- Scene and material load-save-load tests cover both `None` and persistent asset references and prove resolved runtime handles never replace serialized identity.
- Dependency-load fault injection proves failed and cyclic loads restore loaded count, cache keys, handles, and reference counts to their pre-load state.
- AntEditor smoke opens a sample project and lists assets.
- Sandbox can load a mesh/material/texture by asset reference rather than hard-coded demo construction.

### Done When

- A sample `.antproject` opens in AntEditor.
- Asset browser data comes from the registry, not hard-coded demo lists.
- Runtime scene/material references can point at assets by persistent identity.
- Missing or invalid assets produce useful diagnostics through `AntLog 2.0`.
- Invalid project or metadata input never publishes partial project, registry, or loaded-cache state and produces a non-zero program exit where startup cannot continue.
- Supported metadata and optional asset references survive load-save-load without semantic loss.

### Integration Gate Before Milestone 10

- Complete the M9 Pre-Merge Gate in the M9 feature worktree and prove valid plus invalid project process behavior before merging.
- After fast-forwarding M9, complete the Post-M9 Foundation Closure Gate on the resulting `master` before beginning M10 document/transaction implementation.
- Do not use this gate to pull full M10 transactions, M11 persistence, M12 RHI 2.0, or M13 shader infrastructure forward.

## Milestone 10: Editor Document And Transaction

> The implemented document model, undo representation, identity and save semantics are recorded in the [scene document decision](../adr/0001-scene-document-transactions.md). M10 owns stable authored identity, Scene v2, dependency publication, editor transactions and recovery. M11 begins with Prefab-lite. [Foundation review and validation](milestone-10-closure.md) · [Original July proposal](../superpowers/specs/2026-07-21-milestone-10-editor-authoring-core-design.md)

### Goal

Turn AntEditor from a panel host into an editor with document state. Opening, saving, dirty tracking, selection persistence, and undo/redo should be model-level systems rather than ad hoc ImGui behavior.

### UE Reference

- Editor world/document dirty state.
- `FScopedTransaction` and transaction buffer concepts.
- Details panel property changes feeding transaction records.
- Editor command routing and selection state.

Copy the idea that editor operations should be commands/transactions over a document model. Avoid copying UE's broad editor mode and toolkit stack until AntEditor has enough surface area to justify it.

### Proposed Modules And Files

- `engine/Runtime/Core/Public/Identifiers/SceneObjectId.h`
- `engine/Runtime/Core/Public/IO/AtomicFileWriter.h`
- `engine/Runtime/Scene/Public/SceneObjectRegistry.h`
- `engine/Runtime/Scene/Public/ActorTypeCatalog.h`
- `engine/Runtime/Serialization/Public/SceneDocument.h`
- `engine/Editor/AntEditor/Public/EditorDocument.h`
- `engine/Editor/AntEditor/Public/EditorSceneDocument.h`
- `engine/Editor/AntEditor/Public/EditorObjectRef.h`
- `engine/Editor/AntEditor/Public/EditorSelection.h`
- `engine/Editor/AntEditor/Public/EditorCommand.h`
- `engine/Editor/AntEditor/Public/Transaction.h`
- `engine/Editor/AntEditor/Public/TransactionBuffer.h`
- `engine/Editor/AntEditor/Public/ScopedTransaction.h`
- `engine/Editor/AntEditor/Public/SceneDocumentStorage.h`
- `engine/Editor/AntEditor/Private/*PanelModel.cpp`

### Workstreams

- Editor document model: current document path, dirty state, load/save lifecycle, close/reopen behavior, and error reporting.
- Stable authored identity and Scene v2: persistent Actor/Component GUIDs, hierarchy, reflected properties, object/asset references, deterministic legacy migration, and staged validation before publication.
- Scene document: owns the edited stable-address World, selection, history, savepoint, path/identity, recovery, and dependency acquisitions.
- Selection model: stable selected object/component identity that survives panel refresh and can serialize editor-only state if needed.
- Command registry: central command names, enabled state, M10 menu shortcuts, dynamic labels, and dispatch to document/selection operations.
- Transaction stack: undo/redo records for property edit, transform edit, actor create/delete, component attach/detach, and asset assignment.
- Scoped transaction helper: editor code groups low-level mutations into one undoable operation.
- Storage: cooperative per-path leases, external-modification detection, recoverable tri-state namespace replacement, install-if-absent Save As journals, and validated recovery snapshots.
- Asset publication: content-derived scene dependencies, staged additive registry updates, and handle-preserving AssetManager rebind.
- Lifecycle gate: Open, New, Reopen, project switch, and OS close share one Allow/Cancel/Defer continuation protocol.
- Panel integration: hierarchy, inspector, asset browser, and viewport manipulator mutate the model through commands/transactions.
- Save prompts and failure paths: keep document dirty on failed save, log useful errors, and avoid losing user changes.
- Transaction binding: every record captures one owning document id/revision, stable actor/component generations, property identity, and explicit before/after values.
- Transaction invalidation: reject or clear history after document close/reload, world replacement, object-generation reuse, or incompatible reflected-property schema changes.
- Structural transactions: create/delete/attach/detach records own serializable snapshots and deterministic reference remapping rather than captured UI or object pointers.

### Boundaries

- Editor transactions operate on reflected properties and document object handles, not raw UI pointers.
- Runtime Scene should not depend on AntEditor transaction types.
- DebugUI/ImGui panels are views/adapters. They should not own authoritative editor state.
- Each TransactionStack belongs to exactly one EditorDocument; cross-document undo and runtime-global editor transaction state are invalid.

### Non-Goals

- No multi-document editor workspace.
- No collaborative editing.
- No text diff/merge UI.
- No complete UE editor mode/toolkit framework.
- No binary asset package save pipeline.

### Verification

- Unit tests for document dirty transitions, save success, save failure, and close/reopen.
- Unit tests for selection identity after hierarchy mutation.
- Unit tests for transaction push, undo, redo, squash/grouping, and redo invalidation after a new edit.
- Unit and process tests for deterministic Scene v2 migration/round-trip, object lifetime, storage fault injection, cooperative writers, recovery, and Save As publication.
- Tests reject transactions targeting another document, a reloaded world, a reused object generation, or an incompatible property schema; failed commands leave document state and both stacks unchanged.
- Delete-undo-redo restores hierarchy, references, selection, dirty state, and asset assignments without dangling targets.
- AntEditor smoke can open a sample project scene, change a transform/property, undo, redo, save, and reopen.
- The same temporary-project smoke covers structural and asset edits on NullRHI and D3D12 with exact render counters and validation enabled.
- Logging captures failed document operations with file path and reason.

### Done When

- AntEditor has a real open scene document.
- Common edits are undoable and redoable.
- Dirty state is trustworthy.
- Save/reopen uses deterministic Scene v2, supported-backend atomic storage, and project paths rather than demo-only construction.
- Failed open, replay, save, recovery, or close decisions preserve authoritative in-memory/disk state or enter an explicit recovery-required state.
- Every undo record is bound to one live document and stable object/property identity, and stale records fail without mutation.

## Milestone 11: Prefab-lite

### Goal

Build Prefab-lite on M10's durable authored-world foundation. Prefabs provide
reusable actor/component templates, placed-instance identity, and explicit
property overrides without reopening Scene v2, identity, migration, or atomic
scene-storage scope.

### UE Reference

- World/level packages and actor/component serialization.
- Object path/name identity and subobject instancing concepts.
- Blueprint class default object and construction-script ideas, but only as inspiration.
- Actor templates/archetypes and property override tracking.

Copy the distinction between authored templates and placed instances. Avoid implementing Blueprint graphs or full class construction systems in this milestone.

### Proposed Modules And Files

- `engine/Runtime/Scene/Public/Prefab.h`
- `engine/Runtime/Scene/Public/PrefabInstance.h`
- `engine/Runtime/Scene/Public/PrefabOverride.h`
- `engine/Runtime/Serialization/Public/PrefabDocument.h`
- `engine/Editor/AntEditor/Public/PrefabCommands.h`

### Workstreams

- Prefab template identity: assign persistent template-object IDs distinct from placed SceneObjectIds.
- Prefab asset format: serialize one authored Actor/component hierarchy template using M10 reflection and reference contracts.
- Prefab instance placement: allocate fresh scene identities while retaining the template-to-instance mapping.
- Override tracking: compute and persist property/component diffs against the referenced prefab version.
- Apply and revert: validate and transactionally apply selected instance overrides without weakening M10 document guarantees.
- Prefab-specific migration: version template/override data without changing the Scene v2 baseline.
- Editor commands: create prefab from selection, place prefab, apply selected override, revert selected override.
- Transactional scene load: parse, validate, instantiate, attach, and resolve references in a staging world; replace the active document world only after every phase succeeds.
- Load diagnostics: report duplicate ids, attachment cycles, unknown types, invalid domain values, unresolved required references, and unsupported versions with file/object/component/property context.
- Atomic save: validate the complete serialized snapshot, write through a sibling temporary file, and replace the target only after the full write succeeds.
- M11 generalization: carry the Foundation Closure's atomic current-schema load forward to stable authored ids, attachments, version migration, unknown-field policy, and prefab data instead of replacing it with a second load path.

### Boundaries

- Prefab-lite depends on Asset identity from M9 and reflection/serialization from M8.
- Scene owns runtime object/component lifetime.
- Editor owns authoring commands and presentation.
- Prefab runtime should not require editor modules.
- WorldSerializer produces either a complete staged world or diagnostics; SceneDocument owns the final swap and the resulting selection, dirty-state, and transaction-history changes.
- Failed asset resolution releases staged acquisitions and cannot publish the staging world.

### Non-Goals

- No Blueprint graph.
- No construction script VM.
- No nested prefab editing UI unless the simple representation naturally supports it.
- No level streaming.
- No world partition.
- No multiplayer replication model.

### Verification

- Unit tests for prefab template identity, create, instantiate, override diff, apply, revert, and prefab-version migration.
- Unit tests for missing template assets, stale template-object mappings, invalid overrides, and transactional rollback.
- Fault-injection tests fail during parse, object creation, attachment, property decode, reference resolution, and asset load while the active world and loaded-asset counts remain unchanged.
- Save-load-save covers duplicate ids, cycles, unknown fields/types, required versus optional references, and deterministic semantic output.
- AntEditor smoke creates a scene, saves it, reopens it, creates a prefab, places it, edits an override, and reopens again.

### Done When

- Prefab instances retain stable template relationships and explicit overrides across save/reopen.
- Apply/revert and prefab migration preserve the M10 document, transaction, identity, and storage guarantees.
- Prefab-lite supports practical reuse without dragging in a full Blueprint system.
- Scene load is all-or-nothing: success publishes one fully resolved world; failure leaves the current document unchanged and leak-free.

## Milestone 12: RenderGraph And RHI 2.0

### Goal

Upgrade the current small RenderGraph/RHI shape into a reliable frame orchestration layer. PBR, shadows, renderer scene data, editor viewport composition, and debug visualization should build on explicit pass/resource contracts.

### UE Reference

- RDG pass/resource declarations.
- RHI resource state tracking and barrier generation.
- Transient resource allocation and imported external resources.
- Descriptor/resource lifetime handling.
- GPU debug names and graph visualization/dumping.

Copy explicit pass dependencies, imported/exported resources, and validation. Avoid implementing the full RDG optimizer and aliasing system before the renderer needs it.

### Proposed Modules And Files

- `engine/Runtime/RenderCore/Public/RenderGraph.h`
- `engine/Runtime/RenderCore/Public/RenderGraphBuilder.h`
- `engine/Runtime/RenderCore/Public/RenderGraphResource.h`
- `engine/Runtime/RenderCore/Public/RenderGraphPass.h`
- `engine/Runtime/RenderCore/Public/RenderGraphBlackboard.h`
- `engine/Runtime/RHI/Public/RHIResourceLifetime.h`
- `engine/Runtime/RHI/Public/RHIBarrier.h`
- `engine/Runtime/RHI/Public/RHIDescriptor.h`

### Workstreams

- Resource declarations: transient textures/buffers, imported swap-chain/depth/resources, export rules, clear/load/store metadata.
- Pass declarations: raster, compute later-ready, copy, present, and external callback boundaries.
- Dependency validation: read/write declarations, missing producer checks, illegal lifetime use, pass ordering.
- Barrier generation: translate graph access into RHI transitions with backend-neutral validation and D3D12 implementation.
- Descriptor model: stable shader-visible view allocation rules, descriptor reuse, and debug names.
- Frame allocator: per-frame graph memory, command packet storage, and safe shutdown.
- Graph debugging: dump pass/resource list, states, dependencies, and final imported/exported resources.
- NullRHI coverage: validate contracts without requiring GPU output.
- Editor viewport integration: graph handles offscreen viewport, UI composition, and swap-chain presentation without special-case ordering hacks.
- Command contract: replace renderer-specific RHI calls with capability-limited graphics/compute/copy encoders for pass scope, pipeline/resource binding, vertex/index input, draw/dispatch/copy, and debug labels. Graph execution and RHI queues, not pass callbacks, own submission and fences.
- Graph handle identity: opaque handles carry resource kind, slot, generation, and graph execution epoch so stale, wrong-kind, and cross-graph use fails before command recording.
- State authority: imported resources declare initial access and exports declare final access; while registered, RenderGraph is the sole transition authority.
- Persistent resource sharing: define Asset/Renderer/RHI ownership through graph import, command submission, last-consuming fence, and deferred deletion.
- Descriptor paging and upload: separate persistent descriptors from per-frame shader-visible pages and use bounded, fence-tracked upload pages rather than per-resource blocking submissions.
- Upload visibility: a resource may enter graph read/write declarations only after its upload completion fence is declared satisfied or imported as an explicit dependency.

### Boundaries

- RenderGraph lives in RenderCore.
- RHI exposes backend-neutral resource and barrier contracts.
- D3D12RHI implements native translation and deferred deletion.
- Renderer builds graph passes but should not know D3D12 native details.
- DebugUI consumes final texture handles through an adapter, not through graph internals.
- Renderer and RenderCore record only common RHI commands; D3D12 handles, ImGui backend ownership, and native downcasts remain below dedicated backend/adaptor boundaries.
- A graph-local handle is borrowed for one execution and cannot be cached as a persistent RHI resource handle.

### Non-Goals

- No async compute scheduling.
- No full transient aliasing optimizer.
- No multi-GPU.
- No Vulkan backend unless separately scoped.
- No complete render hardware interface rewrite beyond what the graph needs.

### Verification

- RenderCore tests for pass ordering, missing dependency errors, resource lifetime validation, import/export, and graph dump.
- RHI tests for resource transition descriptions and descriptor rules.
- NullRHI rejects commands outside declared pass/encoder scope and rejects stale, wrong-kind, cross-builder, and undeclared resource access.
- D3D12 tests force descriptor-page rollover, exhaustion, delayed-fence reuse, multi-page uploads, and producer destruction before GPU completion.
- Backend conformance keeps zero-extent suspension and restore semantics identical while preserving the Post-M9 closure contract.
- NullRHI render smoke proves graph contracts.
- D3D12 render smoke proves barriers and resource lifetime under real backend.
- AntEditor render smoke proves viewport composition still works.

### Done When

- Renderer frames are graph-driven with explicit resources and pass dependencies.
- RHI transitions are not scattered as ad hoc backend-only logic.
- Graph validation catches common misuse before backend crashes.
- Graph handles cannot alias across executions, and one documented owner is authoritative for every resource transition.
- Shared-resource, descriptor-page, and queued-upload lifetime survives rollover and delayed fences without corruption or unbounded growth.

## Milestone 13: Shader Binding And PBR-lite

### Goal

Replace the demo material/shader path with a small but real material and shader binding system. The renderer should support texture/sampler binding, material parameter layout, shader permutations, and a basic PBR shading model.

### UE Reference

- Shader parameter structs and binding metadata.
- Global shaders and material shaders.
- Material render proxy/resource separation.
- Vertex factory ideas for mesh input layout.
- PSO/shader permutation management.

Copy the shader-parameter discipline and material-resource separation. Avoid copying UE's full material graph and shader compiler farm.

### Proposed Modules And Files

- `engine/Runtime/RenderCore/Public/Shader.h`
- `engine/Runtime/RenderCore/Public/ShaderParameters.h`
- `engine/Runtime/RenderCore/Public/ShaderMap.h`
- `engine/Runtime/Renderer/Public/MaterialRenderResource.h`
- `engine/Runtime/Renderer/Public/StaticMeshVertexFactory.h`
- `engine/Runtime/Asset/Public/MaterialAsset.h`
- `engine/Runtime/Asset/Public/TextureAsset.h`
- `engine/Runtime/Asset/Public/ShaderAsset.h`

### Workstreams

- Shader library: discover shader source files, define entry points, compile options, target profiles, and debug names.
- Parameter metadata: define C++ side parameter structs and generated/manual binding descriptions that match HLSL layout.
- Material asset contract: base color, metallic, roughness, normal, emissive, opacity mode if needed, texture slots, scalar/vector parameters.
- Texture and sampler binding: SRV/sampler descriptors through RHI/RenderGraph with fallback textures.
- Static mesh vertex factory: position, normal, tangent if available, UV, color later-ready, and input-layout ownership.
- PBR-lite shader: direct lighting with base color, normal map, metallic/roughness, emissive, and basic tone mapping if not already present.
- Permutation hygiene: keep initial permutations small and explicit.
- Pipeline state cache: basic keying for shader, vertex layout, render target format, depth state, blend/raster state.
- Error/fallback path: missing shader or texture produces visible fallback material and a useful log.
- Shader artifacts: compile declared entry points/permutations before runtime into versioned bytecode plus source/include/define/compiler hashes and reflected binding metadata.
- Layout contract: compare constant-buffer, resource-slot, and vertex-input layout hashes with C++ parameter schemas during artifact generation; mismatches are build errors.
- Runtime loading: accept only compatible artifact keys/versions; implicit runtime compilation is disabled outside an explicit developer mode.

### Boundaries

- Asset owns authored material/texture/shader metadata.
- RenderCore owns shader abstractions and parameter binding contracts.
- Renderer owns runtime render resources and draw policy.
- RHI owns descriptor and pipeline state creation.
- RenderCore owns artifact format, reflection, keys, and layout validation; build tooling produces artifacts, M16 stages them, and RHI consumes validated bytecode/layouts.

### Non-Goals

- No node-based material editor.
- No full shader hot reload.
- No virtual textures.
- No Nanite-style mesh pipeline.
- No Lumen/GI.
- No shader compiler distribution system.

### Verification

- Unit tests for material parameter defaults, serialization, and asset references.
- Shader binding tests for parameter layout and missing binding validation.
- Build tests intentionally introduce constant-buffer, resource-slot, vertex-layout, and permutation-key mismatches and require artifact generation to fail with field-qualified diagnostics.
- Runtime smoke renders with shader source and compiler unavailable and rejects missing, corrupt, or incompatible artifacts according to the fallback policy.
- NullRHI tests for descriptor/pipeline contracts where possible.
- D3D12 smoke renders textured and normal-mapped geometry.
- D3D12 visual proof includes a non-uniformly scaled lit mesh whose normal transform is validated independently of its position transform.
- AntEditor displays material assignment and visible fallback material for missing assets.

### Done When

- A scene can use authored material assets with textures.
- Shader bindings are explicit and validated.
- The renderer produces a stable PBR-lite result rather than demo-only color output.
- Every supported shader permutation is generated and layout-validated before application launch; runtime cannot silently bind stale bytecode to an incompatible C++ layout.

## Milestone 14: Visibility And Renderer Scene

### Goal

Introduce renderer-owned scene representation. The renderer should stop walking authoring scene objects as its primary model and instead consume stable primitive/light/material proxies with dirty updates and visibility evaluation.

### UE Reference

- `FScene`, primitive scene proxies, primitive scene info, and renderer-owned scene state.
- View family/view concepts.
- Visibility lists and per-view culling.
- Light scene data separation from actor/component authoring data.

Copy the separation between game/editor world data and renderer scene data. Avoid Nanite, HZB occlusion, and GPU-driven visibility until the CPU path is solid.

### Proposed Modules And Files

- `engine/Runtime/Renderer/Public/RendererScene.h`
- `engine/Runtime/Renderer/Public/PrimitiveSceneProxy.h`
- `engine/Runtime/Renderer/Public/LightSceneProxy.h`
- `engine/Runtime/Renderer/Public/RendererSceneUpdate.h`
- `engine/Runtime/Renderer/Public/ViewInfo.h`
- `engine/Runtime/Renderer/Public/Visibility.h`
- `engine/Runtime/Scene/Public/RenderSceneComponentBridge.h`

### Workstreams

- Renderer scene container: owns primitive proxies, light proxies, material/render-resource references, bounds, and stable renderer ids.
- Scene-to-renderer update bridge: add/update/remove primitive and light proxies from Scene dirty events or explicit sync.
- Bounds: component local bounds, world bounds, invalidation, and debug drawing hooks.
- View model: camera/view/projection, viewport, view rect, culling planes, and editor/game view flags.
- Visibility: CPU frustum culling, visible primitive lists, light influence lists if needed, and stable ordering.
- Dirty update flow: transform changes, mesh/material changes, visibility/enabled changes, and destruction.
- Editor integration: selection outline or selected-object debug pass should use renderer ids, not scene traversal hacks.
- Diagnostics: counters for primitive count, visible count, culled count, update count, and stale proxy checks.
- Scale budget: check in a fixed-seed Release fixture with 10,000 primitives, 256 lights, two views, and a 1% dirty set; record p50/p95 sync, culling, visible-list time, steady-state allocations, and proxy bytes on a documented reference machine.
- Budget artifact: check in the configuration, hardware/driver identity, warm-up count, sample count, p95 thresholds, allocation ceiling, proxy-byte ceiling, and measurement command used to freeze the M14 budget.

### Boundaries

- Scene remains authoring/runtime object ownership.
- Renderer scene owns render-facing proxy data.
- Renderer scene may hold asset/render-resource handles, not editor panel pointers.
- RHI and D3D12 stay below Renderer/RenderCore.
- Unchanged frames must not rebuild all proxies or allocate per primitive; update cost scales with the dirty set and visibility work with primitive/view counts.

### Non-Goals

- No HZB occlusion in the first pass.
- No GPU-driven culling.
- No Nanite cluster scene.
- No instancing optimization unless the data model makes it trivial.
- No world partition or streaming visibility.

### Verification

- Unit tests for proxy add/update/remove and stale id handling.
- Unit tests for bounds updates and frustum culling.
- Renderer tests for stable visible list generation.
- The fixed-seed scale test verifies identical visible ids/counters, zero stale proxies, zero steady-state allocations on unchanged frames, and no regression beyond the checked-in M14 budget artifact.
- Sandbox and AntEditor smoke with multiple objects, camera movement, and object hide/show.
- Debug counters visible in logs or editor diagnostics.

### Done When

- Renderer draws from `RendererScene` data, not direct ad hoc Scene traversal.
- Visibility lists are stable and testable.
- Editor and runtime views share the same renderer-scene path.
- The 10k-primitive, 256-light, two-view, 1%-dirty fixture meets its checked-in Release p95 and memory ceilings, and 1% edits do not trigger full-scene rebuilds.

## Milestone 15: Shadows And Ambient Baseline

### Goal

Add the first serious lighting baseline. The engine should support directional shadows, a usable ambient/environment term, debug visualization, and enough RenderGraph integration to grow lighting later.

### UE Reference

- Shadow depth passes and shadow map resources.
- Cascaded shadow map concepts for directional lights.
- Sky light / ambient lighting ideas.
- Debug visualization for lighting buffers and shadow maps.

Copy the pass structure and debug discipline. Avoid high-end UE lighting systems until the basic path is dependable.

### Proposed Modules And Files

- `engine/Runtime/Renderer/Public/ShadowRenderer.h`
- `engine/Runtime/Renderer/Public/ShadowMapAtlas.h`
- `engine/Runtime/Renderer/Public/LightingEnvironment.h`
- `engine/Runtime/Renderer/Public/LightRenderData.h`
- `engine/Runtime/Renderer/Public/LightingDebugView.h`
- `engine/Runtime/Scene/Public/DirectionalLightComponent.h`
- `engine/Runtime/Scene/Public/SkyLightComponent.h`

### Workstreams

- Directional light scene data: direction, color, intensity, shadow settings, and editor-exposed reflected properties.
- Shadow depth pass: render shadow casters into a depth texture through RenderGraph.
- Shadow sampling: bind shadow map into the main lighting pass and support depth compare/slope bias rules.
- Cascades decision: start with one directional shadow map if needed, but design the data so cascades can be added without rewriting the API.
- Ambient baseline: simple sky/hemisphere color or captured environment placeholder, clearly separated from direct lighting.
- Lighting debug views: shadow map preview, cascade/frustum debug if cascades land, lighting-only view, normals if useful.
- Quality knobs: resolution, bias, normal bias, enable/disable shadows, ambient intensity.
- Editor controls: light component properties visible and transaction-safe.

### Boundaries

- Scene components define authored light properties.
- Renderer scene owns light proxies.
- Renderer builds shadow and lighting passes.
- RHI/RenderGraph owns resources and barriers.

### Non-Goals

- No Lumen-style global illumination.
- No virtual shadow maps.
- No ray-traced shadows.
- No clustered/tiled lighting unless M14 data makes it a small extension.
- No reflection capture system unless needed for the ambient baseline.

### Verification

- Unit tests for light component serialization and renderer light proxy updates.
- RenderGraph tests for shadow resource lifetime.
- D3D12 smoke renders a mesh receiving a directional shadow.
- AntEditor exposes light properties and shadow toggles.
- Debug view can display the shadow map or lighting-only output.

### Done When

- A project scene can show directional shadows and ambient baseline lighting.
- Shadow resources are graph-managed.
- Lighting controls are editable and persistent.

## Milestone 16: Script/Game Runtime And Cook/Stage

### Goal

Promote the script prototype and editor-authored content into a small game/runtime workflow. The engine should launch a project scene, run lifecycle events, access reflected properties safely, and stage enough content to run outside the editor workspace assumptions.

### UE Reference

- Game instance/world boot flow.
- Actor/component lifecycle: construction, begin play, tick, end play.
- Script/native boundary concepts.
- Cook/stage separation from editor source assets.
- Runtime asset manifest and packaged content lookup.

Copy the lifecycle clarity and staged-content concept. Avoid copying UE's full BuildCookRun pipeline and platform abstraction surface in this milestone.

### Proposed Modules And Files

- `engine/Runtime/GameFramework`
  - `GameInstance.h`
  - `GameWorld.h`
  - `GameMode.h`
  - `GameComponentLifecycle.h`
- `engine/Runtime/Script`
  - expanded `ScriptContext`
  - runtime-safe binding registry
  - script asset references
- `engine/Runtime/Project`
  - runtime project boot descriptor
- `tools/AntCook` or `programs/AntCook`
  - simple stage command if the build layout is ready
- `programs/AntRuntime` or Sandbox runtime mode
  - launch staged scene.

### Workstreams

- Runtime boot: load project descriptor, choose startup scene, initialize asset manager, create world, and enter game loop.
- Lifecycle: add clear ordering for world init, actor/component construction, begin play, tick, end play, and teardown.
- Script bridge: use the M8 script backend boundary for component lifecycle and reflected property access; keep real language hosting behind the backend interface.
- Native binding registry: expose selected engine functions to script through explicit registration, not broad reflection access.
- Runtime asset references: load scene, prefab, material, texture, mesh, and script references through AssetManager.
- Play mode: AntEditor can launch a simple play session or hand off to Sandbox/AntRuntime using the current project scene.
- Cook provenance: record source paths, import settings, and source hashes in a cook-only report that is not consumed or shipped by AntRuntime.
- Runtime stage manifest: copy or transform necessary project files into a staged directory with asset ids, types, stage-relative paths, content hashes, and runtime dependencies; it contains no source paths.
- Runtime content lookup: load staged assets through the manifest instead of editor content-root scanning.
- Diagnostics: missing staged asset, script failure, startup scene missing, and lifecycle exception/error paths log clearly.
- Hermetic stage layout: emit executable, runtime descriptor/configuration, manifest, assets, script binaries, and M13 shader artifacts under one stage root with relative, validated paths.
- Runtime-only dependency gate: AntRuntime links no Editor/importer modules, performs no source-tree scan, and never falls back to absolute build/source paths.

### Boundaries

- GameFramework may depend on Core, Project, Asset, Scene, Reflection, Serialization, and Script.
- Script must not depend on Renderer/RHI/Editor.
- Cook/stage tooling can depend on editor/importer utilities if kept out of Runtime.
- Runtime launch should not require AntEditor.
- AntCook may read source assets and importer utilities; staged runtime may read only stage-root files and Runtime modules.

### Non-Goals

- No full C# hot reload.
- No network replication.
- No packaged binary installer.
- No platform-specific cook variants.
- No complete asset optimization/compression pipeline.
- No editor PIE parity with UE.

### Verification

- Unit tests for lifecycle ordering and teardown.
- Script tests for begin play/tick/end play through fake backend and real backend if present.
- Cook/stage tests for manifest generation, missing asset detection, and staged path lookup.
- Copy the stage outside the checkout, make repository/project source unavailable, launch from an arbitrary working directory, and verify scene/prefab/material/texture/mesh/script/shader loading.
- Static and runtime checks fail on absolute source paths, Editor DLL dependencies, loose source reads, or manifest entries escaping the stage root.
- Runtime smoke launches a staged sample scene and exits cleanly.
- AntEditor can trigger or validate the staged runtime path.

### Done When

- A small authored scene can run as a game/runtime scene.
- Script components participate in lifecycle through the backend boundary.
- Staged content can be loaded without editor-only path assumptions.
- Phase 2 has a credible bridge from editor-authored data to runtime execution.
- The staged sample runs while the repository, project source tree, AntEditor, importers, shader sources, and shader compiler are unavailable.

## Cross-Milestone Gates

Every milestone should keep these gates in mind:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRendererTests AntEditorTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Milestone-specific gates should add focused grep checks, smoke commands, and module-boundary checks. AntEditor matters as much as Sandbox once project/editor workflows are in scope.

Every milestone gate must also state which of these lanes it owns:

- clean configure/build/test in Debug and at least one non-Debug configuration once the preset is introduced;
- valid and invalid CLI/process tests with stable exit codes;
- NullRHI contract tests plus D3D12 smoke with the debug layer enabled, where D3D12 error/corruption messages fail the lane instead of silently disabling validation;
- explicit failure on unexpected `Fatal`/`Error` smoke records and one structured final smoke result proving completed frames/passes/draws;
- behavioral tests through fake Application/RHI/DebugUI seams for runtime behavior; source-token guards are reserved for architectural dependency rules;
- `git diff --check`, module-boundary checks, and retained diagnostic logs for failures.

## Phase 2 Exit Criteria

Phase 2 is complete only when the engine has one coherent vertical slice:

- create/open a project;
- discover project assets;
- author a scene in AntEditor;
- assign mesh/material/texture assets;
- save and reopen the scene;
- use prefab-like authored objects;
- undo/redo common editor edits;
- render the scene with PBR-lite materials, visibility culling, shadows, and ambient baseline;
- run game/script lifecycle from the scene;
- stage the project and launch the staged runtime path.

If any one of these exists only as an isolated unit test and not through the real project/editor/runtime path, the phase is not actually done.
