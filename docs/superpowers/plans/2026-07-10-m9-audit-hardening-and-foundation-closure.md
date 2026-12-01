# Milestone 9 Audit Hardening And Foundation Closure Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the audited Milestone 9 semantic gaps before merge, then close the cross-cutting foundation defects that must not be carried into Milestone 10.

**Architecture:** Work is split into two sequential gates. Track A runs on `codex/m9-project-assetregistry-lite` and must pass before that branch can merge; Track B starts only after the M9 merge and runs on the resulting `master`. The plan strengthens failure atomicity, persistent identity, runtime status propagation, and test evidence without pulling full M10 transactions, M11 persistence, M12 RHI 2.0, or M13 shader infrastructure forward.

**Tech Stack:** C++20, CMake 4.3.2, MSVC/Visual Studio 2026 presets, Catch2, AntCore `Status`/`Result`, AntProject, AntAsset, AntSerialization, AntScene, AntApplication, AntEditor, NullRHI, and D3D12RHI.

---

## Scope And Ordering

### Track A: M9 Pre-Merge Gate

Execute Tasks 0-7 in:

```text
G:\AntEngine\.worktrees\m9-project-assetregistry-lite
branch: codex/m9-project-assetregistry-lite
baseline: 0c5e950 feat: add project and asset registry lite
```

Track A owns only M9 integration correctness:

- listener/project failures produce stable non-zero process exit codes;
- `.antproject` and `.antmeta` use one strict JSON reader instead of regular expressions;
- metadata is lossless across load/save/load;
- registry refresh cannot destroy the last valid snapshot on a fatal scan error;
- failed dependency loads roll back cache acquisitions and reference counts;
- optional asset references round-trip explicitly;
- editor/runtime scene loading preserves and resolves the same persistent asset identity.

Do not merge the M9 branch until Task 7 passes.

### Track B: Post-M9 Foundation Closure

Execute Tasks 8-14 only after Track A has been fast-forwarded into `master`.

Track B owns defects already exposed by the current engine surface:

- scene loads are no-abort and all-or-nothing;
- Memory tracking has a bounded, build-gated full mode and an exception-safe recursion guard;
- Editor logging uses bounded O(1) insertion and revisioned snapshots;
- TypeRegistry has stable node addresses, freeze semantics, and inheritance-cycle validation;
- the current inspector undo cannot target a different selection or lose a failed command;
- zero-size resize has one backend-neutral suspend contract;
- non-uniform scale uses a correct normal transform;
- renderer failures participate in the same smoke and exit-status protocol as application failures.

Track B is a gate, not a new milestone. Full document transactions remain M10, full world identity/prefab persistence remains M11, and generic RHI/RenderGraph redesign remains M12.

## Existing Documents And Ownership

- Authoritative route: `docs/architecture/phase-2-roadmap.md`.
- Original M9 design baseline: `docs/superpowers/plans/2026-07-09-milestone-9-project-assetregistry-lite.md`.
- Completed M9.0 history: `docs/architecture/milestone-9-core-foundation-implementation-plan.md`.
- Ownership exceptions ledger: `docs/architecture/milestone-9-core-foundation-exceptions.md`.

Do not overwrite the original M9 plan or rewrite M9.0 closure evidence. This plan records only audit deltas and their proof.

## File Map

| Area | Files |
|---|---|
| Process status | `engine/Runtime/Application/Public/EngineLoop.h`, `engine/Runtime/Application/Private/EngineLoop.cpp`, `programs/AntEditor/src/AntEditorListener.h`, `programs/AntEditor/src/Main.cpp`, `programs/Sandbox/src/Main.cpp` |
| Strict JSON | `engine/Runtime/Core/Public/Serialization/Json.h`, `engine/Runtime/Core/Private/Serialization/Json.cpp`, `tests/Core/JsonTests.cpp` |
| Project/metadata | `engine/Runtime/Project/Private/ProjectDescriptor.cpp`, `engine/Runtime/Asset/Private/AssetMetadata.cpp`, `tests/Project/ProjectTests.cpp`, `tests/Asset/AssetRegistryTests.cpp` |
| Registry/load rollback | `engine/Runtime/Asset/Public/AssetRegistry.h`, `engine/Runtime/Asset/Private/AssetRegistry.cpp`, `engine/Runtime/Asset/Public/AssetManager.h`, `engine/Runtime/Asset/Private/AssetManager.cpp` |
| Asset-reference integration | `engine/Runtime/Asset/Private/AssetReference.cpp`, `engine/Runtime/Serialization/Private/AssetSerializer.cpp`, `engine/Runtime/Serialization/Private/SceneSerializer.cpp`, `engine/Editor/AntEditor/Private/EditorContext.cpp` |
| Transactional scene load | `engine/Runtime/Serialization/Public/SceneDocument.h`, `engine/Runtime/Serialization/Public/SceneSerializer.h`, `engine/Runtime/Serialization/Private/SceneSerializer.cpp`, `engine/Runtime/Scene/Public/World.h`, `engine/Runtime/Scene/Private/World.cpp` |
| Core/editor closure | `engine/Runtime/Core/Private/Memory/Memory.cpp`, `engine/Editor/AntEditor/Public/EditorLogBuffer.h`, `engine/Editor/AntEditor/Private/EditorLogBuffer.cpp`, `engine/Runtime/Reflection/Public/TypeRegistry.h`, `engine/Runtime/Reflection/Private/TypeRegistry.cpp`, `engine/Runtime/Reflection/Private/TypeInfo.cpp` |
| Undo/resize/normal | `engine/Editor/AntEditor/Public/EditorInspectorModel.h`, `engine/Editor/AntEditor/Private/EditorInspectorModel.cpp`, `engine/Runtime/Renderer/Public/FirstLightRenderer.h`, `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`, `engine/Runtime/RHI/Public/RHIFrame.h`, `engine/Shaders/Private/BasePass.ash` |
| Proof | `tests/Application`, `tests/Asset`, `tests/Core`, `tests/Editor`, `tests/Reflection`, `tests/Renderer`, `tests/RHI`, program `CMakeLists.txt` files, `docs/architecture/phase-2-roadmap.md` |

