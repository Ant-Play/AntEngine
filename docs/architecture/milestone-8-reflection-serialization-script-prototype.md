# Milestone 8 Reflection, Serialization, And Script Prototype

Status: closed on `master` after `567d126 fix: close m8 final review gaps`.

Closure result: M8 is now implemented as live runtime/editor/test code. The
closed path includes `AntReflection`, `AntSerialization`, `AntScript`,
Asset/Scene metadata registration, reflection-driven AntEditor inspector rows,
scene/material text documents, golden serialization fixtures, and a fake script
backend that proves lifecycle plus reflected property/function access.

Milestone 8 turned the content data landed through Milestone 7 into data the
engine can describe, edit, save, load, and touch from a small script prototype.
The goal is to learn from Unreal Engine 5.8's reflection and serialization
shape without importing UE's UObject, package, Blueprint, hot-reload, and
legacy compatibility weight.

Milestone 7 deliberately made material, texture, mesh, transform, and light
data explicit runtime contracts first. Milestone 8 describes those contracts
with metadata and reuses that same metadata for editor inspection,
structured scene documents, asset references, and a script bridge.

## Goal

Milestone 8 is closed with a small reflection layer, a
deterministic text scene serialization path, metadata-driven inspector editing,
stable scene and asset references for saved data, and a script component
prototype that can read or write reflected runtime data through a narrow bridge.

The landed result is:

- runtime types can register names, properties, functions, and editor hints in
  a small `AntReflection` module;
- Scene and Asset types expose metadata without depending on Renderer, RHI,
  DebugUI, or editor code;
- scene files save stable object ids, type names, component lists, property
  tags, and asset references instead of runtime handles or pointers;
- deserialization can create actors and components by reflected type name;
- AntEditor's inspector can enumerate reflected properties and edit them
  through the same setters used by runtime code;
- serialization errors identify the failing property path;
- a script component prototype proves lifecycle callbacks and native reflected
  calls without committing to a full C# host, Blueprint graph, or bytecode VM.

Required workstreams were Workstream 1 through Workstream 8 plus the final
merge hardening workstreams below. They formed the pass/fail line for M8 and
landed on `master` before closure; they did not expand M8 into a UE-scale
object, asset, or script platform.

## UE Reference Shape

Useful UE 5.8 anchors:

- `UObject`, `UClass`, `UStruct`, `UFunction`, `UEnum`, and `FField` make type
  metadata queryable at runtime.
- `FProperty` carries name, type, flags, offset/access rules, copy, import,
  export, construction, destruction, and serialization behavior.
- UnrealHeaderTool parses `UCLASS`, `UPROPERTY`, `UFUNCTION`, and
  `GENERATED_BODY` annotations and emits generated registration code.
- `FArchive`, `FStructuredArchive`, and property tags make serialization aware
  of names, types, fields, and version evolution.
- object reference proxy archives show the useful pattern of writing object
  references as paths or names rather than raw pointers.
- `UObject::ProcessEvent`, `UFunction`, `FFrame`, and native thunks are the
  reflection-call bridge underneath Blueprint.
- Blueprint graph nodes bind to reflected functions and properties before the
  Kismet compiler and VM lower them into bytecode.

AntEngine should copy these ideas:

- metadata is a first-class runtime contract;
- properties and functions can be enumerated, edited, serialized, and called
  through one shared description;
- structured text data should use field names and type names, not raw memory
  layout;
- saved references should use stable ids, asset paths, or later GUIDs;
- generated code can come later, after the hand-written registration shape is
  proven by tests.

AntEngine should not copy these UE systems in this milestone:

- a required giant UObject-style base class for every reflected value;
- global object arrays, `Outer` package hierarchy, object flags, CDOs,
  archetypes, subobject instancing graphs, GC clusters, hot reload, or
  Blueprint reinstancing;
- a full UHT-style C++ parser, `.generated.h`, `.gen.cpp`, and large specifier
  vocabulary;
