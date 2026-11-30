# Milestone 10 Editor Authoring Core Implementation Plan

**Status:** Historical July implementation plan. The November delivery uses the [scene document decision](../../adr/0001-scene-document-transactions.md) and its [verified milestone record](../../architecture/milestone-10-closure.md). The checklist below records the earlier design.

**Design:** docs/superpowers/specs/2026-07-21-milestone-10-editor-authoring-core-design.md

**Worktree:** G:\AntEngine\.worktrees\milestone-10-editor-authoring-core

**Branch:** codex/milestone-10-editor-authoring-core

**Baseline:** Debug configure/build and 47/47 CTest passed before production edits.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development task by task, superpowers:test-driven-development for every behavior change, and superpowers:requesting-code-review after each task. Track every checkbox and evidence item in .superpowers/sdd/progress.md.

**Goal:** Deliver the complete approved M10 editor-authoring core: stable authored scene identity, deterministic Scene v2, stable-address editor documents, recoverable atomic storage, command-owned mutation, bounded undo/redo, structural and asset transactions, close/replacement policy, and real AntEditor smoke proof.

**Architecture:** Runtime Core owns identity and filesystem primitives; Reflection owns value/schema transaction metadata; Scene owns authored object lifetime, registry, catalogs, batches, and prepared World replacement; Serialization owns Scene v2, validation, migration, and dependency extraction; Asset owns prepared registry/rebind publication; Application owns the platform-neutral close seam; AntEditor composes these into one EditorSceneDocument and exposes typed command/gesture APIs to panels. Runtime modules never depend on Editor transaction types.

**Tech Stack:** C++20, CMake 4.3.2, Visual Studio 2026/MSBuild, Catch2, Win32 local-NTFS storage integration, ImGui, AntEngine NullRHI and D3D12.

## Global Constraints And Resolved Decisions

- [ ] Work only in the named worktree. Do not modify, reset, merge, push, or clean the user's dirty master checkout.
- [ ] Use apply_patch for source and documentation edits. Preserve unrelated files and changes.
- [ ] Add a failing test before each behavior change, record the exact RED failure, then implement the minimum coherent slice and record GREEN output.
- [ ] One task equals one focused implementation commit after task review is clean. Review fixes may be amendment commits.
- [ ] The approved design is normative. This plan resolves implementation gaps but cannot weaken its failure, ownership, memory, storage, or verification contracts.
- [ ] SceneObjectId is Ant::Scene::SceneObjectId even though its physical header lives in AntCore. It wraps one non-zero Ant::Guid, provides value/parse/format/hash semantics only, and exposes no Scene lifetime behavior.
- [ ] Legacy SceneId is derived deterministically from persistent AssetId by SHA-256 over AssetId network-order bytes, kind byte 0, eight zero bytes, and UTF-8 salt AntSceneLegacySceneIdV1. Actor and Component legacy IDs use the design's kind bytes 1 and 2, big-endian numeric ID, and AntSceneLegacyIdV1 salt. All outputs set RFC 4122 variant/version bits and reject zero or collision.
- [ ] PreparedWorldReplacement records the destination World's mutation revision at prepare time. Commit rejects a changed destination before mutation; the accepted commit path consumes fully prebuilt holders through noexcept swaps and leaves the containing World address unchanged.
- [ ] ActorTypeCatalog is registered and frozen by the application/editor composition root alongside TypeRegistry. Each factory accepts an authored name and returns the declared dynamic Actor type in deferred storage.
- [ ] An authored ID deleted by a retained history entry remains reserved by a World tombstone lease. Only undo restoration may reclaim it; eviction or history invalidation releases the reservation.
- [ ] An Actor may have no root only when it has no SceneComponent. Otherwise it has exactly one root. Root deletion must name a valid replacement root or is rejected. M10 rejects cross-Actor component attachment.
- [ ] Deleting an object with a required external SceneObjectReference is rejected unless the same structural closure also deletes/restores the referring owner. Optional external references are recorded as explicit null patches and restored on undo.
- [ ] WorldMutationBatch rejects nested structural mutation and defers lifecycle callbacks until finalization. Callback reentry cannot observe or publish provisional objects.
- [ ] Opening/reloading a document clears selection. It never silently selects the first Actor.
- [ ] Missing, corrupt, unsupported, or unresolvable StartupScene fails editor startup with structured diagnostics. Normal startup never falls back to AntEditorDemoScene; File.NewScene is the explicit empty-scene path.
- [ ] Save As is always a document fork: new SceneId, new Actor/Component IDs, remapped same-scene references and selection, advanced WorldEpoch, empty history, new scene asset handle/ledger, and unchanged original asset.
- [ ] The storage implementation guarantees only supported local, same-volume replacement semantics. Unsupported backends return UnsupportedAtomicReplace rather than silently weakening the contract.

---

## Task 0: Reconcile Roadmap And Freeze Execution Contract

**Modify:**

- docs/architecture/phase-2-roadmap.md
- docs/superpowers/plans/2026-07-21-milestone-10-editor-authoring-core.md

### RED

- [ ] Add a source assertion in the task report showing the committed roadmap still assigns stable scene IDs, world persistence, migration, and atomic save to M11, conflicting with the approved M10 design.

### GREEN

- [ ] Mark the approved M10 design as authoritative for overlapping M10/M11 clauses.
- [ ] Move stable Actor/Component identity, Scene v2, migration, scene dependency extraction, and atomic save into M10.
- [ ] Narrow M11 to prefab template identity, placement, override diff/apply/revert, prefab-specific migration, and UX.
- [ ] Verify the change is documentation-only and record that the user's separate uncommitted roadmap edit remains untouched in the master checkout.

Run:

    git diff --check
    git diff --name-only
    git status --short
    rg -n "Authoritative scope|Prefab template identity|Scene v2" docs/architecture/phase-2-roadmap.md
    if (rg -n "M11[[:space:]]+scene persistence|Milestone 11: World Persistence|shortcuts later" docs/architecture/phase-2-roadmap.md) { throw "stale M10/M11 roadmap assignment remains" }

Commit as docs: reconcile milestone 10 authoring scope.

---

## Task 1: Establish Canonical Authored Identity And Retire The Legacy Name

**Create:**

- engine/Runtime/Core/Public/Identifiers/SceneObjectId.h
- tests/Core/SceneObjectIdTests.cpp
- engine/Runtime/Serialization/Public/LegacySceneObjectId.h

**Modify:**

- engine/Runtime/Core/CMakeLists.txt
- engine/Runtime/Serialization/CMakeLists.txt
- engine/Runtime/Serialization/Public/SceneDocument.h
- engine/Runtime/Serialization/Public/SceneSerializer.h
- engine/Runtime/Serialization/Private/SceneSerializer.cpp
- tests/CMakeLists.txt
- tests/Core/PublicOwnershipBoundaryTests.cpp
- tests/Reflection/ReflectionCoreTests.cpp
- tests/Serialization/SceneSerializationTests.cpp

**Delete:**

- engine/Runtime/Serialization/Public/SceneObjectId.h

### RED

- [ ] Add compile/runtime tests for non-zero construction, parse/format/hash equality, zero rejection, and Core-only public ownership.
- [ ] Add a source guard requiring exactly one public SceneObjectId.h basename and requiring legacy DTO code to include LegacySceneObjectId.h.
- [ ] Rename the numeric DTO type in tests to LegacySceneObjectId and prove the old include/type no longer satisfies the test.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntCoreTests AntReflectionTests AntSerializationTests

Record the expected compile/source-guard failures before production edits.

### GREEN