## Track A: M9 Pre-Merge Gate

### Task 0: Freeze The Two-Checkout Baseline

**Files:**
- Read: `docs/architecture/phase-2-roadmap.md`
- Read: `docs/superpowers/plans/2026-07-09-milestone-9-project-assetregistry-lite.md`
- Read: `docs/architecture/milestone-9-core-foundation-exceptions.md`

- [ ] **Step 1: Verify checkout identities**

Run from `G:\AntEngine`:

```powershell
git status --short --branch
git log -1 --oneline
git worktree list
git merge-base --is-ancestor master codex/m9-project-assetregistry-lite
```

Expected: `master` is still the ancestor of the M9 branch. Preserve the user-owned `2026-07-09-milestone-9-project-assetregistry-lite.md`; the roadmap edit and this new plan are review changes that must remain uncommitted on `master` until the M9 fast-forward is complete.

- [ ] **Step 2: Verify the M9 worktree is clean**

```powershell
git -C G:\AntEngine\.worktrees\m9-project-assetregistry-lite status --short --branch
git -C G:\AntEngine\.worktrees\m9-project-assetregistry-lite log -1 --oneline
```

Expected: branch `codex/m9-project-assetregistry-lite`, baseline `0c5e950`, no tracked or untracked changes.

- [ ] **Step 3: Reproduce the false-success defect**

```powershell
Push-Location 'G:\AntEngine\.worktrees\m9-project-assetregistry-lite'
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke --project '.\does-not-exist.antproject'
$LASTEXITCODE
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke --project '.\does-not-exist.antproject'
$LASTEXITCODE
Pop-Location
```

Expected before Task 1: both programs log a project error but print exit code `0`.

- [ ] **Step 4: Record the baseline in the task branch commit message, not in historical M9.0 evidence**

No file changes are required for this step.

### Task 1: Propagate Listener And Project Failures To Process Exit

**Files:**
- Modify: `engine/Runtime/Application/Public/EngineLoop.h`
- Modify: `engine/Runtime/Application/Private/EngineLoop.cpp`
- Modify: `programs/AntEditor/src/AntEditorListener.h`
- Modify: `programs/AntEditor/src/Main.cpp`
- Modify: `programs/Sandbox/src/Main.cpp`
- Test: `tests/Application/EngineLoopTests.cpp`
- Test: `programs/AntEditor/CMakeLists.txt`
- Test: `programs/Sandbox/CMakeLists.txt`

- [ ] **Step 1: Write listener failure tests**

Add a fake listener whose initialization and tick results can be selected:

```cpp
class StatusListener final : public Ant::Application::IEngineLoopListener
{
public:
    Ant::Status m_Init = Ant::Status::Success();
    Ant::Status m_Tick = Ant::Status::Success();
    int m_ExitCount = 0;

    Ant::Status OnInit(Ant::Application::EngineLoop&) override { return m_Init; }
    Ant::Status Tick(Ant::Application::EngineLoop&, double) override { return m_Tick; }
    void OnExit(Ant::Application::EngineLoop&) override { ++m_ExitCount; }
};
```

Add cases proving listener-init failure and listener-tick failure return different non-zero codes while `OnExit` runs exactly once after a successfully established loop.

- [ ] **Step 2: Run the focused test and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests
& 'G:\AntEngine\.worktrees\m9-project-assetregistry-lite\out\build\windows-vs2026\tests\Debug\AntApplicationTests.exe' '[Application][EngineLoop][Status]'
```

Expected: compilation fails because `OnInit` and `Tick` still return `void`.

- [ ] **Step 3: Add the explicit status contract**

Use these public shapes:

```cpp
enum class EngineExitCode : int
{
    Success = 0,
    ApplicationInitializationFailed = 10,
    ListenerInitializationFailed = 11,
    ListenerTickFailed = 12,
};

class IEngineLoopListener
{
public:
    virtual Ant::Status OnInit(EngineLoop&) { return Ant::Status::Success(); }
    virtual Ant::Status Tick(EngineLoop&, double) { return Ant::Status::Success(); }
    virtual void OnExit(EngineLoop&) {}
};
```

`RequestExit()` remains the normal-success path. Add a private `Fail(EngineExitCode, std::string)` helper that records the first failure, logs it once, requests exit, and never overwrites an earlier failure.

- [ ] **Step 4: Convert AntEditor and Sandbox startup to Status**

Return `Status::Failure(...)` directly from project-open, registry, asset-load, renderer-init, and other listener initialization failures. Remove program-specific `DidRenderInitializationFail` exit plumbing once all initialization failures travel through EngineLoop.

- [ ] **Step 5: Add process-level invalid-project tests**

Add CTest entries that run both programs with a nonexistent project. Set `WILL_FAIL TRUE` and require the project diagnostic. Keep the valid-project smoke tests separate and expected to return zero.

- [ ] **Step 6: Run focused and process-level tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'EngineLoop|InvalidProject' --output-on-failure
```

Expected: all focused tests pass; invalid project exits non-zero; normal frame-count exit remains zero.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Application programs/AntEditor programs/Sandbox tests/Application
git commit -m "fix: propagate engine loop failures"
```

### Task 2: Add One Strict Low-Level JSON Reader

**Files:**
- Create: `engine/Runtime/Core/Public/Serialization/Json.h`
- Create: `engine/Runtime/Core/Private/Serialization/Json.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `tests/Core/JsonTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write parser contract tests**

Cover objects, arrays, escaped strings, Unicode escape decoding to UTF-8, booleans, null, signed integers, finite doubles, duplicate keys, trailing tokens, depth limits, and integer overflow. Assert line, column, JSON path, and source name for failures.

```cpp
const Ant::Json::ParseResult result = Ant::Json::Parse(
    R"({"Name":"A\\\"B","Roots":[{"Path":"Content"}]})",
    "Sample.antproject");
REQUIRE(result.HasValue());
CHECK(result.GetValue().GetObject().at("Name").GetString() == "A\"B");
```

- [ ] **Step 2: Run the Core test target and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
```

Expected: compilation fails because `Ant::Json` does not exist.

