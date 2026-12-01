# Milestone 9 Project And AssetRegistry-lite Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the full M9 project and asset identity workflow: AntEditor and AntSandbox open a project, scan content roots into an AssetRegistry, load assets through AssetManager, and persist asset references by stable identity instead of process-local pointers.

**Architecture:** M9 adds a small `AntProject` module below Asset/Editor and expands `AntAsset` into four layers: value identity (`AssetId`, `AssetPath`, `AssetReference`), metadata (`AssetData`, `AssetMetadata`), discovery/query (`AssetRegistry`), and load policy (`AssetImporter`, `AssetManager`, `AssetHandle`). Editor and runtime consume registry data and manager handles; files keep soft references. This follows UE's descriptor/registry/soft-path/manager separation without copying package/linker/cook/async-gatherer complexity.

**Tech Stack:** C++20, CMake, Catch2, AntCore `Guid`/`Result`/`HandleTable`, AntLog 2.0, existing AntAsset/AntSerialization/AntEditor/Renderer modules, `windows-vs2026-debug` preset.

---

## Scope

M9 is allowed to be a substantial milestone. Do not shrink it to only value types. The finish line is a vertical slice:

- a sample `.antproject` opens in AntEditor;
- content roots map to `asset://<Root>/<RelativePath>` paths;
- `.antmesh`, `.antmat`, `.anttex`, and `.antscene` appear as registry records;
- Asset Browser is backed by registry data, not private recursive scanning;
- AssetManager owns loaded assets and returns `AssetHandle`;
- Scene/material references save soft identity, not loaded pointers;
- AntSandbox can build its sample scene by loading assets through the project/asset path.

Out of scope: UE package/linker files, redirectors, cook/chunk rules, hot reload, background gatherer, thumbnails, Blueprint/UObject object paths, plugin marketplace metadata.

## File Map

Create:

- `engine/Runtime/Project/CMakeLists.txt`
- `engine/Runtime/Project/Public/ProjectDescriptor.h`
- `engine/Runtime/Project/Public/ProjectPaths.h`
- `engine/Runtime/Project/Public/ProjectContext.h`
- `engine/Runtime/Project/Private/ProjectDescriptor.cpp`
- `engine/Runtime/Project/Private/ProjectPaths.cpp`
- `engine/Runtime/Project/Private/ProjectContext.cpp`
- `engine/Runtime/Asset/Public/AssetId.h`
- `engine/Runtime/Asset/Public/AssetPath.h`
- `engine/Runtime/Asset/Public/AssetType.h`
- `engine/Runtime/Asset/Public/AssetData.h`
- `engine/Runtime/Asset/Public/AssetMetadata.h`
- `engine/Runtime/Asset/Public/AssetRegistry.h`
- `engine/Runtime/Asset/Public/AssetHandle.h`
- `engine/Runtime/Asset/Public/AssetImporter.h`
- `engine/Runtime/Asset/Public/AssetManager.h`
- `engine/Runtime/Asset/Private/AssetId.cpp`
- `engine/Runtime/Asset/Private/AssetPath.cpp`
- `engine/Runtime/Asset/Private/AssetMetadata.cpp`
- `engine/Runtime/Asset/Private/AssetRegistry.cpp`
- `engine/Runtime/Asset/Private/AssetImporter.cpp`
- `engine/Runtime/Asset/Private/AssetManager.cpp`
- `tests/Project/ProjectTests.cpp`
- `tests/Asset/AssetIdentityTests.cpp`
- `tests/Asset/AssetRegistryTests.cpp`
- `tests/Asset/AssetManagerTests.cpp`
- `tests/Fixtures/SampleProject/Sample.antproject`
- `tests/Fixtures/SampleProject/Content/Meshes/Triangle.antmesh`
- `tests/Fixtures/SampleProject/Content/Meshes/Triangle.antmeta`
- `tests/Fixtures/SampleProject/Content/Materials/Checker.antmat`
- `tests/Fixtures/SampleProject/Content/Materials/Checker.antmeta`
- `tests/Fixtures/SampleProject/Content/Textures/Checker.anttex`
- `tests/Fixtures/SampleProject/Content/Textures/Checker.antmeta`
- `tests/Fixtures/SampleProject/Content/Scenes/Startup.antscene`
- `tests/Fixtures/SampleProject/Content/Scenes/Startup.antmeta`

Modify:

- `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `engine/Runtime/Asset/CMakeLists.txt`
- `engine/Runtime/Asset/Public/AssetReference.h`
- `engine/Runtime/Asset/Private/AssetReference.cpp`
- `engine/Runtime/Asset/Public/MaterialAsset.h`
- `engine/Runtime/Asset/Private/MaterialAsset.cpp`
- `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- `engine/Runtime/Scene/Private/StaticMeshComponent.cpp`
- `engine/Runtime/Serialization/Public/AssetDocument.h`
- `engine/Runtime/Serialization/Private/AssetSerializer.cpp`
- `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- `engine/Editor/AntEditor/Public/EditorContext.h`
- `engine/Editor/AntEditor/Public/EditorAssetBrowserModel.h`
- `engine/Editor/AntEditor/Private/EditorContext.cpp`
- `engine/Editor/AntEditor/Private/EditorAssetBrowserModel.cpp`
- `engine/Editor/AntEditor/Private/ImGui/AssetBrowserPanel.cpp`
- `programs/AntEditor/src/AntEditorListener.h`
- `programs/AntEditor/src/AntEditorRunMode.h`
- `programs/AntEditor/src/Main.cpp`
- `programs/Sandbox/src/SandboxRunMode.h`
- `programs/Sandbox/src/Main.cpp`
- `programs/Sandbox/src/SandboxDemoScene.h`
- `docs/architecture/milestone-9-core-foundation-exceptions.md`

## Data Contracts

Use this concrete shape unless live code forces a narrower adjustment:

```cpp
namespace Ant::Project
{
    struct ProjectContentRoot { std::string m_Name; std::filesystem::path m_Path; };
    struct ProjectDescriptor
    {
        int m_FileVersion = 1;
        std::string m_Name;
        std::string m_EngineVersion;
        std::vector<ProjectContentRoot> m_ContentRoots;
        Ant::Asset::AssetReference m_StartupScene;
        std::vector<std::string> m_Modules;
    };
}