- [ ] Implement the strongly typed Ant::Scene::SceneObjectId value without adding an AntCore-to-AntScene dependency.
- [ ] Physically rename the legacy serialization header/type and update every include, CMake entry, DTO, migration alias, and test.
- [ ] Make PropertyValue able to name the canonical value header without linking Reflection to Scene; the concrete SceneObjectReference value lands in Task 4.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntCoreTests AntReflectionTests AntSerializationTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntCoreTests|AntReflectionTests|AntSerializationTests)$" --output-on-failure
    rg --files engine | rg "[\\/]Public[\\/](?:.*[\\/])?SceneObjectId\.h\r?$"
    git diff --check

Commit as feat: establish authored scene identity.

---

## Task 2: Add Component Generations And The World Scene Object Registry

**Create:**

- engine/Runtime/Scene/Public/SceneObjectRegistry.h
- engine/Runtime/Scene/Private/SceneObjectRegistry.cpp
- tests/Scene/SceneObjectRegistryTests.cpp

**Modify:**

- engine/Runtime/Scene/CMakeLists.txt
- engine/Runtime/Scene/Public/Actor.h
- engine/Runtime/Scene/Public/ActorComponent.h
- engine/Runtime/Scene/Public/ActorHandle.h
- engine/Runtime/Scene/Public/World.h
- engine/Runtime/Scene/Private/Actor.cpp
- engine/Runtime/Scene/Private/ActorComponent.cpp
- engine/Runtime/Scene/Private/World.cpp
- tests/CMakeLists.txt
- tests/Scene/SceneLifecycleTests.cpp
- tests/Scene/SceneReflectionTests.cpp
- tests/Scene/SceneRecycleNoAllocProbe.cpp

### RED

- [ ] Prove Actor and Component authored IDs bind at creation/load and cannot be zero or duplicated.
- [ ] Prove Component slot reuse increments generation and stale ActorHandle-plus-ComponentHandle pairs cannot resolve.
- [ ] Prove registry registration/removal precedes publication/destruction and validates kind, owner, expected ID, and reflected type.
- [ ] Prove registry snapshots preserve authored Actor/Component order deterministically.
- [ ] Prove a retained tombstone blocks unrelated ID reuse, restoration reclaims the same ID with a new runtime generation, and releasing the reservation permits later reuse.

### GREEN

- [ ] Replace Actor's raw Component vector identity with generation slots plus a separate stable authored-order list.
- [ ] Store SceneObjectId on Actor and ActorComponent; keep runtime handles as caches only.
- [ ] Add World-owned SceneObjectRegistry mappings and resolution APIs.
- [ ] Add explicit component removal/recycle APIs with pre-destruction registry removal and no stale resolution.
- [ ] Add authored-ID allocation, load binding, restore binding, reservation, and release paths.
- [ ] Preserve existing lifecycle, replacement, and no-allocation recycle guarantees.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntSceneTests AntSceneRecycleNoAllocProbe
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntSceneTests|AntSceneRecycleNoAllocProbe|AntSceneReplacementRecycleNoAllocProbe)$" --output-on-failure
    git diff --check

Commit as feat: add scene object registry and component generations.

---

## Task 3: Add Actor Catalog, Mutation Batches, And Prepared World Replacement

**Create:**

- engine/Runtime/Scene/Public/ActorTypeCatalog.h
- engine/Runtime/Scene/Private/ActorTypeCatalog.cpp
- engine/Runtime/Scene/Public/WorldMutationBatch.h
- engine/Runtime/Scene/Private/WorldMutationBatch.cpp
- engine/Runtime/Scene/Public/PreparedWorldReplacement.h
- engine/Runtime/Scene/Private/PreparedWorldReplacement.cpp
- tests/Scene/SceneAuthoringMutationTests.cpp

**Modify:**

- engine/Runtime/Scene/CMakeLists.txt
- engine/Runtime/Scene/Public/Actor.h
- engine/Runtime/Scene/Public/World.h
- engine/Runtime/Scene/Private/World.cpp
- engine/Runtime/Scene/Private/SceneReflection.cpp
- tests/CMakeLists.txt
- tests/Scene/SceneLifecycleTests.cpp
- tests/Scene/SceneRecycleNoAllocProbe.cpp

### RED

- [ ] Prove the base and one derived Actor type round-trip through a frozen catalog; wrong dynamic type, duplicate name, registration after freeze, and unknown type fail before publication.
- [ ] Prove provisional Actors/Components resolve only through the batch execution context and remain absent from ordinary World iteration until commit.
- [ ] Fault every allocation, registry, hierarchy, lifecycle, commit, and abort boundary and prove no provisional slot/registration leaks.
- [ ] Prove nested structural mutation and lifecycle callback reentry are rejected.
- [ ] Prove prepared replacement validates destination revision, contains the complete registry/hierarchy/order, commits without allocation or throwing, preserves World address, and leaves the old World untouched on prepare failure or stale destination.
- [ ] Prove WorldMutationBatch invokes one explicit Scene-neutral prebuilt external publish hook after mechanical graph installation and before activation, and invokes its paired rollback hook after mechanical restore but before old-object reactivation; both are exactly-once, noexcept, allocation-free, and observer/destructor-free.

### GREEN

- [ ] Implement frozen ActorTypeCatalog and World::SpawnActorByType.
- [ ] Implement World mutation revisions and increment them for every committed structural topology/identity change.
- [ ] Implement WorldMutationBatch with prepared rollback storage, provisional resolution, deferred lifecycle, noexcept abort containment, and one publication point.
- [ ] Add the explicit paired external publication/rollback hook to prepared batch commit so later Editor code can atomically switch acquisition-ledger and selection state without introducing an Editor dependency into Scene.
- [ ] Refactor World::ReplaceContents through PreparedWorldReplacement while retaining compatibility for existing callers.
- [ ] Make CommitPreparedReplacement a prevalidated noexcept holder swap; retire old contents after full publication.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntSceneTests AntSceneRecycleNoAllocProbe AntRendererTests AntScriptTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntSceneTests|AntSceneRecycleNoAllocProbe|AntSceneReplacementRecycleNoAllocProbe|AntRendererTests|AntScriptTests)$" --output-on-failure
    git diff --check

Commit as feat: stage scene authoring mutations.

---

## Task 4: Complete Reflection Transaction Metadata And Reference Values

**Create:**

- engine/Runtime/Reflection/Private/PropertyValue.cpp
- tests/Reflection/ReflectionTransactionTests.cpp

**Modify:**

- engine/Runtime/Scene/Public/WorldMutationBatch.h
- engine/Runtime/Scene/Public/Actor.h
- engine/Runtime/Scene/Public/ActorComponent.h
- engine/Runtime/Scene/Public/SceneComponent.h
- engine/Runtime/Scene/Public/StaticMeshComponent.h
- engine/Runtime/Scene/Public/CameraComponent.h
- engine/Runtime/Scene/Public/DirectionalLightComponent.h
- engine/Runtime/Scene/Public/World.h
- engine/Runtime/Scene/Private/WorldMutationBatch.cpp
- engine/Runtime/Scene/Private/Actor.cpp
- engine/Runtime/Scene/Private/ActorComponent.cpp
- engine/Runtime/Scene/Private/SceneComponent.cpp
- engine/Runtime/Scene/Private/StaticMeshComponent.cpp
- engine/Runtime/Scene/Private/CameraComponent.cpp
- engine/Runtime/Scene/Private/DirectionalLightComponent.cpp
- engine/Runtime/Scene/Private/World.cpp
- engine/Runtime/Reflection/CMakeLists.txt
- engine/Runtime/Reflection/Public/PropertyFlags.h
- engine/Runtime/Reflection/Public/PropertyInfo.h
- engine/Runtime/Reflection/Public/PropertyValue.h
- engine/Runtime/Reflection/Public/TypeInfo.h
- engine/Runtime/Reflection/Public/TypeRegistry.h
- engine/Runtime/Reflection/Private/TypeInfo.cpp
- engine/Runtime/Reflection/Private/TypeRegistry.cpp
- engine/Runtime/Scene/Private/SceneReflection.cpp
- engine/Runtime/Asset/Private/AssetReflection.cpp
- engine/Runtime/Script/Public/ScriptComponent.h
- engine/Runtime/Script/Private/ScriptComponent.cpp
- engine/Runtime/Script/Private/ScriptReflection.cpp
- tests/CMakeLists.txt
- tests/Reflection/ReflectionCoreTests.cpp
- tests/Scene/SceneAuthoringMutationTests.cpp
- tests/Scene/SceneReflectionTests.cpp
- tests/Script/ScriptComponentTests.cpp
- tests/Serialization/SceneSerializationTests.cpp