- [ ] **Step 3: Implement the public value and error types**

Use a small recursive-descent reader with this API:

```cpp
namespace Ant::Json
{
    struct ParseError
    {
        std::string m_SourceName;
        std::string m_Path;
        std::string m_Message;
        std::size_t m_Line = 1;
        std::size_t m_Column = 1;
    };

    class Value;
    using ParseResult = Ant::Result<Value, ParseError>;

    [[nodiscard]] ParseResult Parse(
        std::string_view text,
        std::string sourceName = {},
        std::size_t maximumDepth = 64);
    [[nodiscard]] std::string Write(const Value& value, bool pretty = true);
}
```

Reject duplicate object keys and non-finite numbers. Do not add comments, JSON5 syntax, reflection binding, or a DOM allocator in this slice.

- [ ] **Step 4: Implement deterministic writing**

Preserve insertion order for arrays and use sorted object keys so load/write/load fixtures remain deterministic. Escape control characters, quotes, backslashes, and non-ASCII code points correctly.

- [ ] **Step 5: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' '[Core][Json]'
```

Expected: all JSON tests pass.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Core tests/Core tests/CMakeLists.txt
git commit -m "feat: add strict core json reader"
```

### Task 3: Replace Regex Project And Metadata Parsing

**Files:**
- Modify: `engine/Runtime/Project/Private/ProjectDescriptor.cpp`
- Modify: `engine/Runtime/Asset/Public/AssetMetadata.h`
- Modify: `engine/Runtime/Asset/Private/AssetMetadata.cpp`
- Test: `tests/Project/ProjectTests.cpp`
- Test: `tests/Asset/AssetRegistryTests.cpp`

- [ ] **Step 1: Add schema and lossless-roundtrip tests**

Project tests must reject missing, duplicate, wrong-typed, overflowed, and unsupported-version fields while tolerating unknown fields. Metadata tests must prove:

```cpp
const std::string saved = Ant::Asset::AssetMetadataSerializer::SaveToText(metadata);
const auto loaded = Ant::Asset::AssetMetadataSerializer::LoadFromText(saved, "roundtrip.antmeta");
REQUIRE(loaded.IsValid());
CHECK(loaded.m_Metadata.m_Dependencies == metadata.m_Dependencies);
CHECK(loaded.m_Metadata.m_Tags == metadata.m_Tags);
```

- [ ] **Step 2: Run Project and Asset tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntProjectTests AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntProjectTests.exe' '[Project]'
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Metadata]'
```

Expected: escaped/wrong-typed JSON and dependency roundtrip cases fail against the regex implementation.

- [ ] **Step 3: Decode ProjectDescriptor from `Ant::Json::Value`**

Parse first, validate into a local `ProjectDescriptor`, and publish it only after all fields pass. Each diagnostic must contain the source file and JSON path such as `$.ContentRoots[1].Path`.

- [ ] **Step 4: Decode and encode AssetMetadata without loss**

Write `FileVersion`, `Id`, `Type`, `Tags`, and every dependency `Id`/`Path`/`Type`. Use the common JSON writer so tag keys and values are escaped correctly.

- [ ] **Step 5: Add atomic metadata file save**

Add:

```cpp
[[nodiscard]] static Ant::Status SaveToFile(
    const std::filesystem::path& path,
    const AssetMetadata& metadata);
```

Write a sibling temporary file, close and validate it, then replace the target. On failure, remove the temporary file and leave the original intact.

- [ ] **Step 6: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntProjectTests AntAssetTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntProjectTests|AntAssetTests' --output-on-failure
```

Expected: both targets pass; `std::regex` and `std::stoi` are absent from ProjectDescriptor and AssetMetadata.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Project engine/Runtime/Asset tests/Project tests/Asset
git commit -m "fix: validate project and metadata json"
```

### Task 4: Make Registry Refresh Staged And Error-Aware

**Files:**
- Modify: `engine/Runtime/Asset/Public/AssetRegistry.h`
- Modify: `engine/Runtime/Asset/Private/AssetRegistry.cpp`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Test: `tests/Asset/AssetRegistryTests.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add no-partial-publish tests**

Seed a registry with the valid sample project, then rescan with a missing root and prove the old asset set remains queryable. Add a malformed sidecar case that publishes the recognized asset with a diagnostic. Use a regular file as a content root to trigger the deterministic `not_a_directory` iterator failure without relying on host permission settings.

- [ ] **Step 2: Run the registry tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Registry][Atomic]'
```

Expected: the old registry is cleared before the failing scan completes.

- [ ] **Step 3: Return an explicit scan result**

```cpp
struct AssetRegistryScanResult
{
    bool m_bPublished = false;
    std::vector<AssetDiagnostic> m_Diagnostics;
    [[nodiscard]] bool HasFatalErrors() const noexcept;
};
```

Build assets, indexes, and diagnostics in local staging containers. Publish with swaps only after all roots can be enumerated. Per-file metadata failures are recoverable diagnostics; an inaccessible root or iterator failure is fatal and preserves the previous snapshot.

- [ ] **Step 4: Use non-throwing filesystem traversal**

Construct and increment `recursive_directory_iterator` with `std::error_code` and `directory_options::skip_permission_denied`. Convert every error to a path-qualified diagnostic; never let `filesystem_error` escape the scan API.

- [ ] **Step 5: Surface the scan result in AntEditor**

`EditorContext::RescanProject` must leave the current browser snapshot and AssetManager bindings unchanged on fatal failure, return the diagnostics, and refresh the UI only after a published scan.

- [ ] **Step 6: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntEditorTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntAssetTests|AntEditorTests' --output-on-failure
```

Expected: fatal rescans preserve the previous snapshot; recoverable metadata errors are visible and deterministic.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Asset engine/Editor/AntEditor tests/Asset tests/Editor
git commit -m "fix: make asset registry refresh atomic"
```

### Task 5: Add Asset Load Transactions And Cycle Detection

**Files:**
- Modify: `engine/Runtime/Asset/Public/AssetManager.h`
- Modify: `engine/Runtime/Asset/Private/AssetManager.cpp`
- Modify: `engine/Runtime/Asset/Private/AssetImporter.cpp`
- Test: `tests/Asset/AssetManagerTests.cpp`

- [ ] **Step 1: Add rollback and cycle tests**

Cover a material whose texture dependency resolves to the wrong type, an importer that throws, and A -> B -> A dependency recursion. Capture `GetLoadedCount()`, existing handle reference counts through test accessors, and cache lookups before the call; all must match after failure.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Manager][Transaction]'
```

