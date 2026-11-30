# Milestone 10 Editor Authoring Core Design

**Date:** 2026-07-21

**Status:** Historical proposal. See the [implemented document design](../../adr/0001-scene-document-transactions.md) and [milestone validation](../../architecture/milestone-10-closure.md) for the current contracts.

**Revision:** 1

**Scope:** Replace AntEditor's panel-local editing state with a production-grade single-scene document, stable authored identity, a bounded UE-inspired object transactor, complete Scene v2 persistence, centralized selection and command routing, atomic save, and real editor verification.

## Context

The Phase 2 roadmap defines Milestone 10 as Editor Document And Transaction. Its intended outcome is correct: opening, saving, dirty tracking, selection, commands, and undo/redo must be model-level editor systems rather than ImGui behavior.

The live implementation is still short of that boundary:

- EditorContext directly owns the World, EditorSelection, project state, asset services, and scene asset acquisitions.
- AntEditor opens a project and then constructs a demo World instead of opening the project's startup scene as a document.
- InspectorPanel owns an EditorInspectorModel, and that model owns a private property-only undo and redo stack.
- Label, transform, hierarchy, asset-browser actor creation, and scene loading still mutate EditorContext or World directly.
- The current inspector record has no document instance, world epoch, saved-state relation, schema fingerprint, grouping, or structural restore protocol.
- ActorHandle has slot generation safety, while ComponentHandle is currently actor-local and created with generation 1.
- Ant::Serialization::SceneDocument is a disk parse model, not an active editor document.
- SceneSerializer supports flat AntScene 0/1 data, but save-time numeric IDs are reassigned from traversal order and are not authored identity.
- The current serialized format does not preserve root identity, attachment hierarchy, general SceneObjectReference values, or every authored component field.
- SceneSerializer stages the currently supported World representation, but EditorContext can replace the live World before a later dependency-resolution failure.
- Scene saving returns text and diagnostics but has no document path, savepoint, external-modification check, atomic replace, recovery snapshot, or close gate.

This design intentionally makes M10 deeper than the original milestone boundary. Stable Actor and Component identity, Scene v2 hierarchy and reference persistence, transactional dependency resolution, and atomic save are pulled into M10 because a trustworthy structural transaction system cannot be correct without them.

Prefab authoring, renderer work, scripting, collaborative editing, and UE's Package/Blueprint transaction machinery remain outside this scope.

## UE Source Study Basis

The design was checked against the local UE 5.8 source at D:\Epic\ue5\UE_5.8\UnrealEngine. Line references below describe that audited checkout and are evidence for semantics, not APIs to copy verbatim.

Concepts retained:

- Object modification captures state before mutation, while property notifications remain a separate concern: Engine/Source/Runtime/CoreUObject/Private/UObject/Obj.cpp:520-545,1651-1678 and Engine/Source/Editor/PropertyEditor/Private/PropertyHandleImpl.cpp:539-698.
- One interactive widget gesture becomes one transaction rather than one entry per preview frame: Engine/Source/Editor/PropertyEditor/Private/UserInterface/PropertyEditor/SPropertyEditorNumeric.h:508-598.
- Viewport manipulation starts pending, activates on real movement, and commits or cancels once: Engine/Source/Editor/UnrealEd/Private/LevelEditorViewport.cpp:3723-3765,3855-3865,4786-4791.
- Structural operations include every participating object, container, parent, reference patch, and selection effect: Engine/Source/Editor/UnrealEd/Private/EditorEngine.cpp:5422-5463, Engine/Source/Editor/UnrealEd/Private/EditorActor.cpp:1404-1488, and Engine/Source/Editor/LevelEditor/Private/LevelEditorActions.cpp:860-883.
- A user save moves the clean baseline only on success, and autosave is not that baseline: Engine/Source/Runtime/CoreUObject/Private/UObject/SavePackage2.cpp:3597-3605 and Engine/Source/Editor/UnrealEd/Private/FileHelpers.cpp:3471-3483.
- Save/Discard/Cancel close gating and command Execute/CanExecute separation are model-level protocols: Engine/Source/Editor/MainFrame/Private/Frame/MainFrameHandler.h:72-165, Engine/Source/Editor/UnrealEd/Private/FileHelpers.cpp:4684-4808, and Engine/Source/Runtime/Slate/Private/Framework/Commands/UICommandList.cpp:124-145,203-241.

Complexity deliberately not copied:

- UE retains serialized whole-object transaction records in Engine/Source/Editor/UnrealEd/Private/EditorTransaction.cpp:90-143,701-720; Ant uses whole-object state only as temporary capture and retains property deltas.
- UE's global GEditor/GUndo, Package enumeration, GC/PendingKill resurrection, name/Outer replacement lookup, Blueprint annotations, toolkit modes, and persistent tab workflow remain out of M10.
- UE transaction cancel does not provide the all-or-nothing rollback contract required here; Ant requires explicit rollback and compensation for every cancellation and failure.

## Design Verdict

M10 will use a hybrid transactor:

1. Generic reflected-object capture provides automatic undo for ordinary opt-in properties.
2. Root commit compacts captured state into explicit changed-property before/after deltas.
3. Typed custom changes own operations with lifetime, hierarchy, reference, or asset-acquisition semantics.
4. Every committed record is bound to one document instance, one World epoch, stable authored object identity, and a compatible reflection schema.
5. Document state, savepoint state, transaction history, selection, and asset acquisitions move only at complete consistency boundaries.

This retains the strongest UE concepts:

- scoped transaction grouping;
- first before-state plus final after-state;
- root transaction finalization;
- undo in reverse order and redo in forward order;
- no-op removal;
- redo preservation for cancelled or no-op edits;
- complete-entry memory budgeting;
- model-level selection and command routing;
- dirty state coupled to a successful save baseline.

It deliberately avoids:

- a global GUndo or GEditor;
- raw UObject-style binary snapshots;
- Package dirty side effects;
- GC retention and PendingKill resurrection;
- object replacement by name or Outer path;
- Blueprint, CDO, Archetype, annotation, and hot-reload special cases;
- cancellation that discards history without restoring the model;
- persistent undo history on disk.

## Goals

- Make EditorSceneDocument the single authority for the active authored scene.
- Keep the document's World address stable for renderer integration.
- Open the configured project startup scene instead of constructing the demo scene on the normal editor path.
- Support a new unsaved scene and Save As without publishing a partial scene asset.
- Provide stable authored identity for every Actor and Component.
- Persist stable IDs, hierarchy, object references, asset references, and authored properties in Scene v2.
- Provide automatic undo and redo for ordinary reflected AutomaticValue properties.
- Provide correct custom transactions for property edits with side effects, transforms, Actor and Component creation/deletion, duplicate, attach/detach, root changes, and asset assignment.
- Make one user gesture produce at most one committed history entry.
- Make undo and redo deterministic, bounded, diagnosable, and document-local.
- Guarantee that an ordinary operation either commits completely or leaves no observable change.
- Make committed dirty state equal to the current-state/savepoint relation, while pending mutation and recovery state are explicit additional user-visible dirty reasons.
- Make open/reload all-or-nothing across parsing, object construction, hierarchy, references, asset acquisition, and publication.
- Make save validate a complete immutable snapshot and atomically replace the target file.
- Detect external file modification visible at initial or final revalidation before overwriting a scene.
- Provide recovery snapshots that never masquerade as user saves.
- Centralize command routing and selection outside ImGui panels.
- Exercise the complete flow in real AntEditor NullRHI and D3D12 smokes.

## Non-goals

- Persisting undo or redo history across process restart.
- Multi-document tabs or a general asset-editor toolkit.
- Collaborative or networked editing.
- UE Package, source-control checkout, CDO, Archetype, Blueprint, construction-script annotation, or GC transaction behavior.
- Automatically transacting arbitrary runtime caches or every reflected object in the engine.
- Prefab creation, prefab instances, or override tracking.
- RenderGraph, PBR, visibility, shadow, scripting, cook, or stage work.
- An unlimited history.
- Silent best-effort recovery after an uncompensated transaction failure.

## Options Considered

### Option A: Full object snapshots

Capture and retain complete transactional state before and after every modified object.

This gives automatic coverage but makes history scale with entire objects, makes runtime caches easy to restore incorrectly, and does not remove the need for explicit lifetime handling. It is rejected as the retained representation.

### Option B: Explicit typed commands only

Require every mutation to define its own before/after data and apply/revert behavior.

This has precise intent and compact storage, but generic inspector editing does not scale and the boilerplate encourages bypasses. It is rejected as the sole transaction mechanism.

### Option C: Generic capture compacted to property deltas plus typed structural changes

Capture AutomaticValue reflected properties lazily, retain only changed tagged properties at root commit, and require custom changes for structural or side-effectful operations.

This is selected. It provides automatic coverage while retaining explicit control over lifetime, hierarchy, references, assets, and failure recovery.

## Architecture And Ownership