- package import/export maps, linker load/save, cooker paths, redirectors, and
  custom-version infrastructure at UE scale;
- Blueprint graph editing, Kismet compiler, bytecode VM, latent actions,
  delegates, network RPCs, and UberGraph frames;
- one overloaded flag system that mixes editor, serialization, scripting,
  replication, config, networking, and garbage collection semantics.

## Current Baseline

The current M7 runtime path is:

```text
MaterialAsset / TextureAsset
  -> StaticMeshComponent material reference
  -> SceneRenderer material sync
  -> MaterialRenderResource texture upload and sampler binding
  -> MeshBatch material binding
  -> BasePassProcessor uniform and binding submission
  -> RHI texture, sampler, and material binding
  -> D3D12RHI textured base pass and NullRHI validation
```

Useful existing AntEngine foundations:

- `Actor`, `ActorComponent`, `SceneComponent`, `StaticMeshComponent`,
  `DirectionalLightComponent`, `Level`, and `World` already define the scene
  object and component model.
- `ActorHandle` and `ComponentHandle` already provide generation-checked
  runtime identity. They should remain runtime handles, not saved-file ids.
- `StaticMeshAsset`, `TextureAsset`, and `MaterialAsset` provide CPU-side asset
  data suitable for metadata and serialization, with `AntMeshLoader` already
  proving the first mesh import path.
- `EditorSelection`, `EditorSceneModel`, `EditorInspectorModel`, and the ImGui
  `InspectorPanel.cpp` adapter provide the editor-side selection and edit path.
  M8 moved inspector rows and edits for registered types onto Reflection
  metadata instead of component-specific type handling.
- `EditorAssetBrowserModel` already owns the editor-side asset list surface that
  can report new asset document recognition and diagnostics.
- tests already cover Scene lifecycle, Asset contracts, Editor models, Renderer
  synchronization, RHI contracts, NullRHI validation, and D3D12 material visual
  proof.

## Target Runtime Flow

```text
Runtime modules register metadata
  Asset / Scene / later Script
    |
    v
AntReflection
  TypeRegistry
  TypeInfo / PropertyInfo / FunctionInfo
  PropertyPath / SceneObjectId helpers
    |
    +--> AntEditor inspector rows and edit commands
    |
    +--> AntSerialization scene and asset documents
    |
    +--> AntScript ScriptComponent and native-call bridge
```

Reflection is the shared description layer. Serialization, editor inspection,
and script calls consume it; they should not each invent their own type-name,
field-name, or setter model.

## Module Boundaries

Add small runtime modules:

- `engine/Runtime/Reflection`
- `engine/Runtime/Serialization`
- `engine/Runtime/Script`

Recommended dependencies:

```text
AntReflection     -> AntCore
AntAsset          -> AntCore, AntReflection
AntScene          -> AntCore, AntReflection
AntSerialization  -> AntCore, AntReflection, AntAsset, AntScene
AntScript         -> AntCore, AntReflection, AntScene
AntEditorCore     -> AntCore, AntReflection, AntSerialization, existing editor dependencies
```

`Reflection` depends only on `Core`. `Asset` and `Scene` may register metadata
through `Reflection`, but `Reflection` must not include Asset or Scene headers.
`Serialization` may depend on `Core`, `Reflection`, `Asset`, and `Scene`.
`Script` may depend on `Core`, `Reflection`, and `Scene`. `EditorCore` may use
Reflection and Serialization, but runtime modules must not depend on EditorCore.

Public boundaries must stay clean:

- Reflection public headers include Core and standard library only.
- Serialization public headers avoid Renderer, RenderCore, RHI, DebugUI,
  D3D12, Windows, ImGui, and editor-only types.
- Scene public headers remain renderer-free and RHI-free.
- Asset public headers remain renderer-free, RHI-free, and scene-free except
  for explicit future asset-reference contracts.
- Script public headers do not expose C# runtime, hostfxr, CLR, COM, Windows,
  or platform-native handles in M8.