Expected: the wrong-type path leaves a dependency acquisition behind and cycle detection does not exist.

- [ ] **Step 3: Introduce one load context per top-level request**

```cpp
struct AssetLoadContext
{
    std::vector<AssetHandle> m_AcquiredHandles;
    std::vector<AssetPath> m_LoadStack;
};

[[nodiscard]] AssetLoadResult LoadData(
    const AssetData& data,
    AssetLoadContext& context);
```

Reject a path already present in `m_LoadStack` with the complete dependency chain in the diagnostic.

- [ ] **Step 4: Roll back every acquisition on failure**

Use an RAII transaction owned by the top-level `Load`. Each successful cache hit or new dependency acquisition is recorded. `Commit()` retains them only after the root asset is inserted and fully validated; otherwise destruction releases them in reverse order.

- [ ] **Step 5: Normalize importer exceptions**

Catch `std::exception` at the importer registry boundary and return `AssetImportResult` with asset path, type, and exception message. Do not catch access violations or use exceptions as normal policy.

- [ ] **Step 6: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Manager]'
```

Expected: rollback, cycle, cache-hit, release, missing, and wrong-type cases pass.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Asset tests/Asset
git commit -m "fix: make asset loads transactional"
```

### Task 6: Close Nullable And Scene Asset-Reference Round Trips

**Files:**
- Modify: `engine/Runtime/Asset/Private/AssetReference.cpp`
- Modify: `engine/Runtime/Serialization/Private/AssetSerializer.cpp`
- Modify: `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Test: `tests/Asset/AssetIdentityTests.cpp`
- Test: `tests/Serialization/SceneSerializationTests.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add optional-reference and editor-scene tests**

Prove all three forms:

```cpp
REQUIRE(Ant::Asset::AssetReference::Parse("None").HasValue());
CHECK_FALSE(Ant::Asset::AssetReference::Parse("None").GetValue().IsValid());
CHECK(Ant::Asset::AssetReference{}.ToSerializedString() == "None");
```

Also save and reopen an untextured material, an empty StaticMeshComponent, and a scene opened through `EditorContext`; the mesh/material persistent references and loaded handles must still identify the same registry assets after reopen.

- [ ] **Step 2: Run focused tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSerializationTests AntEditorTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntAssetTests|AntSerializationTests|AntEditorTests' --output-on-failure
```

Expected: optional references fail to parse and scene-document reconstruction loses reflected property records.

- [ ] **Step 3: Define one explicit null spelling**

`ToSerializedString()` returns `None` for an invalid reference. `Parse` accepts `None` and legacy empty text as a successful empty reference; writers always emit `None` so new files are unambiguous.

- [ ] **Step 4: Preserve the parsed scene document**

Do not rebuild `SceneDocument` from actor/component names after `LoadWorld`. Add a parse result that carries the validated source `SceneDocument`, including every `ScenePropertyRecord`, and store that exact document in the loaded Scene asset.

- [ ] **Step 5: Resolve handles without replacing identity**

Persistent `AssetReference` remains the serialized identity. `AssetHandle` is only the current loaded-cache binding. On load, resolve the reference into a handle; on release or registry reset, invalidate the handle without clearing the reference.

- [ ] **Step 6: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSerializationTests AntEditorTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntAssetTests|AntSerializationTests|AntEditorTests' --output-on-failure
```

Expected: empty and persistent references round-trip; Editor load -> save -> reopen preserves identity and draws through resolved handles.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Asset engine/Runtime/Serialization engine/Editor/AntEditor tests/Asset tests/Serialization tests/Editor
git commit -m "fix: preserve optional asset references"
```

### Task 7: Prove And Merge M9

**Files:**
- Review: `docs/architecture/phase-2-roadmap.md`
- Review: `docs/architecture/milestone-9-core-foundation-exceptions.md`

- [ ] **Step 1: Configure and build the complete M9 worktree**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: exit code 0 and all required test/program targets built.

- [ ] **Step 2: Run complete CTest**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: 100% pass and zero failed tests.

- [ ] **Step 3: Run valid and invalid process proof**

```powershell
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --project 'tests\Fixtures\SampleProject\Sample.antproject'
if ($LASTEXITCODE -ne 0) { throw 'valid editor project smoke failed' }
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --project 'tests\Fixtures\SampleProject\Sample.antproject'
if ($LASTEXITCODE -ne 0) { throw 'valid sandbox project smoke failed' }
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke --project '.\does-not-exist.antproject'
if ($LASTEXITCODE -eq 0) { throw 'invalid editor project returned success' }
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke --project '.\does-not-exist.antproject'
if ($LASTEXITCODE -eq 0) { throw 'invalid sandbox project returned success' }
```

- [ ] **Step 4: Check ownership boundaries and diff quality**

```powershell
$PublicHeaderRoots = Get-ChildItem 'engine/Runtime' -Directory |
    ForEach-Object { Join-Path $_.FullName 'Public' } |
    Where-Object { Test-Path -LiteralPath $_ }
$PublicHeaderRoots += (Resolve-Path 'engine/Editor/AntEditor/Public').Path
$OwnershipHits = & rg -n 'std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared' $PublicHeaderRoots
if ($LASTEXITCODE -gt 1) { throw 'ownership grep failed to execute' }
if ($LASTEXITCODE -eq 0) { $OwnershipHits; throw 'undocumented public ownership hit' }
git diff --check
git status --short --branch
```

Expected: no undocumented public ownership hit, no whitespace error, clean feature worktree.

- [ ] **Step 5: Verify fast-forward ancestry and merge**

Run from `G:\AntEngine`. Keep the user-owned 2026-07-09 plan in place, but temporarily stash only this new plan and the roadmap edit so the fast-forward starts from a clean tracked state:

```powershell
git stash push -u -m 'phase2-docs-before-m9-fast-forward' -- `
    docs/architecture/phase-2-roadmap.md `
    docs/superpowers/plans/2026-07-10-m9-audit-hardening-and-foundation-closure.md