### RED

- [ ] Cover PropertyTransactionPolicy values, inheritance, ordered descriptors, and deterministic frozen schema fingerprints.
- [ ] Cover every current PropertyValue kind for semantic equality and conservative retained-memory accounting.
- [ ] Cover SceneObjectReference null/value, expected kind/type, requiredness, and Core-owned SceneObjectId without an AntReflection-to-AntScene link.
- [ ] Prove default generated setters validate first and leave the object unchanged on failure.
- [ ] Prove Serializable and transaction policy are independent; handles/resources/caches are NotTransactional and asset bindings with runtime effects are CustomChange.
- [ ] Cover the Task 4B `WorldMutationBatch::StageAuthoredProperty` seam on structurally sealed provisional Actors/Components: exact descriptor/type/value validation, strong failure, no-op equality, and rejection of direct authored setters during batch lifecycle callbacks.

### GREEN

- [ ] Add transaction policy and property identity metadata.
- [ ] Implement stable schema fingerprinting from frozen names, inheritance, property order, value types, and policies.
- [ ] Complete PropertyValue ownership, comparison, accounting, AssetReference, and SceneObjectReference.
- [ ] Annotate current Scene/Asset reflected properties with explicit policies and strong setter behavior.
- [ ] Add the Task 4B reflection-backed authored-property staging operation to WorldMutationBatch. It prepares validated writes before publication and applies them only through the batch's private sealed-object bypass; it must not expose a mutable provisional object or move Reflection ownership into Scene.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntReflectionTests AntSceneTests AntAssetTests AntScriptTests AntSerializationTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntReflectionTests|AntSceneTests|AntAssetTests|AntScriptTests|AntSerializationTests)$" --output-on-failure
    git diff --check

Commit as feat: define reflection transaction contract.

---

## Task 3F: Add Scene Authoring Snapshot And Frozen Type-Service Composition

This is the explicit Task 3 follow-up required by the Task 3E and Task 5 briefs.
It starts only after Task 3E and Task 4 (including Task 4B and the authored-
property revision contract) are independently reviewed and GREEN.

**Create:**

- engine/Runtime/Scene/Public/WorldAuthoringSnapshot.h
- engine/Runtime/Scene/Private/WorldAuthoringSnapshot.cpp
- engine/Runtime/Scene/Private/TestSupport/WorldAuthoringSnapshotTestAccess.h
- tests/Scene/WorldAuthoringSnapshotTests.cpp

**Modify:**

- engine/Runtime/Scene/CMakeLists.txt
- engine/Runtime/Scene/Public/World.h
- engine/Runtime/Scene/Private/World.cpp
- engine/Runtime/Scene/Public/ActorTypeCatalog.h
- engine/Runtime/Scene/Private/ActorTypeCatalog.cpp
- engine/Runtime/Scene/Private/WorldMutationBatch.cpp
- engine/Runtime/Scene/Public/SceneReflection.h
- engine/Runtime/Scene/Private/SceneReflection.cpp
- engine/Editor/AntEditor/Public/EditorContext.h
- engine/Editor/AntEditor/Private/EditorContext.cpp
- programs/Sandbox/src/Main.cpp
- tests/CMakeLists.txt
- tests/Scene/SceneAuthoringMutationTests.cpp
- tests/Editor/EditorCoreTests.cpp
- tests/Sandbox/SandboxModeTests.cpp

### RED

- [ ] Prove capture rejects every non-authoritative lifecycle/operation/batch/
  replacement state, hidden pending-kill object, wrong service binding, and
  malformed private registry/slot/order/topology/type invariant without mutation
  or partial output.
- [ ] Prove the move-only, non-forgeable snapshot owns exact Actor/global-
  Component/per-Actor order, IDs, handles, owner/root/parent/sibling facts,
  non-zero revision, exact service pointers, and synchronous const object views.
- [ ] Prove final validation is allocation-free and detects revision, service,
  operation-state, and exact graph drift after capture; semantic no-op leaves the
  token valid.
- [ ] Prove Component type queries invoke no factory and detached Actor/Component
  load factories have exact type, deterministic defaults, safe Serializable
  getters, zero lifecycle/global effects, and zero implicit Actor Components.
- [ ] Prove ordinary authored Actor creation may use a default-bearing factory,
  while WorldMutationBatch and later Scene staging share only the distinct empty-
  shell factory path.
- [ ] Prove AntEditor and Sandbox own and bind the same long-lived frozen
  TypeRegistry/ActorTypeCatalog pointers without a global or fallback catalog.

### GREEN

- [ ] Add the Scene-owned authoring snapshot and matching final-validation token.
- [ ] Validate complete private authored graph/service/operation state during
  capture and again without allocation or mutation during final validation.
- [ ] Add query-only Component type descriptors and dedicated/proven detached
  load/default factory seams.
- [ ] Route WorldMutationBatch Actor creation through the detached empty-shell
  catalog path without weakening ordinary authored factory behavior.
- [ ] Bind one frozen ActorTypeCatalog beside the exact frozen TypeRegistry in
  AntEditor and Sandbox with lifetime ordering safe for World and later
  extractor borrowers.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build out/build/windows-vs2026-task3f --config Debug --parallel 1 --target AntSceneTests AntEditorTests AntSandboxModeTests AntEditor AntSandbox
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --test-dir out/build/windows-vs2026-task3f -C Debug -R "^(AntSceneTests|AntEditorTests|AntSandboxModeTests|AntEditorSmoke|AntSandboxSmoke)$" --output-on-failure --no-tests=error
    git diff --check

Commit as feat: add scene authoring snapshot and frozen type services.

---

## Task 5: Implement Validated Deterministic Scene Format V2

**Create:**

- engine/Runtime/Serialization/Public/SceneMigrationContext.h
- tests/Serialization/SceneV2SerializationTests.cpp
- tests/Serialization/Fixtures/GoldenSceneV2.antscene

**Modify:**

- engine/Runtime/Serialization/CMakeLists.txt
- engine/Runtime/Serialization/Public/SceneDocument.h
- engine/Runtime/Serialization/Public/SceneSerializer.h
- engine/Runtime/Serialization/Private/SceneSerializer.cpp
- engine/Runtime/Core/Public/Serialization/Json.h
- engine/Runtime/Core/Private/Serialization/Json.cpp
- engine/Runtime/Scene/Public/SceneReflection.h
- engine/Runtime/Scene/Private/SceneReflection.cpp
- tests/CMakeLists.txt
- tests/Serialization/SceneSerializationTests.cpp
- tests/Fixtures/SampleProject/Content/Scenes/Startup.antscene

### RED