The editor-side ownership model becomes:

    EditorContext
    |-- ProjectContext
    |-- AssetRegistry
    |-- AssetManager
    |-- TypeRegistry
    |-- EditorCommandRouter
    +-- EditorSceneDocument
        |-- stable-address Scene::World
        |   +-- SceneObjectRegistry
        |-- EditorSelection
        |-- ObjectTransactor
        |-- SceneDocumentStorage
        |-- scene asset handle
        +-- dependency acquisition ledger

EditorContext remains the composition root. Existing forwarding calls are frozen behind a migration allowlist: no new call site can be added, each panel loses mutable forwarding in the slice that migrates that panel, and Slice 10 removes the final non-panel forwarding residue before M10 completion. Until its assigned migration slice, an unchanged legacy panel can keep only its already allowlisted access so every intermediate slice remains buildable; it cannot adopt any new mutation path.

The renderer receives a stable read-only World view or a stable pointer whose mutation authority remains inside EditorSceneDocument. Replacing document content uses PreparedWorldReplacement and must not replace the containing World object's address.

Dependency rules:

- Core owns Guid, Result, diagnostics primitives, the pure strongly typed SceneObjectId value, and reusable atomic-file support.
- Reflection owns transactional property metadata and deterministic schema fingerprints.
- Scene owns runtime lifetime, runtime handles, SceneObjectId allocation/registration/resolution/lifecycle semantics, and object-ID validation.
- Serialization owns the Scene v2 DTO, validation, migration, deterministic text conversion, and staging-world construction.
- Asset remains independent of Editor. Scene dependency metadata is derived from serialized references.
- AntEditor owns documents, selections, command routing, transactions, storage policy, savepoints, recovery, and UI adapters.
- Runtime modules never include Editor transaction headers.

## Stable Authored Identity

### Scene object IDs

SceneObjectId is a strongly typed non-zero Ant::Guid. Every authored Actor and Component owns one.

The canonical value type is physically defined in Core as Ant::Scene::SceneObjectId so Reflection can carry SceneObjectReference values without depending on Scene. Core provides only value semantics, parsing, formatting, hashing, and zero checks. Scene owns all allocation, registry, resolution, kind, type, and lifetime behavior. Reflection must not acquire an AntScene dependency.

Creation rules:

- New authored objects receive Guid::NewGuid().
- Duplicate creates new IDs for every copied object and remaps references within the copied closure.
- Scene v2 load supplies IDs from disk.
- Legacy v0/v1 migration derives deterministic GUIDs from the persistent scene asset ID, legacy numeric ID, and object kind.
- Duplicate or zero IDs are validation errors.

Actor and Component IDs survive save/reopen. They are authored identity, not storage indices and not transaction-local identifiers.

### Runtime handles

ActorHandle and ComponentHandle remain runtime access capabilities:

- ActorHandle continues to use slot index plus generation.
- Component storage becomes a generation-slot table rather than a vector whose components always use generation 1.
- Removing a Component advances the slot generation before reuse.
- An ActorHandle accompanies a ComponentHandle when resolving through Actor-local APIs.
- World validates that a resolved runtime object still owns the expected authored ID.

### Editor object references

Transaction and selection targets use:

    EditorObjectRef
      DocumentId
      WorldEpoch
      SceneObjectId
      ObjectKind
      optional cached ActorHandle
      optional cached ComponentHandle

DocumentId is a non-zero Guid allocated for one open editor-document instance.

WorldEpoch is a monotonically increasing document-local value. It advances on close, reload, successful whole-World replacement, and any intentional invalidation of all live-object bindings.

SceneObjectId is authoritative. Cached runtime handles accelerate resolution and detect unexpected divergence. Objects are never rebound by display name, runtime slot alone, raw pointer, or property-panel path.

Delete undo explicitly restores the same authored IDs from the structural record. This is the only allowed resurrection path. An unrelated object cannot claim a previously used ID.

## SceneObjectRegistry

World owns a neutral SceneObjectRegistry that:

- maps Actor SceneObjectId to ActorHandle;
- maps Component SceneObjectId to owning ActorHandle plus ComponentHandle;
- rejects duplicate registration;
- removes registration before physical destruction;
- updates mappings after structural restoration;
- resolves SceneObjectReference values;
- validates object kind and expected reflected type;
- provides a deterministic snapshot for validation and serialization.

Registry publication follows:

1. Allocate object storage in staging state.
2. Bind authored identity.
3. Register identity only after rollback storage exists.
4. Publish lifecycle only after the complete graph is valid.

Failed staging or failed rollback removes every provisional registration.

EditorSceneDocument accesses the registry through World and never owns a second registry.

## WorldMutationBatch

Scene provides a neutral WorldMutationBatch for local structural edits. It has no Editor dependency.

The batch owns:

- provisional Actor and Component slots;
- component generation and authored-order changes;
- provisional SceneObjectRegistry entries;
- pre-reserved rollback storage;
- deferred registration and lifecycle actions;
- exact old/new root and attachment topology;
- a no-throw abort path that contains lifecycle cleanup failures in diagnostics.

Actor/Component allocation, removal, and hierarchy changes used by structural transactions occur inside a batch. Prepare performs fallible allocation and validation. Apply makes provisional state resolvable through TransactionExecutionContext without publishing it to ordinary World iteration. Commit publishes the prepared state and deferred lifecycle as the transaction manager's finalization step. Abort removes provisional state and restores the prior live topology.

Runtime handles are rebuilt caches. Structural logical restore and reference remap use SceneObjectId.

For open, reload, and Save As, Scene also provides PreparedWorldReplacement. Its fallible preparation phase builds the complete replacement storage, generation tables, registry, authored order, hierarchy, and rollback/retirement state outside the live World. World::CommitPreparedReplacement consumes it with a noexcept operation that swaps only the World's internal content holders; it neither moves nor destroys the containing World object. The World address observed by the renderer therefore remains stable.

Prepared document state explicitly excludes the World object. On the editor main thread, World content, selection, acquisition ledger, identity, path, state IDs, and history publish through prebuilt noexcept swaps with observers suppressed until every swap completes. No reader can observe a boundary between those swaps. Retired World contents and old acquisitions are destroyed or released only after the new state is fully visible, through pre-reserved cleanup actions whose failures are diagnosed without reverting a committed publication.

## Actor Type Catalog

Scene gains a frozen ActorTypeCatalog parallel to the existing reflected Component construction path.

Each entry contains a stable reflected type name, base-type relation, and factory that can construct the Actor into deferred World storage without publishing registration or BeginPlay.

The base Actor type is registered immediately. Future derived Actor types participate only after explicit registration. Scene v2 and structural snapshots store the catalog type name; unknown or non-constructible Actor types fail before publication.

World::SpawnActorByType and staging serializers use this catalog. They never hard-code every serialized Actor to the base Actor class.

## Reflection Transaction Contract

### Property transaction policy

PropertyInfo gains one explicit PropertyTransactionPolicy:

    NotTransactional
    AutomaticValue
    CustomChange

The policy is independent of PropertyFlags::Serializable:

- Serializable controls authored scene persistence.
- AutomaticValue enables ordinary reflected before/after capture.
- CustomChange requires a command-specific ITransactionChange and cannot enter generic capture.
- NotTransactional excludes ordinary property history but does not erase a Serializable authored value from structural create/delete snapshots.
- Transient does not automatically imply NotTransactional.
- ReadOnly cannot be mutated through ordinary editor commands.
- Runtime handles, renderer resources, caches, and derived state use NotTransactional.
- AssetReference with runtime acquisition or binding semantics uses CustomChange; a pure-data AssetReference with a strong value setter can use AutomaticValue.

### Property identity

Property transaction identity contains:

    declaring reflected type name
    canonical property name or path
    PropertyValueType
    PropertyTransactionPolicy
    reflection schema fingerprint

History is session-only, so property GUIDs are unnecessary. A rename or type change alters the schema fingerprint and invalidates incompatible history instead of guessing a migration.

TypeRegistry computes a deterministic fingerprint from frozen type names, inheritance, ordered property descriptors, value types, and transaction policy. Process-local TypeId addresses are never serialized into history or scene data.

### Getter and setter guarantees

AutomaticValue capture requires:

- a side-effect-free getter;
- validation that does not mutate;
- setter failure leaves the object unchanged;
- successful setters change only declared transactional or documented derived state;
- callbacks cannot synchronously begin another root transaction.

Default generated value setters must satisfy the strong failure guarantee.

A property that changes asset acquisitions, object lifetime, hierarchy, registration, or multiple independently fallible subsystems uses CustomChange.

### Transaction snapshots

ObjectPropertySnapshot contains tagged PropertyValue entries for all AutomaticValue properties supported by current reflection.

M10 supports every current PropertyValue kind, including AssetReference and the completed SceneObjectReference representation. Container types without reflection descriptors remain custom changes until reflection has an explicit container contract; the transactor never infers memory layout or array offsets.

## ObjectTransactor

### Ownership and state

One ObjectTransactor belongs to exactly one EditorSceneDocument. There is no global transaction buffer.

It is editor-main-thread confined. Its states are:

    Idle
    Recording
    Committing
    RollingBack
    Undoing
    Redoing