git merge-base --is-ancestor master codex/m9-project-assetregistry-lite
if ($LASTEXITCODE -ne 0) { throw 'master is no longer the M9 branch ancestor' }
git merge --ff-only codex/m9-project-assetregistry-lite
git stash pop
```

Expected: fast-forward succeeds, the roadmap/new-plan review changes are restored, and the user-owned 2026-07-09 plan was never included in the stash or merge.

## Track B: Post-M9 Foundation Closure

### Task 8: Make Scene Loading No-Abort And All-Or-Nothing

This task hardens only the currently supported M8 scene schema and its existing `LoadWorld` API. It does not add stable authored ids, attachment persistence, version migration, unknown-type preservation, or Prefab behavior; those remain M11.

**Files:**
- Modify: `engine/Runtime/Serialization/Public/SceneDocument.h`
- Modify: `engine/Runtime/Serialization/Public/SerializationResult.h`
- Modify: `engine/Runtime/Serialization/Public/SceneSerializer.h`
- Modify: `engine/Runtime/Serialization/Private/SceneSerializer.cpp`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Private/World.cpp`
- Test: `tests/Serialization/SceneSerializationTests.cpp`
- Test: `tests/Scene/SceneLifecycleTests.cpp`

- [ ] **Step 1: Add hostile-input and rollback tests**

Cover leading blank lines, empty input, duplicate actor/component ids, invalid actor/component headers, negative/NaN/Inf camera and light fields, unsupported versions, unresolved required references, and a setter failure. Seed the destination World first and assert actor count, handles, labels, transforms, and properties are unchanged after every failure.

- [ ] **Step 2: Run focused tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSerializationTests AntSceneTests
& '.\out\build\windows-vs2026\tests\Debug\AntSerializationTests.exe' '[Serialization][Scene][Transactional]'
```

Expected: bad data either mutates the destination or reaches a checked setter.

- [ ] **Step 3: Split parse, validate, instantiate, and publish**

Add these explicit phases:

```cpp
[[nodiscard]] static SceneDocumentLoadResult ParseDocument(
    std::string_view text,
    const Ant::Reflection::TypeRegistry& registry,
    std::string sourceName = {});

[[nodiscard]] static SceneLoadResult InstantiateDocument(
    const SceneDocument& document,
    Ant::Scene::World& stagingWorld,
    const Ant::Reflection::TypeRegistry& registry);
```

Parsing never receives a World. Validation checks domain ranges and type construction before any setter runs.

- [ ] **Step 4: Add a World replacement primitive**

Build the new level in a staging World. Add a narrowly scoped `World::ReplaceContents(World&&)` that rebinds the moved Level and Actor world pointers before publishing. The old level remains live until staging succeeds, then shuts down exactly once after the swap.

- [ ] **Step 5: Replace checked external-data validation with diagnostics**

Camera/light setters may retain checks for trusted internal calls, but SceneSerializer must validate finite values and documented ranges first and return property-qualified diagnostics instead of invoking a fatal check.

- [ ] **Step 6: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSerializationTests AntSceneTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntSerializationTests|AntSceneTests' --output-on-failure
```

Expected: every failed load preserves the destination World and emits diagnostics; a valid load replaces it once.

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Serialization engine/Runtime/Scene tests/Serialization tests/Scene
git commit -m "fix: make scene loading transactional"
```

### Task 9: Bound And Gate Full Memory Tracking

**Files:**
- Modify: `CMakeLists.txt`
- Modify: `CMakePresets.json`
- Modify: `cmake/AntCompilerOptions.cmake`
- Modify: `engine/Runtime/Core/Public/Memory/MemoryTracker.h`
- Modify: `engine/Runtime/Core/Private/Memory/Memory.cpp`
- Test: `tests/Core/MemoryTests.cpp`

- [ ] **Step 1: Add tracker-mode and metadata-bound tests**

Add tests for full mode, counters-only mode, recursion-guard restoration after an injected allocation failure, and a long allocate/free loop whose retained metadata never exceeds the configured tombstone limit.

- [ ] **Step 2: Run the tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' '[Core][Memory][Mode]'
```

- [ ] **Step 3: Add an explicit build gate**

Define `ANT_MEMORY_TRACKING_MODE` as `0=off`, `1=counters`, `2=full`. Default Debug to full and non-Debug to counters. Keep public allocation APIs identical in every mode.

- [ ] **Step 4: Make recursion state RAII**

```cpp
class TrackerRecursionGuard final
{
public:
    explicit TrackerRecursionGuard(bool& flag) noexcept : m_Flag(flag), m_Previous(flag) { m_Flag = true; }
    ~TrackerRecursionGuard() { m_Flag = m_Previous; }
private:
    bool& m_Flag;
    bool m_Previous;
};
```

No return or exception path may leave tracking disabled.

- [ ] **Step 5: Bound freed-pointer diagnostics**

Erase live allocation records on successful free. Preserve double-free diagnostics in a fixed-capacity tombstone ring plus lookup set; evict oldest entries deterministically. Full-mode metadata growth is bounded by live allocations plus the tombstone capacity.

- [ ] **Step 6: Add and run a minimal non-Debug proof preset**