- [ ] Add the dedicated SceneV2SerializationTests target.
- [ ] Cover deterministic save-load-save for SceneId, actual Actor type, authored order, component owner/order, root, attachment/sibling order, all Serializable properties, AssetReference, required/optional SceneObjectReference, explicit null, escaped/control text, and round-trip floating precision.
- [ ] Cover field-qualified rejection of zero/duplicate IDs, missing owner/root/parent/reference, wrong kind/type, cycles, duplicate/incompatible properties, invalid numeric/domain values, unknown writable data/types, and future versions.
- [ ] Cover deterministic v0/v1 migration bytes and SHA-256 results, missing migration context, stable legacy SceneId, redirects/default diagnostics, and migrated-dirty signal.
- [ ] Cover staging instantiation through ActorTypeCatalog and PreparedWorldReplacement without partial live publication.

### GREEN

- [ ] Extend the disk DTO to explicit v2 authored graph data and source locations.
- [ ] Implement parse, validate, migrate, instantiate, and deterministic writer phases separately.
- [ ] Preserve unknown-data safety: reject content that cannot be written back losslessly.
- [ ] Implement canonical GUID/reference forms, correct escaping, and max_digits10 numeric output.
- [ ] Upgrade the checked-in Startup scene to v2 with one renderable Actor, one Camera, and one DirectionalLight while preserving fixture asset references.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target SceneV2SerializationTests AntSerializationTests AntSceneTests AntSandboxModeTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(SceneV2SerializationTests|AntSerializationTests|AntSceneTests|AntSandboxModeTests)$" --output-on-failure
    git diff --check

Commit as feat: implement deterministic scene format v2.

---

## Task 6: Add The Platform-Neutral Deferred Close Protocol

**Create:**

- engine/Runtime/Application/Public/CloseRequest.h
- tests/Application/CloseRequestTests.cpp

**Modify:**

- engine/Runtime/Application/CMakeLists.txt
- engine/Runtime/Application/Public/Application.h
- engine/Runtime/Application/Public/ApplicationMessageHandler.h
- engine/Runtime/Application/Public/EngineLoop.h
- engine/Runtime/Application/Private/Application.cpp
- engine/Runtime/Application/Private/EngineLoop.cpp
- engine/Runtime/Application/Private/Windows/WindowsApplication.h
- engine/Runtime/Application/Private/Windows/WindowsApplication.cpp
- tests/CMakeLists.txt
- tests/Application/EngineLoopTests.cpp

### RED

- [ ] Prove Allow reaches exit, Cancel consumes the request, and Defer keeps the window/event loop alive until resolution.
- [ ] Prove repeated WM_CLOSE requests for one window coalesce to one non-zero CloseRequestId and one handler notification.
- [ ] Prove stale, duplicate, wrong-window, and invalid deferred resolutions fail closed.
- [ ] Prove fatal shutdown is explicitly non-vetoable and records its bypass reason.

### GREEN

- [ ] Add CloseRequestId, CloseReason, CloseDecision, and resolution value types without Editor dependencies.
- [ ] Route WindowsApplication and EngineLoop close paths through the handler before RequestQuit/RequestExit.
- [ ] Retain pending requests until one valid explicit resolution; prevent repeated prompts.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntApplicationTests AntEditor AntSandbox
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntApplicationTests|EngineLoopStatusTests|AntEditorSmoke|AntSandboxSmoke)$" --output-on-failure
    git diff --check

Commit as feat: add deferred application close requests.

---

## Task 7: Extract Recoverable Atomic File Storage Into Core

**Create:**

- engine/Runtime/Core/Public/IO/AtomicFileWriter.h
- engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp
- tests/Core/AtomicFileWriterTests.cpp
- tests/Editor/SceneDocumentStorageHelper.cpp

**Modify:**

- engine/Runtime/Core/CMakeLists.txt
- engine/Runtime/Asset/Private/AssetMetadata.cpp
- tests/CMakeLists.txt
- tests/Asset/AssetContractsTests.cpp

### RED

- [ ] Cover prepare/write/flush/close/re-read/validate and same-volume namespace replacement with explicit NotCommitted, Committed, and Indeterminate results.
- [ ] Cover durable replacement records, identity-and-hash cleanup, startup reconciliation, and preservation of unknown target/temp/backup states.
- [ ] Cover atomic install-if-absent and prove a concurrently created target is never overwritten or deleted.
- [ ] Prove every untrusted path is accepted only through a retained handle-backed authorization capability; record inspection never opens or probes embedded paths, enforces the fixed record/frame/role/path limits, and binds reconciliation participants by exact role before any mutation.
- [ ] Prove a manifest can produce one bounded, owned `AtomicRecordManifestProjection` containing only stable value evidence. Destroying/resetting the manifest and participant capabilities releases every share lock before a caller waits for a multi-target lease set; the detached projection performs no path I/O and cannot authorize reconciliation or cleanup.
- [ ] Prove authorized reconciliation is capability-only and idempotent, and exact-object cleanup/removal retains one read/delete handle, revalidates canonical identity, size, and SHA-256, uses same-handle disposition, is one-shot, and never deletes a substituted or unknown object.
- [ ] Add fresh-process helper and kill/restart coverage for authorization, manifest inspection/projection, role binding, reconciliation, share-mode blocking, and every durable operation checkpoint.
- [ ] On Windows local NTFS, characterize share modes: validation blocks in-place GENERIC_WRITE, deny-delete blocks ReplaceFileW, and share-delete permits helper pathname replacement.
- [ ] Cover unsupported volume/backend and cross-volume requests returning UnsupportedAtomicReplace.
- [ ] Prove AssetMetadata now receives the same primitive's guarantees and leaves the original metadata authoritative on pre-commit failure.

### GREEN

- [ ] Extract the existing metadata temp/write/flush/re-read pattern into a Core primitive with injected fault points.
- [ ] Add canonical path, volume/file identity, SHA-256 content fingerprint, durable operation record, tri-state replacement, install-if-absent, and reconciliation support.
- [ ] Add opaque move-only path/manifest/reconciliation/removal capabilities, bounded hostile-record parsing, detached pure-value manifest projection, retained-parent relative opens, same-handle install, and exact-object matching-only cleanup.
- [ ] Keep platform-specific code private; expose structured status and evidence without Asset/Editor dependencies.
- [ ] Migrate AssetMetadata to the shared primitive.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntCoreTests AntAssetTests SceneDocumentStorageHelper
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntCoreTests|AntAssetTests)$" --output-on-failure
    git diff --check

Commit as feat: add recoverable atomic file writer.

---

## Task 8: Stage Asset Registry Publication And Preserve Loaded Handles

**Create:**

- engine/Runtime/Asset/Public/AssetDependencyExtractor.h
- engine/Runtime/Asset/Public/PreparedAssetRegistryUpdate.h
- engine/Runtime/Asset/Public/PreparedAssetManagerRebind.h
- engine/Runtime/Asset/Private/PreparedAssetRegistryUpdate.cpp
- engine/Runtime/Asset/Private/PreparedAssetManagerRebind.cpp
- engine/Runtime/Serialization/Public/SceneDependencyExtractor.h
- engine/Runtime/Serialization/Private/SceneDependencyExtractor.cpp
- tests/Asset/AssetPublicationTests.cpp

**Modify:**

- engine/Runtime/Asset/CMakeLists.txt
- engine/Runtime/Asset/Public/AssetRegistry.h
- engine/Runtime/Asset/Public/AssetManager.h
- engine/Runtime/Asset/Private/AssetRegistry.cpp
- engine/Runtime/Asset/Private/AssetManager.cpp
- engine/Runtime/Serialization/CMakeLists.txt
- programs/AntEditor/src/AntEditorListener.h
- programs/Sandbox/src/Main.cpp
- tests/CMakeLists.txt
- tests/Asset/AssetRegistryTests.cpp
- tests/Asset/AssetManagerTests.cpp

### RED