namespace Ant::Asset
{
    enum class AssetType { Unknown, StaticMesh, Material, Texture, Scene };
    struct AssetId { Ant::Guid m_Guid; bool m_bPersistent = false; };
    class AssetPath { /* asset://Root/Relative/Name.ext */ };
    class AssetReference { AssetId m_Id; AssetPath m_Path; AssetType m_TypeHint = AssetType::Unknown; };
    struct AssetData
    {
        AssetId m_Id;
        AssetPath m_Path;
        AssetType m_Type = AssetType::Unknown;
        std::filesystem::path m_SourceFile;
        std::string m_DisplayName;
        std::map<std::string, std::string> m_Tags;
        std::vector<AssetReference> m_Dependencies;
        bool m_bHasPersistentMetadata = false;
    };
}
```

`.antmeta` is JSON-like and intentionally small:

```json
{
  "FileVersion": 1,
  "Id": "11111111-2222-3333-4444-555555555555",
  "Type": "StaticMesh",
  "Tags": { "Source": "Fixture" },
  "Dependencies": []
}
```

## Task 1: Project Module And Descriptor Tests

**Files:**
- Create: `engine/Runtime/Project/*`
- Modify: `CMakeLists.txt`
- Test: `tests/Project/ProjectTests.cpp`, `tests/CMakeLists.txt`

- [ ] Add `AntProject` to the top-level CMake before `AntAsset`.
- [ ] Create `ProjectDescriptor`, `ProjectDescriptorLoadResult`, `ProjectDescriptor::LoadFromFile`, and `ProjectDescriptor::LoadFromText`.
- [ ] Write tests that load a sample descriptor with `Name`, `EngineVersion`, one `ContentRoots` entry, and `StartupScene`.
- [ ] Write failure tests for missing project name, duplicate content root names, absolute content root escaping the project directory, unsupported `FileVersion`, and malformed JSON.
- [ ] Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntProjectTests
out\build\windows-vs2026\tests\Debug\AntProjectTests.exe
```

Expected first run after tests only: compile failure for missing `AntProject`. Expected after implementation: all `AntProjectTests` pass.

## Task 2: ProjectPaths And ProjectContext

**Files:**
- Create/modify: `ProjectPaths.h/.cpp`, `ProjectContext.h/.cpp`
- Test: `tests/Project/ProjectTests.cpp`

- [ ] Add path normalization from descriptor-relative roots to canonical filesystem roots.
- [ ] Add `ProjectContext::Open(projectFile)`, `GetProjectRoot()`, `GetContentRoots()`, `ResolveAssetPath(AssetPath)`, and `MakeAssetPath(filesystemPath)`.
- [ ] Tests must prove `asset://Game/Meshes/Triangle.antmesh` maps to `Content/Meshes/Triangle.antmesh`, backslashes normalize, `..` outside the root is rejected, and unknown root names fail with a diagnostic.
- [ ] Add `tests/Fixtures/SampleProject/Sample.antproject`.
- [ ] Run `AntProjectTests.exe` again.

## Task 3: Asset Identity, Paths, And Reference Upgrade

**Files:**
- Create: `AssetId.h/.cpp`, `AssetPath.h/.cpp`, `AssetType.h`
- Modify: `AssetReference.h/.cpp`, `Asset/CMakeLists.txt`
- Test: `tests/Asset/AssetIdentityTests.cpp`

- [ ] `AssetPath::Parse` accepts only `asset://Root/Relative/File.ext`, normalizes slash direction, rejects empty root, empty relative path, drive letters, `..`, and duplicate slashes after the root.
- [ ] `AssetId::Parse` wraps `Ant::Guid::Parse`; `AssetId::Persistent(Guid)` sets `m_bPersistent=true`; zero GUID is invalid for persistent ids.
- [ ] Keep `AssetReference(std::string path)` and `GetPath()` compatibility for M8 tests, but store the parsed `AssetPath` internally when possible.
- [ ] Add `AssetReference::FromIdAndPath`, `GetId()`, `GetAssetPath()`, `GetTypeHint()`, and `IsPersistent()`.
- [ ] Tests must prove old `AssetReference("asset://Materials\\Checker.antmat")` still returns normalized text while new references carry id/path/type.
- [ ] Run `AntAssetTests.exe`; existing M8 reference tests must still pass.

## Task 4: AssetMetadata And Registry Scan

**Files:**
- Create: `AssetMetadata.h/.cpp`, `AssetData.h`, `AssetRegistry.h/.cpp`
- Test: `tests/Asset/AssetRegistryTests.cpp`, `tests/Fixtures/SampleProject/Content/**`

- [ ] Implement metadata load/save for `.antmeta` with `FileVersion`, `Id`, `Type`, `Tags`, and `Dependencies`.
- [ ] `AssetRegistry::ScanContentRoots(ProjectContext)` synchronously walks roots and recognizes `.antmesh`, `.antmat`, `.anttex`, `.antscene`.
- [ ] For each source file, look for `<stem>.antmeta`; if present, id/type/tags/dependencies come from metadata. If missing, create a record with `AssetId{}` and `m_bHasPersistentMetadata=false`, and emit an AntLog warning.
- [ ] Detect duplicate asset paths, duplicate persistent ids, source file outside content roots, metadata type mismatch, and unsupported metadata version.
- [ ] Tests must scan the sample project and assert exact records for mesh/material/texture/scene.
- [ ] Run `AntAssetTests.exe`.

## Task 5: Registry Query Surface And Diagnostics

**Files:**
- Modify: `AssetRegistry.h/.cpp`
- Test: `tests/Asset/AssetRegistryTests.cpp`

- [ ] Add `FindById`, `FindByPath`, `GetAssetsByType`, `EnumerateAssets`, `GetDependencies`, `GetDiagnostics`, and `Clear`.
- [ ] Store small indexes by id, path, and type. Keep tag filtering simple: linear scan through `m_Tags`.
- [ ] Add deterministic sorting: asset browser order is path first, display name second.
- [ ] Tests must cover stale rescan removing deleted records, changed metadata replacing old tags, duplicate id diagnostics, and dependency lookup.
- [ ] Run `AntAssetTests.exe`.

## Task 6: AssetImporter Registry

**Files:**
- Create: `AssetImporter.h/.cpp`
- Modify: `AntMeshLoader.h/.cpp` only if the loader needs a stream/file adapter
- Test: `tests/Asset/AssetManagerTests.cpp`

- [ ] Define importer callbacks for `StaticMesh`, `Material`, `Texture`, and `Scene`.
- [ ] Static mesh importer wraps existing `Ant::Asset::LoadAntMesh`.
- [ ] Material importer wraps existing `Ant::Serialization::AssetSerializer::LoadMaterial`.
- [ ] Texture importer can load the existing `.anttex` fixture format used by M8, or return a typed diagnostic if the current format is only a document placeholder.
- [ ] Scene importer wraps `Ant::Serialization::SceneSerializer::Load`.
- [ ] Tests must prove importer selection by `AssetType` and source extension, wrong type produces a typed error, and missing importer is reported.

## Task 7: AssetManager, AssetHandle, And Loaded Cache

**Files:**
- Create: `AssetHandle.h`, `AssetManager.h/.cpp`
- Test: `tests/Asset/AssetManagerTests.cpp`

- [ ] Define `using AssetHandle = Ant::Core::Handle<AssetHandleTag>`.
- [ ] Store loaded entries in `Ant::Core::HandleTable<LoadedAsset, AssetHandleTag>`.
- [ ] `LoadedAsset` holds `AssetData`, `AssetType`, and one internal Ant pointer/document field for the loaded payload.
- [ ] Add `Load(AssetReference)`, `Load(AssetPath)`, `ResolveStaticMesh`, `ResolveMaterial`, `ResolveTexture`, `ResolveSceneDocument`, `Release`, `IsLoaded`, and `GetLoadedCount`.
- [ ] Cache hits return the existing handle for the same persistent id or path.
- [ ] Releasing the last handle invalidates the generation; stale handles resolve to null.
- [ ] Tests must cover cache hit, release/unload, stale handle, wrong typed resolve, missing asset, and metadata-less asset warning.
- [ ] Run `AntAssetTests.exe`.

## Task 8: Serialization Integration

**Files:**
- Modify: `Serialization/Public/AssetDocument.h`, `Serialization/Private/AssetSerializer.cpp`, `Serialization/Private/SceneSerializer.cpp`
- Test: `tests/Serialization/SceneSerializationTests.cpp`

- [ ] Preserve old `asset://Path` text loading.
- [ ] Add optional serialized asset id form for material texture and scene component asset properties:

```text
AlbedoTexture = AssetRef(Id=11111111-2222-3333-4444-555555555555, Path=asset://Game/Textures/Checker.anttex, Type=Texture)
```

- [ ] Save new references with id/path/type when `AssetReference::IsPersistent()` is true; otherwise save the old path-only form and add a serialization warning record.
- [ ] Load both path-only and id/path/type forms.
- [ ] Tests must round-trip both forms and report clear diagnostics for invalid id, invalid path, and mismatched type text.
- [ ] Run `AntSerializationTests.exe`.

## Task 9: Editor Project State And Registry-backed Asset Browser

**Files:**
- Modify: `EditorContext.h/.cpp`, `EditorAssetBrowserModel.h/.cpp`, `AssetBrowserPanel.cpp`, `AntEditorListener.h`
- Test: `tests/Editor/EditorCoreTests.cpp`, `programs/AntEditor/CMakeLists.txt`

- [ ] `EditorContext` owns `ProjectContext`, `AssetRegistry`, and `AssetManager`.
- [ ] Add `EditorContext::OpenProject(projectFile)` and `GetProjectContext()/GetAssetRegistry()/GetAssetManager()`.
- [ ] Replace `EditorAssetBrowserModel::SetRoots` with `SetRegistry(const AssetRegistry*)` or `RefreshFromRegistry`.
- [ ] `EditorAssetEntry` stores `AssetData`, display name, type, path, id text, persistent metadata state, and load state.
- [ ] Asset Browser panel displays path/type/id/load state and offers `Rescan` plus type-aware `Load` for mesh/material/scene.
- [ ] `AntEditorListener::OnInit` opens the sample project instead of hard-coding `ANT_EDITOR_ASSET_ROOT`.
- [ ] Tests must prove old root-scanning behavior is gone from `EditorAssetBrowserModel.cpp`, entries come from registry, and `Load` uses `AssetManager`.
- [ ] Run `AntEditorTests.exe`.

## Task 10: Runtime Demo Path Uses AssetManager

**Files:**
- Modify: `SandboxRunMode.h`, `SandboxDemoScene.h`, `programs/Sandbox/src/Main.cpp`, `AntEditorRunMode.h`, `programs/AntEditor/src/Main.cpp`
- Test: `tests/Sandbox/SandboxModeTests.cpp`, `tests/Editor/AntEditorRunModeTests.cpp`

- [ ] Add `--project=<path>` to AntSandbox and AntEditor, defaulting to the sample project for smoke tests.
- [ ] Sandbox opens `ProjectContext`, scans registry, creates `AssetManager`, loads startup mesh/material/texture references, and builds the demo scene from loaded assets.
- [ ] AntEditor opens the same project and keeps existing NullRHI smoke support.
- [ ] Missing project path exits cleanly with AntLog error and non-crashing smoke behavior.
- [ ] Tests must cover command-line parsing for `--project=`, invalid project, and default sample project.

## Task 11: Scene/Material Public Boundary Migration

**Files:**
- Modify: `StaticMeshComponent.h/.cpp`, `MaterialAsset.h/.cpp`, renderer sync code touched by compile errors, `milestone-9-core-foundation-exceptions.md`
- Test: `tests/Scene/SceneReflectionTests.cpp`, `tests/Renderer/RenderSceneTests.cpp`, `tests/Renderer/FirstLightRendererLifetimeTests.cpp`

- [ ] Keep `StaticMeshComponent` persistent fields as `AssetReference`.
- [ ] Replace public setter/getter pairs that expose loaded `SharedPtr` with handle/reference oriented methods:

```cpp
void SetStaticMeshReference(Ant::Asset::AssetReference reference) noexcept;
const Ant::Asset::AssetReference& GetStaticMeshReference() const noexcept;
void SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle handle) noexcept;
Ant::Asset::AssetHandle GetLoadedStaticMeshHandle() const noexcept;
```

- [ ] `MaterialAsset` stores albedo texture as `AssetReference` and optional loaded texture handle instead of public `SharedPtr`.
- [ ] Renderer sync resolves handles through `AssetManager` at the edge; renderer-side resources may keep private Ant pointers after upload if that is the smallest safe bridge.
- [ ] Remove the M9 transitional ownership notes for `StaticMeshComponent`, `MaterialAsset`, and `EditorAssetBrowserModel` from the exception document once public headers no longer expose them.
- [ ] Run focused Scene/Renderer tests after each public-header migration.

## Task 12: Logging, Diagnostics, And UX Polish

**Files:**
- Modify: `AssetRegistry.cpp`, `AssetManager.cpp`, `EditorAssetBrowserModel.cpp`, `AssetBrowserPanel.cpp`
- Test: `tests/Core/LogTests.cpp`, `tests/Editor/EditorCoreTests.cpp`, `tests/Asset/AssetRegistryTests.cpp`

- [ ] Define `LogAssetRegistry`, `LogAssetManager`, and `LogProject`.
- [ ] Asset scan summary logs include project name, root count, scanned file count, registered asset count, warning count, and duplicate count.
- [ ] Asset Browser exposes registry diagnostics count and per-entry warning state without changing Core log record format.
- [ ] Missing asset, duplicate id, type mismatch, unsupported metadata version, and failed import each produce a precise diagnostic with source file or asset path.
- [ ] Tests use fake sinks or diagnostics records; do not assert on localized console formatting.

## Task 13: Full Verification Gate

**Files:**
- Modify docs only if the live implementation changes the plan boundary.

- [ ] Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntProjectTests AntAssetTests AntSerializationTests AntSceneTests AntRendererTests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render --project=tests\Fixtures\SampleProject\Sample.antproject
out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe --smoke --project=tests\Fixtures\SampleProject\Sample.antproject
out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe --smoke --rhi=null --project=tests\Fixtures\SampleProject\Sample.antproject
rg -n "Ant::SharedPtr<const Ant::Asset|std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" engine/Runtime/*/Public engine/Editor/AntEditor/Public
git diff --check
```

- [ ] Any remaining grep hit must be documented in `docs/architecture/milestone-9-core-foundation-exceptions.md` with owner and removal trigger.
- [ ] `AntSandbox` smoke output must show the scene was built from project asset references.
- [ ] `AntEditor` smoke output must show the project opened, registry scan completed, and Asset Browser has registry entries.

## Suggested Goal Objective

Use this objective when starting the long-running implementation goal:

```text
Implement AntEngine Milestone 9 Project And AssetRegistry-lite from docs/superpowers/plans/2026-07-09-milestone-9-project-assetregistry-lite.md, keeping M9 broad enough to open a sample .antproject, scan assets into AssetRegistry, load through AssetManager handles, migrate public asset ownership boundaries away from transitional SharedPtr, and verify AntSandbox plus AntEditor smoke paths with windows-vs2026-debug.
```

## Self-review

- Spec coverage: covers project descriptor/context, asset id/path/reference, registry scan/query, importer/manager, editor browser, serialization, runtime smoke, public ownership migration, diagnostics, and verification.
- Placeholder scan: no open placeholder tasks are left; each task names concrete files, behavior, and test gates.
- Type consistency: `AssetId`, `AssetPath`, `AssetReference`, `AssetData`, `AssetRegistry`, `AssetHandle`, `AssetImporter`, and `AssetManager` are used consistently across tasks.