Begin is valid only in Idle or as a nested scope inside Recording. Undo and redo are valid only in Idle. Save and World replacement are disabled while a transaction is active. Observer callbacks cannot synchronously re-enter mutation.

EditorSceneDocument lifecycle is the only RecoveryRequired authority. When the document enters it, ObjectTransactor is frozen and cannot begin, replay, or mutate until document recovery resets it.

### Transaction entry

A committed entry contains:

    TransactionId
    DocumentId and WorldEpoch
    description and command context
    BeforeStateId and AfterStateId
    one ordered TransactionRecord stream
    affected SceneObjectIds
    conservative retained-memory cost

TransactionRecord is a variant of ObjectPropertyDelta and an immutable custom change. Undo and redo operate on this one total order; separate record arrays are forbidden.

It contains no raw object, PropertyInfo, panel, UI, registry-node, or filesystem pointers.

### Generic object capture

The first Modify(EditorObjectRef) in a root transaction:

1. resolves document, epoch, stable ID, runtime generation, reflected type, and schema;
2. inserts an object-capture marker at the current record-stream position;
3. captures all AutomaticValue properties;
4. charges active-capture budget before mutation;
5. records one before snapshot.

Repeated Modify calls do not duplicate the before snapshot.

At root commit:

1. resolve every captured target again;
2. capture after snapshots;
3. compare values using semantic PropertyValue equality;
4. replace each capture marker in place with one ObjectPropertyDelta containing explicit before and after values;
5. discard unchanged objects and temporary full snapshots;
6. compact custom changes and remove proven no-op records;
7. discard the transaction if the unified record stream becomes empty.

Every custom change declares its affected object IDs and property keys. Generic capture cannot span across a custom change that structurally affects the same object or owns the same property. Such overlap is rejected at recording time; the command must represent the whole composite mutation as one custom change instead.

No-op transactions do not allocate a StateId, clear redo, set dirty, or emit committed notifications.

### Scoped transactions and nesting

ScopedTransaction requires explicit Commit or Rollback. Its destructor rolls back. M10 exposes no discard-recording operation.

Nested scopes create savepoints containing record counts, per-object capture boundaries, custom-change count, and preview state required to restore the nested scope.

Each nested scope lazily captures its own temporary local-before snapshot for every object it modifies, even when the root has already captured that object. Nested Commit discards these local snapshots after flattening; nested Rollback replays them to the savepoint. Local snapshots count against the active-capture budget.

Nested Commit flattens into the root. Nested Rollback restores only mutations after its savepoint and allows the outer scope to continue.

The root description supplies the visible history label. Nested descriptions are diagnostic only.

### Gesture grouping

Grouping is explicit, never inferred only from time proximity.

A merge key contains DocumentId, WorldEpoch, GestureId, target set, and property or operation identity.

Inspector and transform gestures freeze targets at activation. Preview updates mutate authored state through the active scope, while only the first before and final after survive commit.

Escape, invalid target, WorldEpoch change, or failed final validation rolls the gesture back without changing history or dirty state.

### History

TransactionBuffer uses one ordered entry array and a cursor. Entries before the cursor are applied; entries at or after it are redoable.

A successful new commit after undo erases the redo tail only after complete commit. Cancelled, failed, and no-op transactions preserve redo.

BeforeStateId and AfterStateId are unique state tokens, not stack indices. Evicting old entries cannot make dirty ambiguous.

### Replay

Undo processes records in reverse order. Redo processes them in forward order.

Before mutation, the transactor prepares the whole entry:

- document and epoch;
- object existence or expected absence;
- kind, reflected type, and runtime generation cache;
- schema fingerprint;
- expected current property values;
- hierarchy and cycle constraints;
- asset availability and type;
- compensation memory;
- custom-change invariants.

Property undo expects current value to equal recorded after; redo expects recorded before. Mismatch returns StateDiverged without mutation.

Execution order is:

1. Prepare every record and reserve compensation/finalization storage.
2. Apply the unified record stream in the requested direction.
3. Queue deferred lifecycle publication, selection notifications, asset releases, and observer events.
4. Run deferred finalization only after every record applied.
5. Move the history cursor and CurrentStateId only after finalization succeeds.

If a record fails after earlier records applied, the failing record first self-restores and completed records are then compensated in the opposite direction.

A deferred-finalization action that can invoke user lifecycle code carries a pre-reserved inverse cleanup action. If finalization fails, the failing action self-restores and the manager aborts earlier finalized and applied actions in reverse order.

Successful compensation leaves model and cursor unchanged. Any failed self-restoration, inverse cleanup, or compensation enters document-owned RecoveryRequired and freezes editing rather than pretending the operation succeeded.

### Notifications

Observers receive notifications only at complete boundaries:

- transaction committed or rolled back;
- undo or redo completed;
- history invalidated;
- recovery required;
- dirty changed;
- selection batch changed.

Preview events are explicitly transient and cannot be treated as committed or saved state.

## Custom Transaction Changes

ITransactionChange is immutable after root commit and provides:

    Prepare(executionContext, direction)
    Apply(executionContext)
    Revert(executionContext)
    FinalizeRecording(recordingContext)
    TryCompactWith(nextChange)
    IsNoOp()
    QueueDeferredFinalize(executionContext, direction)
    Abort(executionContext, direction)
    Describe()
    GetAccountedMemoryCost()
    GetAffectedObjectIds()
    GetAffectedPropertyKeys()

TransactionExecutionContext owns provisional object mappings, staged acquisitions, deferred lifecycle/selection notifications, deferred release actions, and compensation scratch.

Prepare performs every fallible validation and allocation that can be moved ahead of mutation.

Apply and Revert return structured results. If either returns an ordinary failure, that record must already have restored its own partial effects. If it cannot self-restore, it returns RecoveryRequired immediately.

QueueDeferredFinalize cannot publish notifications or release old resources immediately. The transaction manager runs deferred finalization only after every record has applied successfully. Abort reverses prepared or applied provisional state and catches cleanup callbacks; any inability to restore a trusted state enters RecoveryRequired.

FinalizeRecording and TryCompactWith allow create-then-delete, attach-then-restore, and other provably inverse custom changes to disappear before StateId allocation. If semantic no-op cannot be proven, the records remain.

Active root rollback, nested rollback, scoped-destructor rollback, undo, and redo all use the same ordered reverse-restore and compensation protocol. Explicit Rollback returns structured status. ScopedTransaction destruction is noexcept; rollback failure makes the document enter RecoveryRequired and records the failure because a destructor cannot report it to the caller.

A custom change documents its preparation, self-compensation, deferred-finalization, abort, and memory behavior and never retains raw object or UI pointers.

### Actor create and delete

Actor structural snapshots contain:

- Actor SceneObjectId and reflected type;
- authored Actor fields and label;
- component IDs, types, and stable authored order;
- root-component ID;
- attachment edges and sibling order;
- every Serializable authored property regardless of transaction policy, plus non-serializable AutomaticValue state required for the live undo result; properties that are neither Serializable nor AutomaticValue are rebuilt from lifecycle or derived state;
- SceneObjectReference and AssetReference values;
- selection before and after;
- external reference patches for surviving objects;
- asset references required for restoration.

Create redo and delete undo restore in phases:

1. allocate Actor slots in deferred lifecycle;
2. allocate Component slots;
3. bind and register authored IDs;
4. restore ordinary properties;
5. restore root and attachment topology;
6. resolve internal and external references;
7. acquire and bind assets;
8. restore selection;
9. queue registration and BeginPlay for transaction-wide deferred finalization.

Only after every record applies does transaction-wide finalization publish lifecycle and notifications. Failure destroys staging objects, releases staged assets, and removes provisional IDs without publishing partial state.

Delete preflight computes the complete affected closure, including reference owners and attachment participants, before mutation.

### Component create and delete

Component snapshots include owner ID, component ID, type, authored order, root status, parent, children, local transform, properties, references, assets, and selection.

Component deletion advances runtime generation and unregisters authored identity. Undo restores the same authored ID into a newly generated runtime slot.

Deleting a root component requires an explicit new-root decision or rejection before mutation. It never silently chooses another root.

### Duplicate

Duplicate:

- snapshots the selected authored closure;
- allocates new IDs for every copied Actor and Component;
- remaps references whose targets are inside the duplicated closure;
- preserves outside references only when allowed by property policy;
- records insertion order and selection before/after;
- commits as one transaction.

### Attach and detach

AttachmentChange stores:

    child SceneObjectId
    old and new parent IDs
    old and new sibling indices
    old and new local transforms
    attachment transform rule

Preflight rejects self-attachment, cross-World attachment, invalid root use, cycles, incompatible kinds, and unsupported cross-Actor rules before any detach.

M10 Scene v2 persists root and attachment state, so an accepted edit survives save/reopen.

### Asset assignment

AssetAssignmentChange owns authored and loaded state:

1. resolve and acquire the new persistent AssetReference;
2. validate asset type;
3. prepare component binding;
4. atomically swap authored reference, runtime handle, and document acquisition ledger;
5. queue release of the old acquisition for transaction-wide deferred finalization.