- [ ] Prove injected scene extraction derives v2 dependencies and AntAsset does not depend on AntSerialization.
- [ ] Prove prepared additive publication validates duplicate path/ID/type and can publish noexcept after preparation.
- [ ] Prove compatible rebind preserves existing AssetHandle values, cache keys, payloads, acquisition counts, and reference counts for unchanged AssetIds.
- [ ] Prove incompatible rebind or extraction/open failure leaves registry and manager byte-for-byte logically unchanged.
- [ ] Prove pathless recovery consumes one token-owned copy of authoritative Scene v2 bytes, invokes the registered extractor exactly once, prepares dependency acquisitions without a scene-root importer/handle/cache entry or caller-supplied dependency list, and preserves exact Manager/ledger/handle-table/refcount state on abort, stale, moved, or repeated use.
- [ ] Prove identity-based acquisition transfer across ledger roles: an old scene-root acquisition that becomes a pathless scene dependency retains the exact handle, payload, acquisition and saturated reference count with no release/reacquire edge; only identities absent from the desired set enter deferred retirement.
- [ ] Prove the composition roots register extractors before scanning.

### GREEN

- [ ] Add the Asset/Core-only dependency-extractor interface and AssetRegistry registration.
- [ ] Add immutable prepared registry snapshot/update and publish swap.
- [ ] Add prepared AssetManager compatible rebind with deferred retired-release queue.
- [ ] Add `PreparePathlessSceneDependencyAcquisitionReplacement` as a separate provenance path returning the same prepared publication/permit protocol, with token-owned authoritative bytes and a `PathlessSceneDependencies` ledger but no root scene asset.
- [ ] Register Serialization's scene extractor in AntEditor and Sandbox composition roots.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntAssetTests AntSerializationTests AntEditorTests AntSandboxModeTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(AntAssetTests|AntSerializationTests|AntEditorTests|AntSandboxModeTests)$" --output-on-failure
    git diff --check

Commit as feat: stage compatible asset publication.

---

## Task 9: Introduce Editor Document Identity, Selection, Commands, And Lifecycle

**Create:**

- engine/Editor/AntEditor/Public/EditorDocument.h
- engine/Editor/AntEditor/Public/EditorOperationResult.h
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- engine/Editor/AntEditor/Public/EditorObjectRef.h
- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Private/EditorCommand.cpp
- tests/Editor/EditorDocumentTests.cpp
- tests/Editor/EditorSelectionTests.cpp
- tests/Editor/EditorCommandTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/EditorSelection.h
- engine/Editor/AntEditor/Private/EditorSelection.cpp
- engine/Editor/AntEditor/Public/EditorContext.h
- engine/Editor/AntEditor/Private/EditorContext.cpp
- engine/Editor/AntEditor/Public/EditorSceneModel.h
- engine/Editor/AntEditor/Private/EditorSceneModel.cpp
- tests/CMakeLists.txt
- tests/Editor/EditorCoreTests.cpp

### RED

- [ ] Add the dedicated EditorDocumentTests, EditorSelectionTests, and EditorCommandTests targets.
- [ ] Prove EditorObjectRef validates DocumentId, WorldEpoch, stable ID, kind, expected type, and cached runtime handles.
- [ ] Prove ordered Actor/Component multi-selection, primary selection, one batch notification, stale filtering, and clear-on-replacement.
- [ ] Prove typed command payloads reject wrong document/epoch/payload/target before mutation and all adapters use one TryExecute route.
- [ ] Prove NewScene is pathless and dirty, v2 Open is clean, migration/recovery Open is dirty, failed prepare/load/acquire leaves current World/path/selection/ledger/history unchanged, and successful replacement preserves World address while advancing epoch.
- [ ] Prove the public operation taxonomy includes WrongDocument, StaleHistory, StaleObject, SchemaMismatch, StateDiverged, ValidationFailed, MemoryBudgetExceeded, ApplyFailedRolledBack, UndoFailedRolledBack, AssetResolutionFailed, SaveConflict, SaveFailed, UnsupportedAtomicReplace, SaveOutcomeIndeterminate, and RecoveryRequired.
- [ ] Add one reusable document-state probe/assertion helper covering World, selection, CurrentStateId, SavedStateId, DiskSnapshotToken, history cursor, redo tail, asset cache keys/handles/acquisitions/refcounts, and committed observer count. Use it here for the lifecycle and command categories available in Task 9; later tasks must use the same helper for the failure paths they introduce.

### GREEN

- [ ] Make EditorSceneDocument own stable-address World, DocumentId, WorldEpoch, SceneId, path/AssetId/scene handle, selection, dependency ledger, state IDs, lifecycle state, and structured last error.
- [ ] Move current World and scene/dependency acquisition ownership out of EditorContext.
- [ ] Implement one prepared New/Open/Reopen lifecycle path through Scene v2 validation, prepared asset acquisitions, and PreparedWorldReplacement.
- [ ] Add typed EditorCommandInvocation and router metadata/CanExecute/Execute for File.NewScene, File.OpenScene, File.Reopen, and Selection.Replace.
- [ ] Map subsystem diagnostics onto the shared EditorOperationResult categories while retaining exact phase/path/cause details; do not expose ad-hoc boolean success as a public mutation result.
- [ ] Keep temporary EditorContext forwarding only for unmigrated callers; mark it deprecated and forbid ImGui use.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorDocumentTests EditorSelectionTests EditorCommandTests AntEditorTests AntRendererTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorDocumentTests|EditorSelectionTests|EditorCommandTests|AntEditorTests|AntRendererTests)$" --output-on-failure
    git diff --check

Commit as feat: introduce editor scene documents.

---

## Task 10: Implement Document Save, Save As, Recovery, And Storage Reconciliation

**Start Gate:** Task 7's reviewed handle-backed record inspection and bounded
detached `AtomicRecordManifestProjection` are GREEN, and Task 8's reviewed
pathless dependency-only prepared acquisition path is GREEN. Editor code may not
reopen embedded paths, parse private record bytes, synthesize dependency lists,
or emulate either capability.

**Create:**

- engine/Editor/AntEditor/Public/SceneDocumentStorage.h
- engine/Editor/AntEditor/Private/SceneDocumentStorage.cpp
- tests/Editor/SceneDocumentStorageTests.cpp
- tests/Editor/EditorDocumentProcessTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Private/EditorCommand.cpp
- engine/Runtime/Project/Public/ProjectContext.h
- engine/Runtime/Project/Public/ProjectPaths.h
- engine/Runtime/Project/Private/ProjectContext.cpp
- engine/Runtime/Project/Private/ProjectPaths.cpp
- tests/CMakeLists.txt
- tests/Fixtures/SampleProject/Sample.antproject

### RED

- [ ] Add SceneDocumentStorageTests and EditorDocumentProcessTests.
- [ ] Fault initial snapshot, serialize, validate, candidate creation, write, flush, close, re-read, final validation, replacement, reconciliation, state adoption, observer notification, and cleanup.
- [ ] Prove every pre-replace/NotCommitted failure preserves disk, path, DiskSnapshotToken, savepoint, history, and dirty; Committed installs the candidate and cleans state; Indeterminate enters StorageReconciliationRequired without claiming authority.
- [ ] Prove initial/final external modification returns SaveConflict.
- [ ] Prove Open/Save/Save As reject lexical traversal, content-root escape, resolved-link/reparse-point escape, non-project paths, and recovery/journal/lock locations outside the project's canonical Saved root before creating or replacing any file.
- [ ] Prove two processes serialize through the canonical-path cooperative lease and helper termination before/during/after replacement leaves recoverable durable evidence.
- [ ] Prove Save As fork remaps SceneId/object IDs/references/selection, advances epoch, clears history, publishes scene+metadata only if absent, preserves existing handles/refcounts, transfers the dependency ledger, and leaves the original files/asset unchanged.
- [ ] Fault every Save As journal/install/verification/publication/adoption/recovery phase and prove cleanup only removes matching identity-plus-hash provisional files.
- [ ] Prove every unresolved document or project storage issue reserves its complete canonical target set after the ordinary operation returns. A later Save, Save As, recovery, cleanup, or reconciliation must reject any spelling/case/identity alias intersection before candidate creation; cover both a same-process retry and a helper process that was already running when the first operation became Indeterminate.
- [ ] Prove five-second idle recovery policy, newer-valid offer, corrupt rejection, migrated/recovery dirty, and cleanup after save/discard without moving SavedStateId.
- [ ] Use the shared document-state assertion for SaveConflict, SaveFailed, UnsupportedAtomicReplace, and all proven NotCommitted failures. Test SaveOutcomeIndeterminate separately: trustworthy in-memory World/selection/history/StateIds stay unchanged while storage state becomes StorageReconciliationRequired.