Add `windows-vs2026-relwithdebinfo` configure/build/test presets that reuse the Visual Studio multi-config build tree. Set the build and test preset `configuration` fields to `RelWithDebInfo`; do not use `CMAKE_BUILD_TYPE` to select a Visual Studio configuration. Compile that configuration with `ANT_MEMORY_TRACKING_MODE=1`. This is the minimum proof needed for the M9.0 release-mode promise; CI automation, ASan, and the wider configuration matrix remain independent candidates.

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' '[Core][Memory]'
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026-relwithdebinfo
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-relwithdebinfo --target AntCoreTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-relwithdebinfo -R AntCoreTests --output-on-failure
```

Expected: Debug runs full tracker diagnostics; RelWithDebInfo runs counters-only behavior and does not allocate full tracker metadata.

- [ ] **Step 7: Commit**

```powershell
git add CMakeLists.txt CMakePresets.json cmake engine/Runtime/Core tests/Core
git commit -m "fix: bound memory tracking overhead"
```

### Task 10: Make Editor Log Storage O(1) And Revisioned

**Files:**
- Modify: `engine/Editor/AntEditor/Public/EditorLogBuffer.h`
- Modify: `engine/Editor/AntEditor/Private/EditorLogBuffer.cpp`
- Modify: `engine/Editor/AntEditor/Private/ImGui/LogConsolePanel.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add ring and snapshot tests**

Prove insertion at capacity preserves sequence order, increments dropped count, and does not move/copy existing records. Instrument record copy/move counts: one append may allocate one immutable record but may not relocate older records. Prove identical `(data revision, filter revision)` returns the same snapshot pointer with zero new filter builds and zero deep copies; a new record or filter revision invalidates it exactly once.

- [ ] **Step 2: Run focused tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' '[Editor][Log][Snapshot]'
```

- [ ] **Step 3: Replace erase-at-begin storage**

Use fixed-capacity circular slots with head/count indices. Cache category counts as records enter and leave so `GetCategories()` does not scan all messages.

- [ ] **Step 4: Add one revisioned snapshot API**

```cpp
struct EditorLogSnapshot
{
    std::uint64_t m_DataRevision = 0;
    std::uint64_t m_FilterRevision = 0;
    std::vector<Ant::SharedPtr<const EditorLogRecord>> m_VisibleRecords;
    std::vector<std::string> m_Categories;
};

[[nodiscard]] Ant::SharedPtr<const EditorLogSnapshot> BuildSnapshot(
    const EditorLogFilter& filter,
    std::uint64_t filterRevision) const;
```

Store immutable shared records in the circular slots so a snapshot remains valid after the producer overwrites a slot. Cache the immutable snapshot by `(data revision, filter revision)` and return the same shared snapshot on an unchanged UI frame. ImGui clipping operates on shared records instead of deep-copied strings and fields.

- [ ] **Step 5: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' '[Editor][Log]'
```

Expected: ring, filters, structured fields, categories, snapshot pointer reuse, zero unchanged-frame filter rebuilds, and snapshot invalidation pass.

- [ ] **Step 6: Commit**

```powershell
git add engine/Editor/AntEditor tests/Editor
git commit -m "perf: make editor log snapshots incremental"
```

### Task 11: Stabilize And Freeze TypeRegistry

**Files:**
- Modify: `engine/Runtime/Reflection/Public/TypeRegistry.h`
- Modify: `engine/Runtime/Reflection/Private/TypeRegistry.cpp`
- Modify: `engine/Runtime/Reflection/Private/TypeInfo.cpp`
- Modify: `engine/Runtime/Script/Public/ScriptContext.h`
- Modify: `engine/Editor/AntEditor/Public/EditorInspectorModel.h`
- Modify: `engine/Editor/AntEditor/Private/EditorInspectorModel.cpp`
- Modify: `engine/Editor/AntEditor/Public/EditorContext.h`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Modify: `programs/AntEditor/src/AntEditorListener.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Test: `tests/Reflection/ReflectionCoreTests.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add pointer-stability, freeze, and cycle tests**

Cache a `const TypeInfo*`, register hundreds of additional types, and require the pointer to stay valid. Reject registration after `Freeze()`, self-inheritance, and A -> B -> A inheritance. Prove Editor and Script receive the same composed registry rather than rebuilding private copies.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntReflectionTests AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntReflectionTests.exe' '[Reflection][Registry][Lifetime]'
```

- [ ] **Step 3: Store stable pointees and indexes**

Use owning pointers so vector growth cannot move TypeInfo nodes:

```cpp
std::vector<Ant::UniquePtr<TypeInfo>> m_Types;
std::map<std::string, const TypeInfo*> m_ByName;
std::map<std::uintptr_t, const TypeInfo*> m_ByRuntimeId;
bool m_bFrozen = false;
```

Expose iteration as a span/vector of `const TypeInfo*`; never expose the owning container.

- [ ] **Step 4: Validate inheritance before freeze**

Every base id must resolve, and a depth-first color walk must reject cycles with the complete type-name chain. Recursive property/function lookup retains a visited guard even after registration validation.

- [ ] **Step 5: Compose one registry at the application boundary**

Each process owns exactly one registry in its long-lived composition object: `EditorContext` for AntEditor and the Sandbox listener for AntSandbox. Register Core/Asset/Scene/Script types, call `Freeze()` after module registration, and only then construct or bind Inspector, Serialization, and Script consumers. `EditorInspectorModel` and `ScriptContext` receive a non-owning registry reference whose owner outlives them. Remove `BuildInspectorRegistry()` per-operation reconstruction and do not replace it with a global singleton.

- [ ] **Step 6: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntReflectionTests AntEditorTests AntScriptTests AntSerializationTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntReflectionTests|AntEditorTests|AntScriptTests|AntSerializationTests' --output-on-failure
```

- [ ] **Step 7: Commit**

```powershell
git add engine/Runtime/Reflection engine/Runtime/Script engine/Editor/AntEditor programs tests/Reflection tests/Editor tests/Script tests/Serialization
git commit -m "fix: stabilize reflection registry lifetime"
```

### Task 12: Bind Existing Inspector Undo To Original Objects

This task repairs the already exposed single-model property undo stack. It does not introduce EditorDocument, dirty state, structural transactions, command routing, grouping, or save prompts; those remain M10.

**Files:**
- Modify: `engine/Editor/AntEditor/Public/EditorInspectorModel.h`
- Modify: `engine/Editor/AntEditor/Private/EditorInspectorModel.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add wrong-selection and failed-command tests**

Edit Actor A, select Actor B with the same property path, and undo; only A may change. Destroy A and reuse its slot, then undo; the new generation must not change and the command must remain on the undo stack. Repeat for two same-type components.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' '[Editor][Inspector][UndoIdentity]'
```