- Editor public headers remain model-oriented and ImGui-free.

## Workstream 1: Reflection Core

Add the smallest metadata layer that can be tested without Scene or Asset.

Add or update:

- `engine/Runtime/Reflection/CMakeLists.txt`
- `engine/Runtime/Reflection/Public/TypeId.h`
- `engine/Runtime/Reflection/Public/PropertyFlags.h`
- `engine/Runtime/Reflection/Public/PropertyValue.h`
- `engine/Runtime/Reflection/Public/PropertyInfo.h`
- `engine/Runtime/Reflection/Public/FunctionInfo.h`
- `engine/Runtime/Reflection/Public/TypeInfo.h`
- `engine/Runtime/Reflection/Public/TypeRegistry.h`
- `engine/Runtime/Reflection/Public/PropertyPath.h`
- `engine/Runtime/Reflection/Private`
- top-level `CMakeLists.txt`
- `tests/Reflection`
- `tests/CMakeLists.txt`

Core behavior:

- `TypeId` is stable inside one process and can be compared without RTTI
  strings.
- `TypeInfo` carries type name, category, size where appropriate, base type
  relationship when useful, property list, function list, and construction
  capability flags.
- `PropertyInfo` carries name, value type, flags, editor metadata, optional
  range, optional category, getter, and setter.
- `FunctionInfo` carries name, flags, argument descriptions, return value
  description, and a native invoke callback.
- `PropertyValue` supports the initial value set:
  - bool;
  - signed and unsigned integers where currently needed;
  - float and double;
  - string;
  - `Vector2`, `Vector3`, `Quaternion`, `Transform`;
  - `LinearColor`;
  - asset reference;
  - object or component reference ids for saved documents.
- `PropertyPath` parses and formats paths such as
  `Actors[0].Components[StaticMeshComponent].Material`.
- registration is explicit C++ code through templates or small macros; no code
  generator is required in M8.

Initial flags:

- `Editable`
- `Serializable`
- `Transient`
- `ScriptVisible`
- `ScriptCallable`
- `ReadOnly`
- `Advanced`

Rules:

- Do not add networking, replication, config, GC, Blueprint, or undo flags in
  M8.
- Do not let property access silently reinterpret unsupported memory. Unsupported
  values should fail with a clear result.
- Do not require all reflected types to inherit one new base class.
- Prefer getter/setter callbacks over raw offsets for Scene and Asset types so
  revision tracking and validation continue to run through existing methods.

Verification:

- `AntReflectionTests` cover type registration, duplicate-name rejection,
  property enumeration order, get/set success, read-only rejection,
  unsupported-type rejection, function invocation, and `PropertyPath` parse and
  format.
- source tests confirm Reflection public headers do not include Scene, Asset,
  Renderer, RenderCore, RHI, DebugUI, Editor, Windows, D3D12, or ImGui headers.

## Workstream 2: Scene And Asset Metadata

Register the existing runtime concepts that M7 made concrete.

Add or update:

- `engine/Runtime/Asset/Public/AssetReference.h`
- `engine/Runtime/Asset/Public/AssetReflection.h`
- `engine/Runtime/Asset/Private/AssetReflection.cpp`
- `engine/Runtime/Asset/CMakeLists.txt`
- `engine/Runtime/Scene/Public/SceneReflection.h`
- `engine/Runtime/Scene/Private/SceneReflection.cpp`
- `engine/Runtime/Scene/CMakeLists.txt`
- `tests/Asset`
- `tests/Scene`

Core behavior:

- Asset metadata covers `StaticMeshAsset`, `TextureAsset`, `MaterialAsset`,
  `AssetReference`, and the asset value types that can be saved in M8.
- Scene metadata covers `Actor`, `ActorComponent`, `SceneComponent`,
  `StaticMeshComponent`, `CameraComponent`, and `DirectionalLightComponent`.
- `Actor` exposes editable and serializable display label.
- `SceneComponent` exposes editable and serializable relative transform.
- `StaticMeshComponent` exposes serializable static mesh reference, material
  reference, base-color adapter, and revision-sensitive setters.