### GREEN

- [ ] Implement cooperative lease, DiskSnapshotToken, storage status/error phases, durable regular-save record, and startup reconciliation.
- [ ] Extend ProjectContext/ProjectPaths with handle-resolved project Content and Saved containment checks used by every Open/Save/Save As/recovery/journal/lock path.
- [ ] Implement the exact regular save pipeline from the design with no persistent I/O between final revalidation and replacement.
- [ ] Implement Save As dual-target durable journal, deterministic lease order, atomic install-if-absent, prepared registry/rebind/World/document adoption, and matching-only rollback.
- [ ] Retain unresolved-storage reservations in process and in durable records/journals until authoritative reconciliation or project close. Check the durable reservation headers before lock acquisition, revalidate complete handle-authorized manifests while holding the ordered lease set, and allow only a reconciler claiming the same operation identity to consume the reservation.
- [ ] Implement recovery snapshot scheduling and startup offer/adoption.
- [ ] Add File.Save and File.SaveAs commands; make successful state adoption noexcept and treat post-commit observer/cleanup errors as warnings.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target SceneDocumentStorageTests EditorDocumentProcessTests EditorDocumentTests AntAssetTests AntSerializationTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(SceneDocumentStorageTests|EditorDocumentProcessTests|EditorDocumentTests|AntAssetTests|AntSerializationTests)$" --output-on-failure
    git diff --check

Commit as feat: add recoverable scene document storage.

---

## Task 11: Build The Bounded Transaction Buffer And Unified Replay Kernel

**Create:**

- engine/Editor/AntEditor/Public/Transaction.h
- engine/Editor/AntEditor/Public/TransactionBuffer.h
- engine/Editor/AntEditor/Private/TransactionBuffer.cpp
- engine/Editor/AntEditor/Public/ScopedTransaction.h
- engine/Editor/AntEditor/Private/ScopedTransaction.cpp
- engine/Editor/AntEditor/Public/TransactionChange.h
- engine/Editor/AntEditor/Private/TransactionChange.cpp
- tests/Editor/TransactionBufferTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- tests/CMakeLists.txt

### RED

- [ ] Add TransactionBufferTests with fake property/custom records.
- [ ] Cover root/nested begin, explicit commit/rollback, nested flatten/rollback, destructor rollback, cursor/descriptions, one total record order, no-op and failed redo preservation, successful branching, unique state tokens, and dirty versus saved token semantics.
- [ ] Cover full-entry oldest eviction, 256-entry/256-MiB retained limits, 64-MiB entry/capture/scratch limits, oversize rollback, no partial eviction, and eviction never changing dirty.
- [ ] Prove retained strings, PropertyValue payloads, custom payloads, root/nested local snapshots, rollback reserve, compensation actions, deferred-finalization actions, and container overhead all contribute conservatively to the correct active/scratch/retained counters.
- [ ] Prove diagnostics expose retained entry/byte totals, active capture/rollback bytes, commit/replay scratch bytes, largest entry, per-record-type distribution, eviction/no-op/failure/rollback counts, and history invalidation reason.
- [ ] Cover preflight mismatch for document/epoch/object/schema/value, observer reentry rejection, and state divergence without mutation.
- [ ] Cover record self-restoration, reverse compensation, deferred-finalization inverse cleanup, RecoveryRequired on compensation failure, and the same protocol for root/nested/destructor rollback, undo, and redo.
- [ ] Cover semantic custom compaction only for proven inverse pairs.
- [ ] Use the shared document-state assertion for WrongDocument, StaleHistory, StaleObject, SchemaMismatch, StateDiverged, MemoryBudgetExceeded, ApplyFailedRolledBack, and UndoFailedRolledBack. Test failed compensation separately as the only transaction path that enters RecoveryRequired.

### GREEN

- [ ] Implement editor-main-thread states and document-owned RecoveryRequired authority.
- [ ] Implement immutable retained entries with unified record variant, one cursor, Before/AfterStateId, affected IDs, and conservative accounting.
- [ ] Implement two-phase prepare/apply/finalize, reverse undo, forward redo, compensation, deferred observer publication, and diagnostics.
- [ ] Make Scope destructor noexcept and route rollback failure into document recovery.
- [ ] Enforce the design's default budgets and expose counters.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target TransactionBufferTests EditorDocumentTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(TransactionBufferTests|EditorDocumentTests)$" --output-on-failure
    git diff --check

Commit as feat: add bounded editor transaction kernel.

---

## Task 12: Add Reflection Object Capture And Generic Property Deltas

**Create:**

- engine/Editor/AntEditor/Public/ObjectTransactor.h
- engine/Editor/AntEditor/Private/ObjectTransactor.cpp
- tests/Editor/EditorPropertyTransactionTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/Transaction.h
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- tests/CMakeLists.txt

### RED

- [ ] Add EditorPropertyTransactionTests covering each current PropertyValue kind.
- [ ] Prove first Modify captures one before snapshot per root and each nested scope has a local rollback snapshot.
- [ ] Prove commit resolves targets/schema again, captures after, produces compact semantic deltas in marker position, drops unchanged objects, and preserves custom/property total order.
- [ ] Prove generic/custom overlap on one object/property is rejected before mutation.
- [ ] Prove validation/setter failure, multi-object failure, stale target, schema mismatch, and divergence leave every target/history/redo/dirty unchanged.
- [ ] Use the shared document-state assertion for ValidationFailed and every property-capture/replay failure before accepting the task.
- [ ] Prove earlier property history applies after delete undo restores the same authored ID with a new runtime generation.

### GREEN

- [ ] Implement document-bound ObjectTransactor resolution through SceneObjectRegistry and reflection metadata.
- [ ] Implement lazy before capture, nested local snapshots, after capture, semantic diff, explicit PropertyValue deltas, and budget charging.
- [ ] Implement strong setter replay with current-value expectations and schema fingerprint validation.
- [ ] Attach one ObjectTransactor and TransactionBuffer to each EditorSceneDocument; no global buffer.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorPropertyTransactionTests TransactionBufferTests AntReflectionTests AntSceneTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorPropertyTransactionTests|TransactionBufferTests|AntReflectionTests|AntSceneTests)$" --output-on-failure
    git diff --check

Commit as feat: capture reflected editor property deltas.

---

## Task 13: Complete Typed Command And Gesture Sessions

**Modify:**

- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Private/EditorCommand.cpp
- engine/Editor/AntEditor/Public/EditorSelection.h
- engine/Editor/AntEditor/Private/EditorSelection.cpp
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- tests/Editor/EditorCommandTests.cpp
- tests/Editor/EditorSelectionTests.cpp
- tests/Editor/EditorPropertyTransactionTests.cpp

### RED

