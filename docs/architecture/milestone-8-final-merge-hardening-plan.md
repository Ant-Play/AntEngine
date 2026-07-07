# Milestone 8 Final Merge Hardening Plan

Status: completed on `master` after `567d126 fix: close m8 final review gaps`.

Milestone 8 is the reflection, serialization, editor metadata, and script
prototype milestone. This document is now the final merge hardening record for
the closed M8 implementation. The goal was to keep M8 small enough to land while
removing the known weak points that would make the milestone hard to review or
easy to break later.

## Current Baseline

The implementation now lives on `master`. The original feature work happened in:

```text
G:\AntEngine\.worktrees\milestone-8-reflection-serialization-script
```

That worktree has been merged back; this path is kept only as historical
context for the branch that produced the closed M8 slice.

The closed M8 implementation covers the main vertical slice:

- `AntReflection` metadata, property values, functions, and property paths;
- Scene and Asset reflection registration;
- `.antscene` and `.antmat` text serialization;
- reflected AntEditor inspector rows with local undo/redo;
- `ScriptComponent`, fake backend lifecycle, property access, and function
  calls;
- focused tests, full build, full CTest, smoke tests, and public-boundary scans
  passed on the merged main-line code.

The final closure reran the gates after the hardening items below.

## Acceptance Rule

M8 was accepted after:

- the prototype was protected in git;
- serializer and script consumers use one reflected component type resolver;
- golden `.antscene` and `.antmat` fixtures are checked in and round-trip
  deterministically;
- diagnostics, editor metadata, and redirects meet the bounded M8 bar below;
- the full verification gate passed after those changes.

Running `AntEditor.exe` is a useful manual smoke test, especially for inspector
and asset-browser behavior, but it is not the whole acceptance gate.

## Task 1: Protect The Prototype

Before refactoring or fixture work, the current result had to be recoverable.

- Reviewed `git status --short` in the M8 worktree.
- Staged all intended M8 files, including new runtime modules, tests, and docs.
- Created a protective local commit for the verified prototype.
- Preserved unrelated user work if any appeared in the worktree.

Protective commit:

```text
809873e feat: add m8 reflection serialization script prototype
```

This commit was the checkpoint before final acceptance hardening.

## Task 2: Centralize Component Type Resolution

Current issue:

- `EditorInspectorModel.cpp` is already reflection-driven for this concern.
- `SceneSerializer.cpp` still has a local `ComponentTypeName` helper.
- `ScriptContext.cpp` still has a local `ComponentTypeName` helper.
- `SceneReflection.cpp` has the central type-name helper, but the ownership
  boundary is not yet enforced.

Required result:

- Scene reflection owns component type-name resolution and component factories.
- Serialization and script code call the central Scene reflection API.
- No local component type-name `dynamic_cast` helper remains in serializer or
  script code.
- The only acceptable type-discrimination code is the single Scene reflection
  registration/resolver path, unless the registry metadata fully replaces it.

Verification:

```powershell
rg -n "ComponentTypeName|dynamic_cast" engine/Runtime/Serialization engine/Runtime/Script
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSerializationTests|AntScriptTests|AntSceneTests|AntEditorTests"
```

The `rg` command should not find consumer-side component type-name helpers.

## Task 3: Add Golden Serialization Fixtures

Current issue:

- Round-trip tests mostly use inline strings.
- Review diffs cannot easily show file-format drift.

Required result:

- Add `tests/Serialization/Fixtures/GoldenScene.antscene`.
- Add `tests/Serialization/Fixtures/GoldenMaterial.antmat`.
- Wire the fixture directory into `AntSerializationTests` through CMake, for
  example with `ANT_SERIALIZATION_FIXTURE_DIR`.
- Tests load each fixture, save it again, and compare the exact text output.
- Fixture contents must include the M8 core cases: actor label, camera,
  static-mesh component, material asset reference, material base color, and at
  least one light component.
- Fixture files must not contain runtime handles, raw pointer-looking values,
  backend resources, or editor/RHI types.