Apply or revert failure releases provisional acquisitions and leaves prior component and ledger state unchanged.

## EditorSceneDocument

### State

EditorSceneDocument owns:

    DocumentId
    WorldEpoch
    current path and persistent scene identity
    CurrentStateId
    SavedStateId
    DiskSnapshotToken
    lifecycle state
    stable-address World
    selection
    transaction buffer
    access to the World-owned scene object registry
    asset acquisition ledger
    diagnostics and recovery metadata

Lifecycle states are:

    Closed
    Opening
    Ready
    Saving
    ClosePending
    RecoveryRequired
    StorageReconciliationRequired

Only Ready accepts normal editor commands.

DiskSnapshotToken is a session-local value containing canonical path, stable volume identity, file identity, and content hash captured through the validated file handle. It is the exact baseline for conflict detection and is never inferred from timestamp alone. Open, a proven Committed Save, and Save As install a new token; NotCommitted retains the old token; Indeterminate does not update it.

A new unsaved scene has a new SceneId, no filesystem path, AssetId, or DiskSnapshotToken, an empty valid World, an invalid SavedStateId, and dirty state. Its first Save routes through Save As and scene-asset creation.

### State IDs and dirty

StateId is a unique monotonically allocated token for a document-content state.

CommittedDirty is CurrentStateId != SavedStateId.

HasPendingMutation is true while Recording has changed live preview state beyond its current savepoint.

UserVisibleDirty is:

    CommittedDirty
    or HasPendingMutation
    or lifecycle state is RecoveryRequired
    or lifecycle state is StorageReconciliationRequired

- Commit installs the entry's unique AfterStateId.
- Undo restores BeforeStateId.
- Redo restores AfterStateId.
- Successful user save sets SavedStateId to CurrentStateId.
- Save failure, autosave, recovery snapshot, and preview mutation do not move SavedStateId.
- Undo after save becomes dirty.
- Redo to the saved state becomes clean.
- Undo followed by a new branch receives new IDs and cannot accidentally appear clean.
- Legacy migration opens with a distinct or invalid SavedStateId and remains dirty until v2 save.

Close and document-replacement requests first roll back an active gesture through the normal rollback protocol, then evaluate the close gate. Save remains disabled while HasPendingMutation is true.

On failed transaction compensation, CurrentStateId becomes Invalid/Unknown, SavedStateId is retained for diagnostics, UserVisibleDirty is forced true, history and cursor are frozen, and lifecycle enters RecoveryRequired. Only successful reload or accepted recovery exits this state, advances WorldEpoch, and resets the transaction buffer.

StorageReconciliationRequired is distinct. It means a platform namespace operation returned an indeterminate disk outcome that could not be reconciled from path identity, file identity, journal, and content hash. The in-memory World and history remain trustworthy, but SavedStateId is not advanced, dirty is forced true, further saves to that path are blocked, and the UI offers inspect/reload/Save As. It exits only after explicit storage reconciliation or successful Save As.

### Mutation authority

EditorSceneDocument exposes a const World view to panels and ordinary editor readers.

Mutation requires a document-owned context created by a command or active transaction. Editor code cannot retain Actor or Component pointers across command boundaries.

The mutable EditorContext::GetWorld path is removed after migration. Temporary forwarding APIs are deprecated and cannot be used by ImGui panels.

Renderer integration is allowed to observe preview state but cannot mutate authored World state.

## Scene Format v2

### Required authored data

Scene v2 stores:

- format version;
- one persistent SceneId GUID stored in the scene file, while the scene asset identity remains in asset metadata;
- Actor GUID, actual type, label, and authored order;
- Component GUID, type, owner, and authored order;
- root-component GUID;
- parent-component GUID and sibling order;
- every supported Serializable property;
- AssetReference and SceneObjectReference values;
- explicit null references;
- source locations sufficient for field-qualified diagnostics.

IDs are never reassigned during save.

### Deterministic output

The writer:

- preserves authored Actor, Component, and sibling order;
- emits properties in deterministic reflection order;
- uses round-trip numeric precision;
- fully escapes quotes, backslashes, newlines, control characters, and invalid text;
- emits canonical Guid and reference forms;
- produces semantically identical output for repeated save without edits.

### Validation policy

Before instantiation, validation rejects:

- unsupported future versions;
- malformed or zero GUIDs;
- duplicate Actor or Component IDs;
- missing owners, roots, parents, or required references;
- kind and reflected-type mismatches;
- attachment cycles;
- duplicate or incompatible properties;
- invalid enum, domain, or numeric values;
- unsupported required object or asset references;
- unknown object types in a writable document;
- unknown critical fields that would be lost on save.

The editor never silently strips unknown authored data.

An unsupported future file fails open with UnsupportedVersion and diagnostics. M10 does not provide a writable or read-only future-version document mode.

### Legacy migration

The loader accepts supported AntScene 0/1 input and migrates it to the v2 DTO before instantiation.

Ant::Scene::SceneObjectId is the only canonical live and v2 identity type. The existing numeric Ant::Serialization::SceneObjectId is renamed LegacySceneObjectId and is confined to v0/v1 parsing and migration; it is absent from v2 APIs and runtime remaps.

Legacy parsing requires SceneMigrationContext containing the persistent scene AssetId and supported source version. The old context-free legacy LoadWorld entry point returns MissingMigrationContext rather than generating IDs.

Legacy numeric IDs map deterministically to GUIDs from these canonical bytes:

    16 AssetId Guid bytes in network byte order
    one object-kind byte: Actor = 1, Component = 2
    eight legacy ID bytes in big-endian order
    UTF-8 salt "AntSceneLegacyIdV1"

SHA-256 hashes the byte sequence. The first 128 bits form the Guid after setting the documented RFC 4122 variant and version bits. A zero or duplicate result is a migration error; the loader never retries with an order-dependent counter.

A legacy scene without a valid persistent AssetId fails migration instead of receiving unstable random IDs.

Migration:

- applies existing type and property redirects;
- assigns Actor and Component IDs;
- reconstructs only relationships representable in the legacy file;
- reports defaulted relationships or fields;
- marks the editor document dirty and requiring v2 save;
- never writes back automatically during open.

### SceneObjectReference

SceneObjectReference becomes a real serializable and transaction-safe PropertyValue with:

- persistent target SceneObjectId or explicit null.

PropertyInfo owns non-forgeable SceneReferenceMetadata containing expected object kind, optional expected reflected type, required/optional policy, and SameScene scope. The metadata participates in the reflection schema fingerprint; serialized input cannot downgrade a required reference or change its expected type.

M10 supports only same-scene object references. Cross-scene references remain outside this milestone.

Resolution happens after all IDs are registered in staging. Required unresolved references fail open. Optional unresolved references remain explicit null with diagnostics according to the declared property metadata.

## Transactional Open And Reload

Open uses one staged sequence:

1. resolve the scene asset and canonical project-contained path through ProjectContext;
2. read bytes and capture DiskSnapshotToken;
3. parse and migrate to the v2 DTO;
4. validate syntax, schema, IDs, hierarchy, and references;
5. create a deferred-lifecycle staging World;
6. instantiate Actors and Components;
7. register authored IDs;
8. restore properties, root, hierarchy, and object references;
9. acquire every required asset into a staging ledger;
10. validate the fully resolved graph;
11. build PreparedWorldReplacement plus every fallible document-publication allocation;
12. commit the prepared contents into the existing stable-address World with the noexcept replacement primitive;
13. adopt scene identity, path, DiskSnapshotToken, ledger, selection policy, and document state in the same observer-suppressed noexcept publication boundary;
14. advance WorldEpoch and clear old history.

Failure before publication leaves the existing World, path, selection, dirty, history, and asset counts unchanged.

No second dependency-resolution pass is allowed after live publication.

Reload and opening another scene use the same close/save decision gate as OS close. A failed incoming open cannot destroy the existing document.

## Atomic Save And External Modification

SceneDocumentStorage owns save policy and depends on an injectable filesystem interface for fault testing.

Open, Save, and Save As accept only canonical paths within the active project's declared content root. Path traversal, root escape, and resolved-link escape are rejected before file creation. Recovery paths are separately constrained to the active project's Saved root.

Save performs:

1. reject save while mutation, history replay, open, or another save is active;
2. reject filesystems or paths for which the backend cannot prove its required same-volume namespace-replacement contract;
3. prepare every document-state update and observer payload required after commit;
4. acquire a per-canonical-target cooperative save lease honored by every AntEngine writer;
5. open the existing target as a validation snapshot and compare its canonical path, volume identity, file identity, and content hash with the document's DiskSnapshotToken;
6. build an immutable authored Scene v2 snapshot;
7. validate the complete snapshot;
8. serialize deterministically;
9. parse and validate generated text;
10. write a uniquely named sibling temporary file;
11. flush and close it;
12. re-read and validate it;
13. capture the closed candidate temporary file identity, then write and flush a durable replacement record beneath Saved/EditorTransactions/Replacements containing operation ID, target/temp/optional-backup paths, baseline file identity and hash, candidate file identity and hash, expected backup identity, and PreReplace phase;
14. while holding the lease and validation snapshot, reopen the pathname and revalidate identity plus fingerprint; on conflict, remove only the identity-and-hash-matching candidate and record; on success, proceed immediately with no persistent I/O or observer callback between this check and replacement;
15. perform one supported same-volume namespace replacement;
16. classify the backend result as NotCommitted, Committed, or Indeterminate, reconcile an Indeterminate result from path identity, file identity, durable record/backup state, and content hash, then flush the observed phase;
17. only for a reconciled Committed result, install a new DiskSnapshotToken composed from the final target canonical path and target volume identity plus the candidate file identity and candidate content hash, together with path and SavedStateId through a noexcept swap; the sibling temporary path is never stored as the baseline;
18. release snapshot and lease resources;
19. remove only identity-and-hash-matching temporary/backup evidence and the durable record after a resolved outcome;
20. emit save-completed and dirty-changed notifications.

Before the replacement call, the original target is authoritative. After the call, the backend result is strictly tri-state: a proven NotCommitted result preserves the original target, a proven Committed result publishes the candidate, and an unresolved Indeterminate result makes no claim about disk authority and enters StorageReconciliationRequired.

The atomic writer is factored from the existing AssetMetadata private pattern into one Core filesystem primitive, and AssetMetadata migrates to that primitive so scene and metadata replacement do not drift into separate implementations.

Successful or reconciled namespace replacement is the save commit point. Every state allocation and notification payload is prepared before it. Post-commit document-state installation is noexcept. Observer callback or evidence-cleanup failure after replace is recorded as a committed warning and cannot turn the already committed save into SaveFailed.

Startup processes durable replacement records before AssetRegistry publication or scene open. A target matching the candidate identity/hash completes the committed cleanup; a target matching the baseline proves NotCommitted and removes only matching provisional evidence; any other state preserves target, temp, backup, and journal and surfaces storage reconciliation instead of deleting unknown data. This covers process termination before, during, and after the namespace operation without treating the recovery snapshot as a user save.

Every pre-replacement or proven NotCommitted save failure preserves the original file, current document path, DiskSnapshotToken, SavedStateId, dirty, and history, and reports exact path, phase, and reason. Indeterminate is a separate result with the storage-reconciliation behavior defined above.

The cooperative lease is an exclusive cross-process lock keyed by canonical target path and stored beneath the project Saved/EditorTransactions/Locks area, so two AntEngine writers serialize and abandoned ownership is released by the OS. On Windows, the validation handle requests read access, shares read and delete but not write, and therefore blocks in-place writers while still permitting this process's pathname replacement. Win32 share modes have no same-process exemption: sharing delete also permits an uncooperative external rename or replacement. M10 detects identity or content changes completed before final revalidation but does not claim filesystem compare-and-swap against arbitrary external tools in the residual revalidation-to-replace window.

External modification observed by initial or final revalidation returns SaveConflict. The editor offers reload, Save As, or explicitly confirmed overwrite based on a newly validated snapshot. The guaranteed Windows lane is a supported local same-volume NTFS path; SMB, cloud-provider, removable, or other backends that cannot prove the primitive contract return UnsupportedAtomicReplace instead of silently weakening it.

### Save As and scene-asset creation

Saving to a new project path creates both the scene content and its asset metadata. Because two filesystem entries cannot be atomically installed as one native replace, SceneDocumentStorage uses a durable creation journal beneath the project's Saved/EditorTransactions area:

1. allocate a new SceneId, persistent AssetId, and a complete old-to-new Actor/Component ID remap;
2. build a remapped staging scene and selection in which all same-scene references use the new IDs;
3. acquire both cooperative path leases in deterministic canonical-path order, then validate that neither filesystem target exists and neither identity conflicts with AssetRegistry;
4. prepare an immutable incremental AssetRegistry snapshot containing the new entry;
5. prepare an AssetManager plan that creates the new scene AssetHandle and remapped scene payload, preserves every unchanged dependency handle/cache key/acquisition/reference count, transfers the document ledger, and defers release of any old scene handle until commit;
6. prepare a complete PreparedWorldReplacement plus noexcept document adoption state containing selection, path, IDs, new scene handle, a preallocated DiskSnapshotToken slot, clean StateId, advanced WorldEpoch, and empty history; the adoption state does not contain or replace the World object;
7. write, flush, re-read, and validate sibling temporary scene and metadata files on the target volume;
8. write and flush a journal containing target paths, temporary paths, expected absence, expected IDs, content hashes, and per-target installation state;
9. install each target with an atomic install-if-absent operation that never overwrites an existing path, updating and flushing the journal with the resulting file identity after each install;
10. verify both installed identities and hashes against the journal, build the new scene DiskSnapshotToken without allocation, and roll back only matching provisional files on failure;
11. in one observer-suppressed main-thread boundary, publish the prebuilt registry snapshot and AssetManager plan, commit PreparedWorldReplacement into the existing World object, and adopt the remaining document state through noexcept operations;
12. release the old scene handle and other retired acquisitions through the pre-reserved post-commit cleanup queue;
13. delete the journal and release both path leases.

An in-process failure removes only files whose journaled installation identity and hash both match the provisional content. Startup recovery processes journals before AssetRegistry publication and either completes a valid pair or rolls back the provisional pair. It never deletes a pre-existing or concurrently created file.

Registry publication, AssetManager publication, PreparedWorldReplacement commit, and document adoption form the in-process Save As commit boundary and are noexcept after successful file verification. Journal deletion or retired-handle cleanup failure is a committed warning; startup recovery recognizes the already installed matching pair and removes the stale journal.

Save As is a document fork, not a second asset sharing logical scene identity. It always generates a new SceneId and new Actor/Component IDs, remaps same-scene references, advances WorldEpoch, remaps selection, clears history, switches the active document to the new asset, and leaves the original asset unchanged.

AssetRegistry therefore gains a staged incremental mutation API. AssetManager gains a compatible-snapshot rebind API that preserves loaded handles and reference counts for unchanged AssetIds instead of calling Reset. All fallible registry/rebind preparation completes before filesystem installation; publication after the file-set commit is noexcept.

### Scene metadata dependencies

Scene content becomes authoritative for scene dependencies.

- AntAsset owns an IAssetDependencyExtractor interface that depends only on Asset/Core types.
- AntSerialization implements the scene extractor because Serialization already depends on Asset and Scene.
- each application composition root that scans project scenes registers the scene extractor with AssetRegistry through the same shared project/asset setup.
- AssetRegistry rescan invokes the injected interface and never adds an AntAsset to AntSerialization dependency.
- Scene v2 extraction reads AssetReference dependencies from validated scene content.
- A stale derived sidecar list cannot make a valid scene unreadable.
- Document save does not require an unsafe two-file pseudo-atomic commit.

The sidecar retains persistent asset identity, type, and ordinary metadata.

## Recovery Snapshots

After a committed dirty state and five seconds of editor idleness, the document writes an atomic recovery snapshot beneath the project's Saved/Autosaves area.

Recovery rules:

- write at most once for a given CurrentStateId and restart the idle timer after each new committed state;
- do not write recovery data for a clean document;
- never overwrite the source scene;
- never move SavedStateId;
- write only complete validated v2 snapshots;
- record source identity, source DiskSnapshotToken, document state ID, and timestamp;
- offer a newer valid recovery on startup;
- open accepted recovery as dirty;
- remove obsolete recovery after successful user save or explicit discard;
- never serialize undo history.

## Selection

EditorSelection belongs to EditorSceneDocument and supports:

- ordered multi-selection;
- Actor and Component targets;
- one primary selection;
- document, epoch, stable ID, and cached-handle binding;
- begin/end batch updates;
- one notification per completed batch;
- stale-target filtering at command boundaries.

Ordinary clicks are not undo entries.

Structural changes carry selection-before and selection-after. Delete undo restores selection after objects are registered. A required structural selection target that cannot be restored fails and rolls back.

Reload, close, and successful World replacement clear or deliberately rebuild selection at the same publication boundary as World.

## Command Routing

EditorCommandRouter maps stable command IDs to display metadata, optional shortcut, CanExecute, Execute, dynamic label, and diagnostic failure.

Initial commands:

    File.NewScene
    File.OpenScene
    File.Save
    File.SaveAs
    File.Reopen
    Edit.Undo
    Edit.Redo
    Edit.Delete
    Edit.Duplicate
    Scene.CreateActor
    Scene.CreateComponent
    Scene.Attach
    Scene.Detach
    Asset.Assign
    Selection.Replace
    Property.SetValue
    Transform.Edit

Every call carries a typed EditorCommandInvocation containing CommandId, DocumentId, WorldEpoch, input source, and a command-specific payload variant. Payloads contain value types and EditorObjectRef targets, never void pointers or UI-object addresses. OpenScene carries a canonical scene AssetReference; Selection.Replace carries the ordered target set and primary target; property, transform, create, attach, and asset commands carry their complete validated parameters.