- [ ] **Step 3: Store stable targets in each command**

```cpp
struct PropertyEditCommand
{
    Ant::Scene::ActorHandle m_ActorHandle;
    Ant::Scene::ComponentHandle m_ComponentHandle;
    std::string m_PropertyPath;
    Ant::Reflection::PropertyValue m_OldValue;
    Ant::Reflection::PropertyValue m_NewValue;
};
```

Resolve the stored handles directly. Do not accept `EditorSelection` in the private apply function.

- [ ] **Step 4: Move commands only after success**

Peek the source stack, attempt the mutation, and pop/push only after the property setter succeeds. A stale or incompatible command returns false with both stacks unchanged.

- [ ] **Step 5: Run tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' '[Editor][Inspector]'
```

- [ ] **Step 6: Commit**

```powershell
git add engine/Editor/AntEditor tests/Editor
git commit -m "fix: bind inspector undo to stable targets"
```

### Task 13: Unify Zero-Extent Resize

**Files:**
- Modify: `engine/Runtime/RHI/Public/RHISwapChain.h`
- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12SwapChain.cpp`
- Modify: `programs/AntEditor/src/AntEditorListener.h`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Test: `tests/RHI/NullRHITests.cpp`
- Create: `tests/Renderer/FirstLightRendererTests.cpp`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Add behavior and backend-conformance tests**

Use a fake swap chain to minimize to `0x0`, tick several frames, restore to `1280x720`, and require no backend resize/present during suspension and exactly one non-zero resize on restore. Replace the resize source-body assertions in `FirstLightRendererLifetimeTests.cpp` with this behavior seam. Add `--smoke-resize` process tests for both NullRHI and D3D12.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntNullRHITests AntRendererTests AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'Resize|AntNullRHITests|AntRendererTests' --output-on-failure
```

- [ ] **Step 3: Define suspension above the backend**

`0x0` means the render surface is suspended. FirstLightRenderer records the pending extent, skips graph execution and present while suspended, and calls `IRHISwapChain::Resize` only with non-zero dimensions. A suspended tick is successful and does not increment presented-frame counters.

- [ ] **Step 4: Make backend preconditions identical**

Document `IRHISwapChain::Resize` as non-zero-only. Remove D3D12's silent `max(1, extent)` correction; both NullRHI and D3D12 reject direct zero-size backend calls in checked builds. The renderer contract prevents programs from reaching that rejection during normal minimize/restore.

- [ ] **Step 5: Run unit and real-backend proof**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntNullRHITests AntD3D12RHITests AntRendererTests AntEditor AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'Resize|AntNullRHITests|AntD3D12RHITests|AntRendererTests' --output-on-failure
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-resize --rhi=d3d12
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-resize --rhi=null
```

Expected: direct backend zero-size tests agree, minimize/restore never forwards zero, and D3D12 resumes presentation after one restore resize.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/RHI engine/Runtime/Renderer programs tests/RHI tests/Renderer tests/CMakeLists.txt
git commit -m "fix: unify zero-extent resize behavior"
```

### Task 14: Correct Normal Transforms And Capture Visual Proof

This is a narrow correctness repair for the currently shipped BasePass. It does not implement M13 shader artifacts, material binding, PBR, or vertex factories.

**Files:**
- Modify: `engine/Runtime/RHI/Public/RHIFrame.h`
- Modify: `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshUniformUpload.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshUniformUpload.cpp`
- Modify: `engine/Shaders/Private/BasePass.ash`
- Modify: `programs/Sandbox/src/SandboxRunMode.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Test: `tests/Renderer/BasePassProcessorTests.cpp`
- Test: `tests/RHI/D3D12MeshUniformUploadTests.cpp`

- [ ] **Step 1: Add inverse-transpose and singular-scale tests**

For world scale `(2, 1, 0.5)`, require the uploaded normal matrix to equal inverse-transpose and to produce a unit normal orthogonal to transformed tangents. Define determinant magnitude below `1e-8` as singular: use an orthonormalized rotation-only fallback and emit one warning per transform revision rather than uploading NaN/Inf.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests AntRendererTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'D3D12MeshUniformUpload|BasePassProcessor' --output-on-failure
```

- [ ] **Step 3: Upload a dedicated normal matrix**

Add `m_NormalToWorld[16]` to `MeshPrimitiveUniformData` and its D3D12 constant layout. Compute it on the CPU only when transform revision changes. Update HLSL:

```hlsl
row_major float4x4 NormalToWorld;
output.Normal = normalize(mul(float4(input.Normal, 0.0f), NormalToWorld).xyz);
```

- [ ] **Step 4: Add deterministic D3D12 visual proof**

Add `AntSandbox --smoke-normal-proof --capture=<path>`. Render a fixed non-uniformly scaled mesh and directional light, read back the final texture through the existing D3D12 readback path, and write:

```text
out/validation/foundation-closure/nonuniform-normal.ppm
out/validation/foundation-closure/nonuniform-normal-metrics.txt
```

The metrics file records sampled pixel coordinates, expected linear-light values, actual values, and tolerance `0.02`. The smoke fails if any channel exceeds tolerance; the PPM remains a human-review artifact rather than the sole pass condition.

- [ ] **Step 5: Run unit and visual proof**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests AntRendererTests AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntD3D12RHITests|AntRendererTests' --output-on-failure
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-normal-proof --rhi=d3d12 --capture='out\validation\foundation-closure\nonuniform-normal.ppm'
```

Expected: tests and pixel probes pass, both output files exist, and no normal contains NaN/Inf.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/RHI engine/Runtime/Renderer engine/Shaders programs/Sandbox tests/RHI tests/Renderer
git commit -m "fix: transform normals correctly"
```

### Task 15: Make Smoke Evidence Represent Real Frame Success

**Files:**
- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `programs/AntEditor/src/AntEditorListener.h`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Test: `tests/Renderer/FirstLightRendererTests.cpp`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`
- Test: `tests/Application/EngineLoopTests.cpp`

- [ ] **Step 1: Add injected frame-failure tests**