- [ ] Cover complete command metadata, dynamic Undo/Redo labels, CanExecute, and typed payload variants for all approved command IDs.
- [ ] Prove File.OpenScene, Selection.Replace, Property.SetValue, and Transform.Edit enter the same router path from distinct input-source adapters.
- [ ] Cover Begin/Update/Commit/Cancel tokens bound to document, epoch, command, GestureId, merge key, and frozen ordered target set.
- [ ] Reject forged/stale tokens, wrong update payload, duplicate commit/cancel, update after cancel, selection changes redirecting targets, and ClosePending ordinary mutation.
- [ ] Prove Escape/final validation/stale target rolls back preview with no history/dirty/redo change and multi-frame updates produce one entry.

### GREEN

- [ ] Implement all command IDs and typed payload/value validation.
- [ ] Implement non-forgeable gesture storage owned by the router, not panels.
- [ ] Route Property.SetValue and Transform.Edit sessions through ScopedTransaction/ObjectTransactor.
- [ ] Add Edit.Undo/Edit.Redo routing and labels; retain selection as command-owned but non-transactional.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorCommandTests EditorSelectionTests EditorPropertyTransactionTests TransactionBufferTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorCommandTests|EditorSelectionTests|EditorPropertyTransactionTests|TransactionBufferTests)$" --output-on-failure
    git diff --check

Commit as feat: route typed editor command gestures.

---

## Task 14: Migrate Inspector And Viewport Property/Transform Editing

**Modify:**

- engine/Editor/AntEditor/Public/EditorInspectorModel.h
- engine/Editor/AntEditor/Private/EditorInspectorModel.cpp
- engine/Editor/AntEditor/Private/ImGui/InspectorPanel.cpp
- engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp
- engine/Editor/AntEditor/Private/ImGui/EditorImGuiPanels.h
- tests/Editor/EditorPropertyTransactionTests.cpp
- tests/Editor/EditorCoreTests.cpp
- tests/Editor/AntEditorRunModeTests.cpp

### RED

- [ ] Cover label, numeric, text, transform, and ordinary reflected AutomaticValue edits through command sessions.
- [ ] Cover activation/frozen targets, interactive preview, deactivation/Enter/focus commit, Escape cancel, unchanged no-op, and multi-object atomic edit.
- [ ] Cover viewport translate/rotate/scale gesture labels and merge keys; zero movement never starts a transaction.
- [ ] Add source guards that fail while Inspector owns undo/redo vectors or either panel mutates Actor/Component/World directly.

### GREEN

- [ ] Replace Inspector private undo/redo with ObjectTransactor and immediately delete its stacks and migration code.
- [ ] Render reflection-driven rows and use command gestures for all supported values.
- [ ] Add viewport pending gesture semantics and command-only transform previews.
- [ ] Keep pointers frame-local and stable ImGui identity based on SceneObjectId.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorPropertyTransactionTests AntEditorTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorPropertyTransactionTests|AntEditorTests)$" --output-on-failure
    rg -n "m_UndoStack|m_RedoStack|SpawnActor|SetRelativeTransform|SetLabel" engine/Editor/AntEditor/Private/ImGui engine/Editor/AntEditor/Public/EditorInspectorModel.h engine/Editor/AntEditor/Private/EditorInspectorModel.cpp
    git diff --check

Commit as feat: transact inspector and viewport edits.

---

## Task 15: Implement Structural Transaction Changes And Hierarchy Commands

**Start Gate:** Task 4B's reviewed `WorldMutationBatch::StageAuthoredProperty`
contract and tests are GREEN, so create/restore/duplicate changes can configure
sealed provisional objects without retaining or exposing mutable raw pointers.
Task 3E's paired Scene-neutral external publication hook, Task 8's staged asset
acquisition ledger, and Task 9's document/selection aggregate must also be GREEN.

**Create:**

- engine/Editor/AntEditor/Private/StructuralTransactionChanges.h
- engine/Editor/AntEditor/Private/StructuralTransactionChanges.cpp
- tests/Editor/EditorStructuralTransactionTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Private/EditorCommand.cpp
- engine/Editor/AntEditor/Private/ImGui/SceneHierarchyPanel.cpp
- engine/Editor/AntEditor/Private/ImGui/EditorDockspacePanel.cpp
- tests/CMakeLists.txt
- tests/Editor/EditorCommandTests.cpp
- tests/Editor/EditorSelectionTests.cpp

### RED

- [ ] Add EditorStructuralTransactionTests for Actor/Component create, delete, duplicate, root replacement, attach, and detach undo/redo.
- [ ] Prove duplicate allocates all-new IDs and remaps only references inside the duplicate closure.
- [ ] Prove delete snapshots/restores type, IDs, authored order, root, hierarchy/sibling order, Serializable and required live AutomaticValue state, optional external-reference patches, selection, assets, and lifecycle.
- [ ] Prove required external references, invalid root removal, cross-Actor attachment, cycles, invalid parents, and lifecycle faults fail without partial detach/publication.
- [ ] Prove retirement sees the old asset ledger/selection, the paired batch hook installs the prebuilt new ledger/selection after mechanical graph publication and before activation, activation sees the new view, and any compensated rollback restores the old external view before old-object reactivation with no early observer or asset release.
- [ ] Use the shared document-state assertion for every ordinary structural preparation/apply/finalization failure; only an injected inverse-cleanup/compensation failure may enter RecoveryRequired.
- [ ] Prove custom create/delete and attach/restore compact only on semantic equivalence.
- [ ] Source guard direct World/Actor structural mutation from Hierarchy.

### GREEN

- [ ] Implement immutable structural changes using SceneObjectId and WorldMutationBatch, never retained raw pointers.
- [ ] Reserve deleted IDs while entries are retained; release reservations on eviction/invalidation.
- [ ] Queue lifecycle/selection notifications and asset releases only after complete publication.
- [ ] Build the immutable Scene-neutral external publication payload and paired noexcept/no-allocation publish/rollback callbacks used by WorldMutationBatch; keep retired assets and old selection storage alive until the final transaction outcome.
- [ ] Add Scene.CreateActor, Scene.CreateComponent, Edit.Delete, Edit.Duplicate, Scene.Attach, and Scene.Detach commands.
- [ ] Render true persisted hierarchy and route Hierarchy selection/actions only through commands.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorStructuralTransactionTests EditorCommandTests EditorSelectionTests AntSceneTests AntScriptTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorStructuralTransactionTests|EditorCommandTests|EditorSelectionTests|AntSceneTests|AntScriptTests)$" --output-on-failure
    git diff --check

Commit as feat: transact editor scene structure.

---

## Task 16: Implement Transactional Asset Assignment And Asset Browser Commands

**Create:**

- engine/Editor/AntEditor/Private/AssetTransactionChange.h
- engine/Editor/AntEditor/Private/AssetTransactionChange.cpp
- tests/Editor/EditorAssetTransactionTests.cpp

**Modify:**

- engine/Editor/AntEditor/CMakeLists.txt
- engine/Editor/AntEditor/Public/EditorAssetBrowserModel.h
- engine/Editor/AntEditor/Private/EditorAssetBrowserModel.cpp
- engine/Editor/AntEditor/Private/ImGui/AssetBrowserPanel.cpp
- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Private/EditorCommand.cpp
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Private/EditorSceneDocument.cpp
- tests/CMakeLists.txt
- tests/Editor/EditorCoreTests.cpp
- tests/Asset/AssetManagerTests.cpp

### RED