- `DirectionalLightComponent` exposes editable and serializable enabled, color,
  intensity, and transform-derived direction data where appropriate.
- `CameraComponent` exposes enough camera data for round-trip scene tests.
- component metadata includes a component factory so a scene loader can create
  by type name without a hand-written `if type == ...` chain in the loader.

Rules:

- Scene and Asset may depend on Reflection; Reflection must not depend on them.
- Factories create normal C++ objects and components; they do not add UObject,
  CDO, or archetype semantics.
- Runtime `ActorHandle` and `ComponentHandle` stay runtime-only.
- Existing revision behavior remains authoritative. Metadata setters must call
  existing setters instead of mutating private data directly.

Verification:

- `AntAssetTests` cover asset metadata names, serializable properties, and
  asset-reference value conversion.
- `AntSceneTests` cover component type lookup, factory creation, reflected
  property enumeration, setter-driven revision changes, and old lifecycle tests.
- source tests confirm Scene public headers still avoid Renderer, RenderCore,
  RHI, D3D12, platform, DebugUI, and editor headers.

## Workstream 3: Stable Scene And Asset References

Separate saved identity from runtime handles.

Add or update:

- `engine/Runtime/Serialization/Public/SceneObjectId.h`
- `engine/Runtime/Serialization/Public/SceneDocument.h`
- `engine/Runtime/Serialization/Private`
- `engine/Runtime/Asset/Public/AssetReference.h`
- `tests/Serialization`
- `tests/Asset`
- `tests/Scene`

Core behavior:

- `SceneObjectId` is stable within one saved scene document.
- saved actor and component records use `SceneObjectId`, type name, display
  label, parent relationship where needed, and property tags.
- runtime `ActorHandle` and `ComponentHandle` are remapped during load but are
  not written to disk.
- `AssetReference` stores a normalized path or stable id string. It does not
  own loaded asset data in M8.
- scene load builds a remap table from saved ids to runtime handles.
- error messages include both object id and `PropertyPath` where available.

Rules:

- Do not introduce a full AssetManager, dependency graph, asset registry,
  package linker, hot reload, or GUID database in this workstream.
- Do not allow saved files to depend on actor slot order as identity.
- Do not make serialized ids globally unique across projects yet; document-scope
  stability is enough for M8.

Verification:

- `AntSerializationTests` cover id allocation, id remapping, duplicate id
  rejection, missing id rejection, asset-reference normalization, and runtime
  handle exclusion from serialized data.
- round-trip tests prove destroying and respawning actors does not make stale
  runtime handles valid after load.

## Workstream 4: Structured Text Serialization

Add a deterministic scene document path that uses Reflection metadata.

Add or update:

- `engine/Runtime/Serialization/Public/SceneSerializer.h`
- `engine/Runtime/Serialization/Public/SerializationResult.h`
- `engine/Runtime/Serialization/Public/SerializationDiagnostics.h`
- `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- `tests/Serialization`
- `tests/Serialization/Fixtures`

First file shape:

```text
AntScene 1
Actor 1 type=Actor label=Camera
  Component 2 type=CameraComponent
    RelativeTransform = ...
Actor 3 type=Actor label=Mesh
  Component 4 type=StaticMeshComponent
    StaticMesh = asset://Meshes/Triangle.antmesh
    Material = asset://Materials/Checker.antmat