Inject SyncWorld, viewport allocation, graph execution, and submit failures. Each must propagate to listener Tick, EngineLoop, and the program exit code. A successful smoke must report at least one completed frame and the expected draw/graph counters.

- [ ] **Step 2: Run tests and confirm RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntApplicationTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntRendererTests|AntApplicationTests' --output-on-failure
```

- [ ] **Step 3: Return structured frame results**

```cpp
struct RenderFrameResult
{
    Ant::Status m_Status = Ant::Status::Success();
    std::uint64_t m_FrameNumber = 0;
    std::uint32_t m_SubmittedDraws = 0;
    std::uint32_t m_ExecutedPasses = 0;
    bool m_bPresented = false;
};

[[nodiscard]] RenderFrameResult RenderFrame();
```

The listener returns failure when `m_Status` fails. A suspended zero-extent frame is a successful non-presented frame, not a renderer failure.

- [ ] **Step 4: Replace log-token smoke with one result record**

Emit exactly one final structured record after shutdown:

```text
SmokeResult program=AntEditor success=true frames=3 presented=3 draws=6 passes=6
```

Remove the deliberate `[Error] Log color demo` from normal startup. Add a D3D12 validation lane whose run mode requires the debug layer and InfoQueue instead of silently retrying without validation. CTest must fail on unexpected `[Fatal]`, `[Error]`, D3D12 error/corruption messages, validation-layer unavailability in that required lane, or `SmokeResult ... success=false`. Replace source-body frame/status assertions touched by this task with fake-renderer behavior tests; the repo-wide remainder stays a separate candidate.

- [ ] **Step 5: Run the complete Foundation Closure gate**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=d3d12 --rhi-validation=required
if ($LASTEXITCODE -ne 0) { throw 'required D3D12 validation smoke failed' }
git diff --check
```

Expected: full build succeeds, 100% tests pass, and both Editor/Sandbox D3D12 and NullRHI smokes produce successful result records without unexpected errors.

- [ ] **Step 6: Commit**

```powershell
git add engine/Runtime/Renderer engine/Runtime/Application programs tests/Renderer tests/Application
git commit -m "test: make smoke results authoritative"
```

## Completion Gates

### Track A Done When

- Invalid project input returns non-zero in AntEditor and Sandbox.
- Project and metadata JSON are strict, path-diagnostic, and exception-safe.
- Metadata dependencies/tags survive load-save-load.
- Fatal rescans preserve the prior registry snapshot.
- Failed dependency loads restore cache and reference-count state.
- Empty and persistent asset references round-trip.
- The M9 worktree passes full build, CTest, Editor smoke, Sandbox smoke, ownership grep, and `git diff --check`.

### Track B Done When

- Failed scene loads do not abort and do not mutate the destination World.
- Full memory tracking is build-gated, exception-safe, metadata-bounded, and separately proven in Debug/full plus RelWithDebInfo/counters-only configurations.
- Editor log insertion is O(1) and UI filtering is revision-driven.
- TypeRegistry addresses stay stable, invalid inheritance is rejected, and consumers share one frozen registry.
- Existing inspector undo targets the original actor/component and preserves failed commands.
- Minimize/restore is consistent across NullRHI and D3D12.
- Non-uniformly scaled meshes use a correct normal transform.
- Real frame failures produce non-zero program exits and failed smoke results.
- Full Debug build/CTest plus Editor/Sandbox D3D12 and NullRHI smoke pass.

## Explicit Deferrals

- M10 owns the complete EditorDocument/TransactionStack system, dirty state, structural snapshots, command routing, and save prompts.
- M11 owns stable actor/component identity, hierarchy/reference persistence, atomic file save, version migration, and Prefab-lite.
- M12 owns generic RHI command recording, graph handle epochs, descriptor paging, shared RenderResources, queued uploads, and D3D12RHI/ImGui separation.
- M13 owns build-time shader artifacts, parameter-layout hashes, PSO keying, and PBR-lite.
- M14 owns RendererScene proxies, dirty-update scaling, visibility, and frozen performance budgets.
- M16 owns hermetic Cook/Stage and a runtime that operates outside the source checkout.

## Independent Foundation Candidates Not Scheduled By This Plan

These candidates benefit the engine but are not required to complete Track A or Track B. Review them separately before assigning milestone ownership:

1. **P1 - True headless application mode:** `--headless --rhi=null --max-frames=N` creates no HWND, requires no interactive desktop, executes exactly N bounded ticks, and returns the shared EngineLoop status code.
2. **P1 - Automated quality matrix:** CI automates the already required clean Debug, RelWithDebInfo memory, and D3D12 validation proofs, then adds MSVC ASan where supported, a wider Release matrix, retained logs, and deterministic failure artifacts.
3. **P1 - Repo-wide behavioral-test migration:** replace remaining runtime-behavior source-string tests with fake Application/RHI/DebugUI seams. Tasks 13 and 15 already replace the resize/frame/status assertions they touch; source guards remain valid only for architectural dependency rules.
4. **P1 - Incremental-build dependency repair:** remove or strictly scope the global header `OBJECT_DEPENDS` fallback. Changing a Math test header must not rebuild Sandbox, Editor, RHI, or unrelated Runtime objects; the proof records the rebuilt object set.
5. **P2 - Math/Geometry scope governance:** publish an ownership table and dependency gate, keep basic numeric/primitives in Core and advanced algorithms in GeometryCore, and stop new UE-parity ports until a real Runtime/Renderer/Editor consumer and benchmark exist.

These are candidates, not hidden acceptance requirements for M9 or the Foundation Closure.

## Self-Review Checklist

- [ ] Every confirmed audit defect appears in one task or one explicit deferral.
- [ ] Track A contains no M10/M11/M12 feature expansion.
- [ ] Track B contains no full editor transaction, prefab, RHI 2.0, or cook implementation.
- [ ] Every code task starts with a failing behavioral test and ends with focused verification plus a commit.
- [ ] Valid and invalid process-level smokes are both represented.
- [ ] The original M9 plan and historical M9.0 closure evidence remain untouched.
- [ ] No unresolved placeholder marker, vague acceptance rule, or ambiguous branch instruction remains.