- [ ] Add EditorAssetTransactionTests covering assignment acquire/swap/release and exact reference/acquisition counts across commit/undo/redo/delete/restore.
- [ ] Fault lookup, type validation, acquisition, binding, deferred old release, replay, and compensation; preserve old authored/runtime state on ordinary failure and enter RecoveryRequired only when compensation cannot restore.
- [ ] Use the shared document-state assertion for AssetResolutionFailed and every ordinary asset-change failure, including exact asset cache/handle/acquisition/reference-count preservation.
- [ ] Prove failed scene open preserves loaded count, cache keys, handles, and refcounts.
- [ ] Prove registry rescan dependencies come from Scene v2, not stale sidecar lists.
- [ ] Source guard AssetBrowser direct spawn/component/root/asset mutation.

### GREEN

- [ ] Implement CustomChange asset assignment with prepared new acquisition and deferred old release.
- [ ] Make EditorSceneDocument's dependency ledger authoritative and update it transactionally.
- [ ] Route scene opening, renderable Actor creation, mesh/material assignment, and selection through typed commands.
- [ ] Remove the AssetBrowser's final direct mutation forwarding.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target EditorAssetTransactionTests AntEditorTests AntAssetTests AntSerializationTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(EditorAssetTransactionTests|AntEditorTests|AntAssetTests|AntSerializationTests)$" --output-on-failure
    git diff --check

Commit as feat: transact editor asset changes.

---

## Task 17: Complete Menus, Startup Scene, Close UX, And Mutation Boundaries

**Create:**

- tests/Editor/M10ArchitectureGuardTests.cpp

**Modify:**

- engine/Editor/AntEditor/Public/EditorContext.h
- engine/Editor/AntEditor/Private/EditorContext.cpp
- engine/Editor/AntEditor/Private/ImGui/EditorDockspacePanel.cpp
- engine/Editor/AntEditor/Private/ImGui/EditorImGuiPanels.h
- programs/AntEditor/src/AntEditorListener.h
- programs/AntEditor/src/AntEditorRunMode.h
- programs/AntEditor/src/Main.cpp
- programs/AntEditor/CMakeLists.txt
- tests/CMakeLists.txt
- tests/Editor/EditorCommandTests.cpp
- tests/Editor/EditorDocumentTests.cpp
- tests/Editor/EditorDocumentProcessTests.cpp
- tests/Editor/AntEditorRunModeTests.cpp

**Delete:**

- programs/AntEditor/src/AntEditorDemoScene.h

### RED

- [ ] Cover File/Edit menus, shortcuts, CanExecute, dynamic Undo/Redo descriptions, ordered multi-selection, and one batched notification.
- [ ] Cover clean close, busy defer, dirty Save/SaveAs/Discard/Cancel, save failure cancellation, repeated close coalescing, and continuation-protected Open/Reopen/New/ProjectSwitch.
- [ ] Prove ClosePending allows only Save/SaveAs/Discard/CancelClose and ordinary mutation fails.
- [ ] Prove smoke/max-frame bypass requires an explicit temporary-project AllowDiscard policy and cannot silently bypass a user project.
- [ ] Prove normal startup loads StartupScene, verifies v2 dependencies, and fails missing/corrupt startup with structured diagnostics instead of demo construction.
- [ ] Add M10ArchitectureGuardTests for every source/module rule in the design.

### GREEN

- [ ] Complete menu and shortcut adapters over EditorCommandRouter.
- [ ] Implement the shared dirty-document replacement continuation and Save/Discard/Cancel modal.
- [ ] Connect Application deferred close resolution to EditorSceneDocument lifecycle state.
- [ ] Load project StartupScene before rendering and remove normal demo startup.
- [ ] Remove mutable World forwarding from panels and then remove deprecated EditorContext mutation access entirely.
- [ ] Enforce no Editor headers in Runtime, no Reflection-to-Scene link/include, no global transaction buffer, no raw retained object/property/UI pointers, and no direct panel mutations.

Run:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target M10ArchitectureGuardTests EditorCommandTests EditorDocumentTests EditorDocumentProcessTests AntEditorTests AntEditor
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "^(M10ArchitectureGuardTests|EditorCommandTests|EditorDocumentTests|EditorDocumentProcessTests|AntEditorTests|AntEditorSmoke|AntEditorInvalidProject|AntEditorMissingProjectValue|AntEditorInvalidContentRoot)$" --output-on-failure
    git diff --check

Commit as feat: close editor authoring command boundaries.

---

## Task 18: Add End-To-End Document Smoke, Stress, And Completion Evidence

**Modify:**

- programs/AntEditor/src/AntEditorListener.h
- programs/AntEditor/src/AntEditorRunMode.h
- tests/CMakeLists.txt
- tests/Editor/EditorDocumentProcessTests.cpp
- tests/Editor/TransactionBufferTests.cpp
- tests/Fixtures/SampleProject/Content/Scenes/Startup.antscene
- docs/superpowers/plans/2026-07-21-milestone-10-editor-authoring-core.md
- docs/superpowers/specs/2026-07-21-milestone-10-editor-authoring-core-design.md

### RED

- [ ] Add one temporary-project ANT_EDITOR_DOCUMENT_SMOKE_RESULT lane that fails before the complete open/edit/create/duplicate/attach/assign/delete/undo/redo/save/close/reopen/verify sequence exists.
- [ ] Require exact frame, presented-frame, draw, and pass counters, backend name, validation status, no unexpected Fatal/Error records, and field-by-field identity/hierarchy/reference/selection/asset/dirty verification.
- [ ] Add the 10,000-object transform fixture, repeated create/delete/undo/redo leak fixture, repeated idle/no-op allocation fixture, and RelWithDebInfo budget assertions.
- [ ] Add a table-driven completeness test that exercises every shared EditorOperationResult category through its production subsystem and checks the common unchanged-state guarantee, with the documented RecoveryRequired and SaveOutcomeIndeterminate exceptions asserted separately.

### GREEN

- [ ] Copy SampleProject to a temporary same-volume directory for every write-capable process test; never modify checked-in fixtures.
- [ ] Emit exactly one structured final smoke record and fail on missing/duplicate/mismatched fields.
- [ ] Preserve the existing D3D12 validation and exact render-counter authority while adding document assertions.
- [ ] Mark design and plan Implemented and verified only after all gates and final review are clean.

Run the complete gate:

    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --preset windows-vs2026
    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure
    G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-relwithdebinfo --target TransactionBufferTests
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-relwithdebinfo -R "^TransactionBufferTests$" --output-on-failure
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "SceneDocumentStorageTests|EditorDocumentProcessTests" --output-on-failure
    G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug -R "AntEditorNullRHIDocumentSmoke|AntEditorD3D12DocumentSmoke" --output-on-failure
    git diff --check

Then:

- [ ] Request an independent whole-branch review of git merge-base master HEAD..HEAD.
- [ ] Fix every Critical and Important finding and rerun affected focused tests plus the full Debug gate.
- [ ] Record exact commits, RED/GREEN evidence, test counts, smoke counters, storage backend/volume, memory measurements, source guards, and final review verdict in this plan.
- [ ] Leave the branch/worktree intact. Do not merge or push without explicit user authorization.

Commit as docs: close milestone 10 editor authoring core.

## Completion Checklist

- [ ] Tasks 0-18 each have RED evidence, GREEN evidence, a focused commit, and clean task review.
- [ ] All approved design completion criteria are mapped to an executable test or named source guard.
- [ ] Full Debug configure/build/CTest passes from fresh current sources.
- [ ] RelWithDebInfo transaction stress passes under configured budgets.
- [ ] Windows same-volume storage process tests pass and report the tested backend.
- [ ] AntEditor NullRHI and D3D12 document smokes pass from temporary projects with exact structured counters.
- [ ] No checked-in fixture was modified by a process test.
- [ ] git diff --check and M10 architecture guards pass.
- [ ] Independent whole-branch review reports no Critical or Important issue.
- [ ] Branch remains unmerged and unpushed pending user direction.