```

The exact syntax can be refined during implementation, but it must be:

- deterministic;
- text-based;
- line- and field-oriented enough for good diagnostics;
- explicit about version, type names, object ids, component records, and
  property tags;
- easy to diff and review.

Core behavior:

- save walks `World` and reflected Scene properties into a `SceneDocument`;
- load creates actors and components by reflected factory, then applies
  properties through reflected setters;
- unknown type, unknown field, malformed value, duplicate id, missing asset
  reference, invalid parent, and setter failure produce structured diagnostics;
- unknown fields can be preserved or reported depending on version policy, but
  the first implementation must not silently drop data;
- serialization of default values should be deterministic. Delta serialization
  against defaults can be deferred unless the implementation stays simple.

Rules:

- Do not serialize raw pointers, `shared_ptr` addresses, RHI handles, renderer
  resources, ImGui ids, D3D12 descriptors, runtime actor handles, or component
  handles.
- Do not build a binary package format in M8.
- Do not add cooking, import/export tables, redirectors, or async loading.
- Keep custom parsers small. If a structured parser is introduced, it must be
  focused on this document format rather than becoming a general data language.

Verification:

- `AntSerializationTests` cover world save, world load, save-load-save stable
  output, scene with mesh/material/light/camera, invalid syntax, invalid type,
  invalid property, invalid asset reference, and detailed diagnostics.
- checked-in golden fixtures make round-trip changes visible in review.

## Workstream 5: Metadata-Driven Inspector

Replace ad hoc inspector type checks with Reflection metadata.

Add or update:

- `engine/Editor/AntEditor/Public/EditorInspectorModel.h`
- `engine/Editor/AntEditor/Private/EditorInspectorModel.cpp`
- `engine/Editor/AntEditor/Private/ImGui/InspectorPanel.cpp`
- `engine/Editor/AntEditor/CMakeLists.txt`
- `tests/Editor/EditorCoreTests.cpp`

Core behavior:

- selected actor snapshot includes reflected property rows for the actor and
  each component.
- property rows carry display name, property path, value type, editable state,
  category, current value, and diagnostics.
- editing a reflected property goes through `PropertyInfo` setter and therefore
  preserves Scene and Asset validation and revision behavior.
- Inspector controls cover bool, numbers, strings, vectors, transforms, colors,
  and asset references.
- unsupported reflected property types are displayed as read-only with a clear
  type name rather than hidden.

Enhancement included in M8:

- add a minimal editor command object for Inspector property edits. It should
  record target property path, old value, and new value, and support local
  undo/redo for property edits only.

Rules:

- Do not build a full editor transaction system in M8.
- Do not add retained UI or replace DebugUI.
- Do not make editor panels parse scene files directly. Editor models should go
  through runtime objects and Reflection.

Verification:

- `AntEditorTests` cover metadata-driven rows for selected actors and
  components, reflected label edits, reflected transform edits, material/base
  color edits, read-only property display, unsupported type display, and
  property-edit undo/redo.
- source tests confirm `EditorInspectorModel.cpp` no longer needs component
  type-name `dynamic_cast` chains for the registered components.

## Workstream 6: Asset Documents And References

Add only the asset persistence needed by scene round-trip and M7 content.

Add or update:

- `engine/Runtime/Asset/Public/AssetReference.h`
- `engine/Runtime/Serialization/Public/AssetDocument.h`
- `engine/Runtime/Serialization/Public/AssetSerializer.h`
- `engine/Runtime/Serialization/Private/AssetSerializer.cpp`
- `engine/Editor/AntEditor/Public/EditorAssetBrowserModel.h`
- `engine/Editor/AntEditor/Private/EditorAssetBrowserModel.cpp`
- `tests/Asset`
- `tests/Serialization`
- `tests/Editor`

Core behavior:

- define text asset documents for the first material and texture reference
  use cases, such as `.antmat` and a small texture descriptor if needed.
- `MaterialAsset` can round-trip base color and albedo texture reference.
- `TextureAsset` pixel payload can remain procedural or external in M8; the key
  is that references are stable and the renderer path can still consume loaded
  material data.
- AssetBrowser can recognize the new document extensions and report load
  diagnostics.

Rules:

- Do not build a full asset database, dependency graph, import pipeline,
  background scanner, hot reload, or cooked asset format.
- Do not require every asset type to support persistence before scene
  round-trip works.

Verification:

- `AntAssetTests` and `AntSerializationTests` cover material document
  round-trip, asset-reference value parsing, missing referenced asset
  diagnostics, and stable formatting.
- `AntEditorTests` cover AssetBrowser recognition and error reporting for the
  new asset document types.

## Workstream 7: Function Bridge

Add native reflected calls before adding a real script host.

Add or update:

- `engine/Runtime/Reflection/Public/FunctionInfo.h`
- `engine/Runtime/Reflection/Public/FunctionCall.h`
- `engine/Runtime/Reflection/Private/FunctionCall.cpp`
- `engine/Runtime/Scene/Public/SceneReflection.h`
- `engine/Runtime/Scene/Private/SceneReflection.cpp`
- `tests/Reflection`
- `tests/Scene`

Core behavior:

- `FunctionInfo` can invoke native callbacks by type and function name.
- arguments are passed as `PropertyValue` records with type checking.
- return values and diagnostics are explicit.
- initial functions should cover a small set that scripts or tools need:
  - actor label update;
  - scene-component transform update;
  - static-mesh material/base-color update;
  - directional-light color or intensity update.

Rules:

- Do not implement a bytecode VM.
- Do not add delegates, latent actions, networking, async script execution, or
  overloaded function resolution in M8.
- Do not bypass the same setters used by reflection properties.

Verification:

- `AntReflectionTests` cover success, wrong argument count, wrong argument type,
  unknown function, read-only target, and return diagnostics.
- `AntSceneTests` cover native calls that mutate Scene through normal setters
  and revision updates.

## Workstream 8: Script Component Prototype

Prove script lifecycle and Reflection access with a fake backend first.

Add or update:

- `engine/Runtime/Script/CMakeLists.txt`
- `engine/Runtime/Script/Public/ScriptComponent.h`
- `engine/Runtime/Script/Public/ScriptBackend.h`
- `engine/Runtime/Script/Public/ScriptContext.h`
- `engine/Runtime/Script/Private`
- `engine/Runtime/Scene` if component ownership hooks need a narrow extension
- `tests/Script`
- `tests/CMakeLists.txt`

Core behavior:

- `ScriptComponent` attaches to an actor like other components.
- `IScriptBackend` supports lifecycle callbacks:
  - `OnCreate`;
  - `OnBeginPlay`;
  - `OnTick`;
  - `OnEndPlay`;
  - `OnDestroy`.
- a fake backend in tests can read and write reflected properties and invoke
  reflected functions.
- script diagnostics route through Core logging or structured result objects.
- `World` gains only the minimal tick hook needed to drive script components,
  if no existing frame path can own the call.

Rules:

- Do not bind a production C# host into M8's pass/fail line.
- Do not expose hostfxr, CLR, Mono, COM, Windows, or platform handles in public
  Script headers.
- Do not support hot reload, script debugging, async tasks, managed object
  lifetime, or complex GC interop in M8.
- Do not let Script depend on Renderer, RHI, D3D12RHI, DebugUI, or EditorCore.

Verification:

- `AntScriptTests` cover lifecycle ordering, reflected property read/write,
  reflected function invocation, error reporting, disabled component behavior,
  missing backend behavior, and tick behavior.
- existing Sandbox and AntEditor smoke tests continue to pass when no script
  components are present.

## Final Merge Hardening Workstreams

These items were required before the final merge back to the main line. They
were not optional polish: M8 closure includes these checks as implemented and
verified hardening work.

### PropertyPath Query Helpers

Add helper APIs to resolve a property path from an object plus registry. Use it
for diagnostics, inspector command targets, serialization errors, and script
access. Keep collection support limited to the scene document paths needed in
M8.

Also use this hardening pass to remove duplicated component type-name helpers
from serialization and script code. Component type resolution should be owned by
Scene reflection metadata or a single Scene reflection helper, not by local
`dynamic_cast` chains in each consumer.

### Schema Version And Redirects

Add document version, type redirect, and property redirect tables. This is not
UE custom-version infrastructure. It should support simple renames such as
`MaterialBaseColor` to `BaseColor` and fail loudly on ambiguous redirects.

### Serialization Diagnostics

Diagnostics should include file path when available, line, column when
available, object id, type name, property path, severity, and message. This is a
first-class M8 quality bar, not polish.

### Inspector Validation Metadata

Support display name, category, read-only state, range hints, and advanced
flags. Keep UI-specific layout policy inside EditorCore, not Reflection.

### Golden Round-Trip Tests

Check in small `.antscene` and `.antmat` fixtures. Save-load-save should produce
stable output. Failing diffs should be easy to review.

For the concrete merge checklist, see
`docs/architecture/milestone-8-final-merge-hardening-plan.md`.

## Deferred After Milestone 8

The following are valuable but should not block M8:

- reflection code generation or a small UHT-like tool;
- full asset manager, asset registry, dependency graph, hot reload, import
  workers, or cooked assets;
- prefab or archetype-lite system;
- full editor transaction system;
- save-game slot layer distinct from scene documents;
- true C# host integration;
- script hot reload, script debugger, managed/native lifetime policy, and async
  script tasks;
- visual scripting, node graph editor, Kismet-like compiler, or bytecode VM;
- reflection-assisted reference tracking for future GC;
- network replication metadata;
- binary package format or linker.

## Focused Gate

Use the explicit CMake path on this machine:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntAssetTests AntSceneTests AntReflectionTests AntSerializationTests AntScriptTests AntEditorTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntCoreTests|AntAssetTests|AntSceneTests|AntReflectionTests|AntSerializationTests|AntScriptTests|AntEditorTests|AntSandboxSmoke|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorSmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI|hostfxr|coreclr|mono|nethost" engine/Runtime/Reflection/Public engine/Runtime/Serialization/Public engine/Runtime/Script/Public engine/Runtime/Scene/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

Reflection dependency check:

```powershell
rg -n "#include \"(Actor|World|SceneComponent|StaticMeshComponent|MaterialAsset|TextureAsset|RHI|Renderer|RenderCore|DebugUI|Editor)" engine/Runtime/Reflection/Public engine/Runtime/Reflection/Private
```

Serialization saved-handle check:

```powershell
rg -n "ActorHandle|ComponentHandle|0x[0-9A-Fa-f]+|shared_ptr|IRHI|ImTextureID|D3D12" tests/Serialization/Fixtures
```

Full merge gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

## Closed Definition Of Done

Milestone 8 is closed because:

- `AntReflection` exists and is covered by focused tests;
- Type, property, function, property-path, and editor-hint metadata can be
  registered without a code generator;
- Asset and Scene types needed by the M7 demo path expose metadata;
- reflected setters preserve existing Scene and Asset validation and revision
  behavior;
- component factories can create registered component types by name;
- saved scene data uses stable scene ids and asset references, not runtime
  handles or pointers;
- structured text scene save-load-save round-trip is deterministic;
- serialization diagnostics identify failing type names, object ids, and
  property paths;
- AntEditor inspector rows and edits are driven by Reflection metadata for the
  registered types;
- Inspector property edits have a minimal local undo/redo command path;
- material asset documents and references can round-trip enough data for the
  M7 material and texture path;
- native reflected function calls work with type-checked arguments and explicit
  diagnostics;
- `ScriptComponent` plus a fake backend proves lifecycle, reflected property
  access, and reflected function invocation;
- Sandbox and AntEditor still pass D3D12 and NullRHI smoke tests with the new
  modules linked as needed;
- public boundary checks and full verification gates pass.

## Follow-Up Roadmap

After this milestone:

- a small code generator can replace hand-written metadata registration once
  registration patterns stabilize;
- a real C# host can be evaluated behind the `IScriptBackend` boundary;
- asset management can grow from asset references and text documents into a
  manifest, dependency graph, and import pipeline;
- prefab or archetype-lite work can build on stable ids and property tags;
- reflection-assisted reference tracking can become a future GC foundation only
  after ownership and serialization behavior are proven.