One-shot menus, buttons, shortcuts, and panel actions call the same TryExecute path. CanExecute is reevaluated immediately before Execute and fails closed for stale document context.

Continuous property and transform interaction uses the router's session protocol:

    BeginGesture(invocation) -> EditorGestureToken
    UpdateGesture(token, typed preview payload)
    CommitGesture(token)
    CancelGesture(token)

The non-forgeable token binds one document, epoch, command, frozen target set, merge key, and scoped transaction. Every update revalidates the token; only Commit can publish a history entry, while Cancel runs the normal rollback protocol. Panels and viewport cannot retain or mutate the transaction directly. Ordinary selection changes are non-transactional but still enter through Selection.Replace, which is the only UI-authorized selection writer.

Undo and redo labels expose the next transaction description, such as Undo Move Actor.

Commands route mutation but do not replace records. Each command explicitly declares whether it creates a property transaction, custom transaction, gesture session, selection-only change, document lifecycle operation, or read-only operation.

## Panel And Viewport Integration

### Inspector

InspectorPanel becomes a view over a reflection-driven model.

For text, numeric, and transform widgets:

- activation freezes targets and captures before state;
- interactive changes use one scoped transaction;
- deactivation-after-edit commits once;
- Enter or focus loss commits text;
- Escape rolls back;
- unchanged input creates no history.

Inspector-owned undo and redo vectors are removed.

### Hierarchy

SceneHierarchyPanel displays persisted root and attachment hierarchy, uses stable identity for ImGui IDs, and routes selection, create, delete, duplicate, attach, and detach through commands.

It does not retain Actor pointers across frames.

### Asset browser

Opening scenes uses EditorSceneDocument. Spawning renderable Actors and assigning mesh/material references uses commands and custom changes.

AssetBrowserPanel never calls World::SpawnActor directly.

### Viewport

The viewport gains transform pending-gesture semantics:

- mouse-down creates a GestureId and frozen selection;
- first non-zero valid delta begins the transaction;
- each target is captured once;
- preview updates through the transaction context;
- mouse-up commits;
- Escape, stale target, or failed constraint rolls back;
- translation, rotation, and scale have distinct labels and merge keys.

This does not require UE's editor-mode/toolkit system.

### File/Edit UI and close

Dockspace provides File and Edit commands.

Application supplies a platform-neutral close-request protocol:

    CloseDecision OnCloseRequested(CloseRequestId, CloseReason)
    CloseDecision = Allow | Cancel | Defer
    ResolveDeferredClose(CloseRequestId, Allow | Cancel)

WindowsApplication and EngineLoop call the handler before RequestQuit or RequestExit. Only Allow reaches process exit. Cancel consumes the request. Defer keeps the OS window alive, returns control to the event loop, and waits for explicit resolution; repeated WM_CLOSE messages for that window coalesce onto the same pending request rather than opening multiple prompts.

AntEditor enters ClosePending for a deferred request. Normal scene mutation is disabled, but File.Save, File.SaveAs, explicit Discard, and CancelClose remain permitted lifecycle actions. Save success or Discard resolves Allow; Save failure or CancelClose resolves Cancel and returns the document to Ready. AntEditor owns the policy table:

    clean -> close
    busy -> defer or disable
    dirty and Cancel -> keep open
    dirty and Discard -> close
    dirty and SaveSuccess -> close
    dirty and SaveFailure -> keep open and dirty

The same request/continuation path protects open, reopen, project switch, New Scene, and OS close. A replacement operation resumes only after its deferred close request resolves Allow.

Fatal shutdown is explicitly non-vetoable and attempts only a best-effort recovery snapshot when the document is in a safe serializable state. Smoke/max-frame termination cannot silently bypass the gate on a user project: process tests use a temporary project and an explicit test-only AllowDiscard policy. Every bypass reason is logged.

## Dirty And Savepoint Semantics

The following transitions are normative:

| Operation | Current state | Saved state | Dirty |
|---|---|---|---|
| Open current v2 scene | A | A | false |
| Commit edit | B | A | true |
| Save success | B | B | false |
| Undo after save | A | B | true |
| Redo to saved state | B | B | false |
| Undo then branch | C | B | true |
| Pre-replace or proven NotCommitted save failure | unchanged | unchanged | unchanged |
| Recovery write | unchanged | unchanged | unchanged |
| Legacy migration open | M | invalid/disk legacy | true |
| Active changed preview | committed token unchanged | unchanged | true through HasPendingMutation |
| Compensation failure | Invalid/Unknown | retained for diagnostics | forced true |
| Indeterminate save outcome | unchanged | unchanged | forced true through StorageReconciliationRequired |

CommittedDirty is never toggled independently by panels or property setters. UI indicators and the close gate use UserVisibleDirty.

## Memory And Performance

Default budgets:

- 256 MiB total retained history;
- 64 MiB maximum retained size for one transaction;
- 256 retained entries;
- 64 MiB active-capture and rollback-reserve ceiling;
- 64 MiB commit/replay scratch ceiling.

The values are configuration-backed; tests use the defaults.

Rules:

- every snapshot, PropertyValue, custom payload, container, retained string, nested local snapshot, compensation action, and deferred-finalization action contributes to conservative accounted bytes;
- capture validates budget before corresponding mutation;
- active rollback reserve cannot be consumed by retained-entry construction;
- commit/replay scratch holds after snapshots, delta materialization, provisional record streams, and compensation metadata;
- committed history retains deltas, not complete unchanged snapshots;
- one object has one before capture per root transaction;
- one gesture produces one history entry;
- only complete oldest entries are evicted;
- an entry is never partially truncated;
- eviction never changes CurrentStateId or SavedStateId;
- an oversized operation always rolls back; M10 has no non-undoable escape path;
- redo removal and old-entry eviction occur only after the new entry is completely materialized, budget-admitted, applied, finalized, and ready to publish;
- an unsuccessful commit cannot evict old history or clear redo;
- unchanged idle frames allocate no transaction memory.

Diagnostics expose retained entries and accounted bytes, active capture/rollback bytes, commit/replay scratch bytes, largest entry, per-record distribution, eviction count, no-op count, failures, rollbacks, and invalidation reason.

Compression and blob dedup are deferred until measurements prove current PropertyValue payloads justify them.

## Failure Model

Public document, command, transaction, and storage operations return structured status.

Required categories:

    WrongDocument
    StaleHistory
    StaleObject
    SchemaMismatch
    StateDiverged
    ValidationFailed
    MemoryBudgetExceeded
    ApplyFailedRolledBack
    UndoFailedRolledBack
    AssetResolutionFailed
    SaveConflict
    SaveFailed
    UnsupportedAtomicReplace
    SaveOutcomeIndeterminate
    RecoveryRequired

Except for RecoveryRequired and SaveOutcomeIndeterminate, failure guarantees:

- World unchanged from operation entry;
- selection unchanged;
- CurrentStateId and SavedStateId unchanged;
- DiskSnapshotToken unchanged;
- history cursor and redo tail unchanged;
- asset cache keys, handles, acquisitions, and reference counts unchanged;
- no committed observer notification.

RecoveryRequired is reserved for failed compensation after partial mutation. It is not a generic error bucket.

SaveOutcomeIndeterminate never claims that disk is unchanged. It follows StorageReconciliationRequired while preserving the trustworthy in-memory model, selection, history, and StateIds.

HistoryInvalidated is not an operation failure. It is a document-lifecycle transition used by successful reload, World replacement, close, and accepted recovery. It clears the transaction buffer and redo tail, advances WorldEpoch, emits one invalidation event, and does not otherwise mutate the newly published World or its new CurrentStateId.

## Diagnostics And Logging

Document and transaction logs use stable searchable markers and compact key fields:

    DocumentId
    WorldEpoch
    TransactionId
    CommandId
    SceneObjectId
    ObjectKind
    PropertyPath
    Direction
    Phase
    Result
    Bytes
    Path

User-facing failures remain concise. Logs retain the full phase-specific diagnostic chain without using raw addresses as identity.

The final smoke emits one ANT_EDITOR_DOCUMENT_SMOKE_RESULT record containing open, edit, undo, redo, save, reopen, frame, draw, pass, backend, and validation status.

## Expected Production Files

The implementation plan can add private helper files, but the listed public interfaces, module placement, and dependency direction are required.

Core:

- engine/Runtime/Core/Public/Identifiers/SceneObjectId.h
- engine/Runtime/Core/Public/IO/AtomicFileWriter.h
- engine/Runtime/Core/Private/IO/AtomicFileWriter.cpp
- durable single-target replacement records and startup reconciliation support
- recoverable atomic file-set support used only where a new scene and metadata pair must be published

Reflection:

- engine/Runtime/Reflection/Public/PropertyFlags.h
- engine/Runtime/Reflection/Public/PropertyInfo.h
- engine/Runtime/Reflection/Public/PropertyValue.h
- engine/Runtime/Reflection/Public/TypeRegistry.h
- corresponding private implementation

Scene:

- engine/Runtime/Scene/Public/SceneObjectRegistry.h
- engine/Runtime/Scene/Public/ActorTypeCatalog.h
- engine/Runtime/Scene/Public/WorldMutationBatch.h
- engine/Runtime/Scene/Public/PreparedWorldReplacement.h
- Actor, Level, World, SceneComponent, and handle-storage changes

Serialization:

- extend engine/Runtime/Serialization/Public/SceneDocument.h as the disk DTO
- physically rename engine/Runtime/Serialization/Public/SceneObjectId.h and its CMake entry to LegacySceneObjectId.h; the numeric DTO type is also renamed LegacySceneObjectId
- add SceneMigrationContext and explicit v0/v1-to-v2 migration
- extend SceneSerializer and provide the injected scene dependency extractor

Asset:

- add IAssetDependencyExtractor registration
- add staged incremental AssetRegistry mutation
- add handle-preserving compatible AssetManager registry rebind

Editor:

- engine/Editor/AntEditor/Public/EditorDocument.h
- engine/Editor/AntEditor/Public/EditorSceneDocument.h
- engine/Editor/AntEditor/Public/EditorObjectRef.h
- engine/Editor/AntEditor/Public/EditorSelection.h
- engine/Editor/AntEditor/Public/EditorCommand.h
- engine/Editor/AntEditor/Public/Transaction.h
- engine/Editor/AntEditor/Public/TransactionBuffer.h
- engine/Editor/AntEditor/Public/ScopedTransaction.h
- engine/Editor/AntEditor/Public/TransactionChange.h
- engine/Editor/AntEditor/Public/SceneDocumentStorage.h
- focused private implementations and ImGui adapters

Application:

- platform-neutral CloseRequestId, CloseReason, Allow/Cancel/Defer decision, and deferred-resolution seam used by AntEditor

The editor type is EditorSceneDocument, not SceneDocument, to avoid collision with the serialization DTO.

## Delivery Slices

### Slice 1: Authored identity and component lifetime

- Add the Core-owned SceneObjectId value and physically retire the conflicting legacy header name.
- Store Actor and Component IDs.
- Add Component generation slots and safe resolution.
- Add SceneObjectRegistry and duplicate-ID rejection.
- Add ActorTypeCatalog, WorldMutationBatch, and PreparedWorldReplacement.
- Prove stale-handle rejection and authored-ID restoration.

### Slice 2: Scene v2 persistence

- Extend DTO, parser, and writer.
- Persist IDs, types, root, attachments, references, and assets.
- Add deterministic v0/v1 migration.
- Add deterministic round-trip and negative validation.

### Slice 3: Document storage and lifecycle

- Introduce EditorSceneDocument with stable World address.
- Move scene and dependency acquisition ownership out of EditorContext.
- Add document-owned EditorSelection, the typed command-invocation kernel, and File.OpenScene/NewScene/Save/SaveAs lifecycle commands.
- Implement one staged open/reload path using PreparedWorldReplacement.
- Implement supported-backend save, cooperative leases, DiskSnapshotToken baselines, tri-state replacement reconciliation, Save As install-if-absent journal, and recovery.
- Implement staged incremental registry publication and handle-preserving AssetManager rebind.
- Route AssetBrowser scene open through the document lifecycle command; freeze its remaining legacy mutation calls for Slice 8.
- Add the Application Allow/Cancel/Defer close-request seam; the full prompt UX lands in Slice 9.
- Replace normal demo startup with the project startup scene.

### Slice 4: Transaction kernel

- Implement states, root/nesting, savepoints, history, state IDs, replay, compensation, and memory accounting.
- Complete typed EditorCommandInvocation and Begin/Update/Commit/Cancel gesture-session plumbing against the transaction kernel.
- Prove no-op, redo preservation, branching, invalidation, and RecoveryRequired with fake objects before panel integration.

### Slice 5: Reflection object capture

- Add transaction policy and schema fingerprints.
- Implement lazy before capture, final after capture, semantic diff, and compact deltas.
- Route Inspector property mutation through Property.SetValue and the gesture session, then immediately remove its private undo/redo vectors; runtime records are discarded rather than migrated, while their identity/stale-target tests are retained against ObjectTransactor.

### Slice 6: Property and transform gestures

- Route label, transform, and reflected-property edits through document transactions.
- Add explicit gesture lifecycle and multi-object edits.
- Integrate viewport transform interaction and remove its direct mutation allowlist entry.

### Slice 7: Structural changes

- Add Actor and Component create/delete/duplicate.
- Add root and attach/detach changes.
- Restore references, selection, order, assets, and lifecycle through staged replay.
- Route Hierarchy selection and structural actions through typed commands and remove its direct mutation allowlist entry.

### Slice 8: Asset changes

- Add transactional asset acquire/swap/release.
- Make scene dependency extraction authoritative.
- Fault-inject acquisition and binding boundaries.
- Route AssetBrowser spawn/assignment mutation through typed commands and remove its final direct mutation allowlist entry.

### Slice 9: Commands, selection, and close flow

- Complete multi-selection UI and batch notifications over the Slice 3 model.
- Complete command menus, shortcuts, dynamic labels, and CanExecute.
- Verify every panel and viewport mutation route uses command/document APIs.
- Add Save/Discard/Cancel UX and deferred-request resolution for close, reopen, and project switch.

### Slice 10: Boundary closure and hardening

- Remove mutable World access from panels.
- Verify no legacy Inspector history, mutable panel forwarding, or unallowlisted direct mutation remains.
- Add dependency and source guards against Editor state leaking into Runtime.
- Add memory stress, recovery, process smoke, and D3D12 validation.

Each slice must be independently testable and green. Migration allowlist entries are removed in the functional slice named above, and source guards tighten with each removal. Failure behavior is implemented with the feature that introduces the fallible boundary, not deferred to cleanup.

## Required Tests

### Identity and lifetime

- Actor and Component IDs survive save/reopen.
- Duplicate allocates new IDs and remaps internal references.
- Actor and Component slot reuse advances generation.
- Stale handles cannot resolve reused slots.
- Duplicate authored IDs fail before publication.
- Delete undo restores the original authored ID with a new runtime generation.
- Registered derived Actor types save/load through ActorTypeCatalog; unknown Actor types fail before publication.
- Reflection carries the Core-owned SceneObjectId value without linking to Scene, and no duplicate public SceneObjectId.h basename remains.
- PreparedWorldReplacement commit performs no fallible allocation, leaves the containing World address unchanged, and atomically switches registry-visible contents.

### Scene v2

- Deterministic save-load-save covers types, order, root, attachments, properties, AssetReference, and SceneObjectReference.
- v0/v1 migration is deterministic and marks the document dirty.
- Duplicate IDs, missing roots/parents, cycles, wrong kinds/types, invalid values, missing required references, and unsupported versions fail with field-qualified diagnostics.
- Unknown writable content is never silently discarded.
- Escaped strings and floating-point values round trip semantically.
- Legacy migration output is stable for the documented byte order, salt, object-kind tag, and hash algorithm.
- A serialized reference cannot weaken requiredness or expected kind/type from PropertyInfo metadata.

### Document state

- Open clean, edit dirty, save clean.
- Save then undo becomes dirty; redo to saved becomes clean.
- Undo then branch never collides with the prior saved state.
- Every pre-replacement or proven NotCommitted save failure preserves path, DiskSnapshotToken, savepoint, history, and dirty.
- Save As updates path only after success.
- New Scene begins dirty with no path; its first save creates one complete registered scene asset.
- Save As scene/metadata journal recovery either publishes a valid pair or removes only matching provisional files.
- Save As generates a new SceneId and object IDs, remaps references/selection, advances WorldEpoch, clears history, and leaves the original asset unchanged.
- Save As publishes a new scene AssetHandle/payload, transfers its dependency ledger, and releases the old scene handle only after commit with exact reference counts.
- External modification visible at initial or final revalidation produces SaveConflict.
- An unreconciled replacement outcome preserves in-memory state, does not advance SavedStateId, and enters StorageReconciliationRequired.
- Migration and recovery open dirty.

### Transaction core

- Push, undo, redo, cursor, and description behavior.
- Nested commit flattening and nested rollback.
- Scope-destructor rollback.
- No-op and failed edits preserve redo.
- Successful new branch clears redo.
- Wrong document, epoch, stale object, schema mismatch, and divergence fail without mutation.
- Apply failure compensates earlier records.
- Compensation failure enters RecoveryRequired.
- Observer reentrancy is rejected.
- Property and custom records retain one total order across forward replay, reverse replay, and compensation.
- A failing record self-restores its own partial effects before earlier records compensate.
- Deferred lifecycle-finalization failure aborts provisional publication or enters RecoveryRequired if its inverse cleanup also fails.
- Root, nested, explicit, and destructor rollback use the same protocol.
- Custom create/delete and attach/restore pairs compact to no-op only when semantic equivalence is proven.

### Property and gesture behavior

- Same object is captured once per root transaction.
- Multi-frame numeric and transform gestures produce one delta.
- Escape restores before and creates no entry.
- Selection change does not redirect active targets.
- Multi-object edit is atomic.
- Validation and setter failures leave all targets unchanged.
- Current PropertyValue kinds compare and account memory correctly.