Verification:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSerializationTests"
rg -n "ActorHandle|ComponentHandle|0x[0-9A-Fa-f]+|shared_ptr|IRHI|ImTextureID|D3D12" tests/Serialization/Fixtures
```

The fixture scan should produce no matches.

## Task 4: Close Diagnostics

Required diagnostic fields:

- severity;
- message;
- source name or path when the caller has one;
- line and column when the parser can identify them;
- scene object id when available;
- reflected type name when available;
- property path when available.

Required behavior:

- unknown type, unknown field, malformed value, duplicate id, missing id,
  invalid parent, invalid asset reference, and setter failure produce structured
  diagnostics;
- diagnostics are surfaced through serialization and script result objects
  rather than only logs;
- string-based loaders may use an explicit source-name overload so tests can
  still verify source reporting without requiring file IO.

Verification:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSerializationTests|AntScriptTests|AntEditorTests"
```

The tests should assert the diagnostic fields directly, not just success/fail.

## Task 5: Finish Editor Metadata And Validation

Required result:

- reflected rows expose display name, category, property path, value type,
  editable/read-only state, range hints where present, advanced flag, current
  value, and diagnostics;
- unsupported reflected property types appear read-only with a clear type name;
- inspector edits use reflected setters and preserve existing revision behavior;
- local property-edit undo/redo remains limited to inspector property edits.

Required tests:

- selected actor rows include reflected actor and component properties;
- transform, label, material reference, and base-color edits go through
  reflection;
- read-only rows reject edits;
- unsupported rows are visible and read-only;
- undo and redo restore old/new reflected values.

## Task 6: Add Bounded Version And Redirect Policy

Required result:

- scene and material documents carry an explicit version;
- serializer has small type and property redirect tables;
- simple renames can be mapped, such as an old material color property name to
  the current base-color property;
- ambiguous redirects, missing targets, and redirect cycles fail loudly with
  diagnostics;
- redirects are limited to M8 document fields and do not become a package
  linker, asset registry, or UE-style custom-version system.

Required tests:

- loading a fixture with an old property name maps to the current reflected
  property;
- unknown fields still report diagnostics when no redirect applies;
- ambiguous or cyclic redirects fail with clear messages.

## Task 7: Final Verification Gate

Final closure used this gate after all hardening tasks were implemented.

Focused build:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntAssetTests AntSceneTests AntReflectionTests AntSerializationTests AntScriptTests AntEditorTests AntSandbox AntEditor
```

Focused test and smoke gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntCoreTests|AntAssetTests|AntSceneTests|AntReflectionTests|AntSerializationTests|AntScriptTests|AntEditorTests|AntSandboxSmoke|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorSmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Full gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Boundary scans:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI|hostfxr|coreclr|mono|nethost" engine/Runtime/Reflection/Public engine/Runtime/Serialization/Public engine/Runtime/Script/Public engine/Runtime/Scene/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
rg -n "#include \"(Actor|World|SceneComponent|StaticMeshComponent|MaterialAsset|TextureAsset|RHI|Renderer|RenderCore|DebugUI|Editor)" engine/Runtime/Reflection/Public engine/Runtime/Reflection/Private
rg -n "ComponentTypeName|dynamic_cast" engine/Runtime/Serialization engine/Runtime/Script
rg -n "ActorHandle|ComponentHandle|0x[0-9A-Fa-f]+|shared_ptr|IRHI|ImTextureID|D3D12" tests/Serialization/Fixtures
git diff --check
```

The first, second, third, and fourth `rg` commands should produce no matches
for the forbidden patterns they scan.

Manual AntEditor smoke:

```powershell
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe'
```

Use this to spot-check that the editor launches and the reflection-driven
inspector/asset-browser surfaces are still usable. Automated tests remain the
acceptance source of truth.

## Commit And Merge Shape

The commits were kept reviewable:

1. Protective prototype commit.
2. Component type resolution hardening.
3. Golden fixtures and deterministic round-trip assertions.
4. Diagnostics, editor metadata, and redirect closure.
5. Final gate and documentation cleanup if needed.

M8 was merged back to the main line after the final gate passed on the
completed branch.

## Deferred Outside Milestone 8

These remain outside this milestone:

- reflection code generation or a UHT-like parser;
- a production C# host, script debugger, hot reload, managed lifetime policy,
  or async script runtime;
- visual scripting, node graph editing, compiler, or bytecode VM;
- full asset manager, asset registry, dependency graph, importer workers,
  package linker, cooked asset format, or hot reload;
- prefab or archetype system;
- full editor transaction system beyond local inspector property undo/redo;
- network replication metadata;
- reflection-assisted GC or ownership tracking.