### Commands, selection, and close

- Typed command payloads reject wrong document, stale epoch, wrong payload kind, and unresolved target before mutation.
- File.OpenScene, Selection.Replace, Property.SetValue, and Transform.Edit reach the same router path from menu/panel/viewport adapters.
- Gesture tokens bind their document, epoch, command, and frozen target set; stale, forged, duplicate-commit, and update-after-cancel calls fail closed.
- Repeated WM_CLOSE while deferred coalesces into one CloseRequestId and one prompt.
- ClosePending permits Save/SaveAs/Discard/CancelClose but rejects ordinary mutation.
- Save success resolves deferred close Allow; save failure and CancelClose resolve Cancel and restore Ready.
- Open/reopen/project switch/New Scene resume only after the shared close continuation resolves Allow.
- Smoke/max-frame bypass requires the explicit temporary-project test policy; user-project close cannot silently bypass veto.

### Structural behavior

- Actor and Component create/delete/duplicate undo and redo.
- Root removal policy is explicit.
- Attach/detach restores parent, order, and local transform.
- Cycle and invalid-parent attempts fail without partial detach.
- Delete undo restores hierarchy, external references, selection, assets, and authored order.
- Earlier property history remains applicable after delete undo restores the same authored ID.
- WorldMutationBatch provisional objects remain absent from ordinary World iteration until finalization.
- Faults at each WorldMutationBatch allocation, registry, hierarchy, lifecycle, commit, and abort boundary leave no provisional slot or registry entry.

### Asset behavior

- Assignment acquire failure preserves old authored and runtime state.
- Undo and redo update acquisition counts exactly.
- Delete and restore release and reacquire correct dependencies.
- Failed scene open restores loaded count, cache keys, handles, and refcounts.
- Registry rebuild derives dependencies from Scene v2.
- Incremental registry publication and AssetManager rebind preserve existing handles, acquisitions, and reference counts.
- Scene dependency extraction adds no AntAsset-to-AntSerialization module dependency.

### Storage and recovery

- Fault injection at snapshot, serialize, validate, temp create, write, flush, close, re-read, and validation, plus replacement outcomes proven NotCommitted, leaves the original file authoritative.
- Two AntEngine processes targeting one canonical path serialize through the cooperative lease.
- A Windows validation handle blocks a helper's in-place GENERIC_WRITE while held; an external identity/content change completed before final revalidation yields SaveConflict.
- Windows platform-characterization tests prove that denying FILE_SHARE_DELETE blocks the editor's own ReplaceFileW and that sharing delete permits a helper-process pathname replacement; no test asserts an unavailable arbitrary-writer compare-and-swap guarantee.
- Replacement backends classify NotCommitted, Committed, and Indeterminate; reconciliation by path identity, file identity, journal/backup, and hash covers each result, including the StorageReconciliationRequired fallback.
- Helper-process termination before, during, and after regular namespace replacement leaves a durable record that startup resolves to committed, not committed, or preserved-for-reconciliation without deleting unknown data.
- Unsupported/non-local/non-same-volume backends return UnsupportedAtomicReplace instead of using a weaker silent fallback.
- An observer callback failure after successful replace reports a committed warning while the document remains clean at the installed DiskSnapshotToken.
- Save As fault injection covers journal creation, both file installs, installed-hash verification, registry publication preparation, AssetManager rebind preparation, document-adoption preparation, and recovery before registry scan.
- Save As uses atomic install-if-absent for both targets; helper-process creation of either scene or metadata immediately before its install returns SaveConflict and never overwrites or deletes that file.
- Save As recovery removes a provisional target only when both journaled installation identity and content hash match.
- Recovery never changes SavedStateId.
- Newer valid recovery is offered; corrupt recovery is rejected.
- User save and discard clean obsolete recovery.

### Memory and stress

- History stays within configured entries and total bytes after complete-entry eviction.
- Oversized transaction rolls back and preserves redo.
- Eviction never changes dirty.
- Repeated no-op and idle frames do not grow transaction memory.
- A fixed 10,000-object transform fixture stays under the configured transaction budget with deterministic affected-object counts.
- Repeated create/delete/undo/redo leaks no registry entries, assets, or snapshots.

## Integration And Process Verification

Tests are split by responsibility:

- EditorDocumentTests
- TransactionBufferTests
- EditorSelectionTests
- EditorCommandTests
- EditorPropertyTransactionTests
- EditorStructuralTransactionTests
- SceneV2SerializationTests
- SceneDocumentStorageTests
- EditorDocumentProcessTests

The process smoke uses a temporary copy of SampleProject and never writes checked-in fixtures.

Smoke sequence:

1. open the project startup scene;
2. verify identity and hierarchy;
3. edit a property and transform;
4. create, duplicate, attach, assign, and delete;
5. undo and redo;
6. save;
7. close and reopen;
8. verify IDs, hierarchy, references, selection policy, assets, dirty, and rendered counters;
9. exit with one structured result.

Required lanes:

- configure with G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe;
- complete Debug build;
- full Debug CTest;
- focused Release or RelWithDebInfo memory stress;
- Windows storage integration on a supported local same-volume NTFS fixture, including helper-process races;
- AntEditor NullRHI document smoke;
- AntEditor D3D12 smoke with validation required;
- unexpected Fatal/Error smoke records fail the lane;
- git diff --check;
- module-boundary and direct-mutation guards.

The D3D12 smoke proves the actual AntEditor path, not only a model test. It preserves exact frame, presented-frame, draw, and pass counters and fails on D3D12 debug-layer error or corruption.

## Architectural Source Guards

Static checks must enforce these boundaries:

- ImGui panels cannot declare authoritative transaction stacks.
- ImGui panels cannot call World structural mutation directly.
- Runtime modules cannot include EditorDocument, Transaction, or EditorCommand headers.
- Reflection cannot link against or include Scene; its SceneObjectReference value uses the Core-owned SceneObjectId.
- exactly one public header basename defines SceneObjectId; legacy serialization code includes LegacySceneObjectId.h.
- Editor cannot introduce a global transaction buffer.
- transaction records cannot contain Actor, Component, PropertyInfo, or UI raw pointers.
- migrated panels cannot use mutable EditorContext World forwarding, with the temporary allowlist shrinking in the declared slice.
- EditorSceneDocument is used instead of an Editor SceneDocument header that collides with the serialization DTO.

Behavioral correctness remains covered by executable tests; source guards are not substitutes for runtime proof.

## Completion Criteria

M10 is complete only when:

- AntEditor opens a real project scene document instead of relying on demo construction.
- EditorSceneDocument owns path, identity, stable World, selection, history, savepoint, and dependency acquisitions.
- Open/reload/Save As commit prepared contents without changing the containing World address observed by the renderer.
- Actor and Component authored IDs survive save/reopen.
- Scene v2 preserves hierarchy, references, assets, and authored properties deterministically.
- Every AntEditor mutation routes through document commands and transactions.
- Typed command invocations and gesture tokens are the only panel/viewport mutation entry points; ordinary selection uses the command-owned selection path.
- ordinary AutomaticValue properties automatically support undo and redo.
- structural changes restore identity, hierarchy, references, selection, assets, and lifecycle.
- committed dirty is exactly tied to the last successful user save, and pending/recovery dirty is explicit.
- failed operations preserve model, selection, dirty, history, and assets unless compensation failure explicitly enters RecoveryRequired.
- open/reload publishes one fully resolved staged World or leaves the active document untouched.
- save uses a proven supported-backend namespace replacement, serializes cooperating writers, detects modifications visible at initial or final revalidation, and explicitly reconciles indeterminate outcomes without claiming unavailable arbitrary-writer compare-and-swap.
- Save As never overwrites either target, publishes the new scene handle/ledger with the remapped stable-address World, and journal recovery removes only identity-and-hash-matching provisional files.
- OS close, document replacement, and project switch share the Allow/Cancel/Defer protocol and never exit after SaveFailure.
- history has enforced entry and byte limits with diagnostics.
- legacy Inspector history and panel direct mutation are removed.
- Runtime remains independent of Editor transaction types.
- all unit, negative, fault, memory, NullRHI, and D3D12 AntEditor gates pass.

## Roadmap Reconciliation

This design intentionally absorbs foundations previously associated with M11:

- stable Actor and Component authored IDs;
- hierarchy and SceneObjectReference persistence;
- complete staged scene dependency resolution;
- atomic scene save;
- deterministic migration into Scene v2.

Approval of this design makes it authoritative for the overlapping M10/M11 clauses. Before Slice 1 implementation begins, a dedicated docs-only change must reconcile the Phase 2 roadmap so implementation and acceptance do not have two competing sources of truth. M11 then focuses on Prefab-lite template identity, instance placement, override diff/apply/revert, prefab-specific migration, and authoring UX.

Roadmap reconciliation is a documentation follow-up. It must not be mixed into implementation commits without preserving the user's existing uncommitted roadmap edits.
