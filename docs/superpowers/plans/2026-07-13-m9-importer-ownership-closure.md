# M9 Importer Ownership Closure Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Prevent importer callbacks, synchronous callbacks, and payload destructors from reentering `AssetManager` ownership through public `Load`, `Release`, and `Reset`; make manager ownership state non-transferable; and close the generated-scene persistence coverage gap.

**Architecture:** Treat an importer as a pure payload parser and `AssetManager` as a non-copyable, non-movable ownership authority. `AssetManager` marks the dynamic extent of `AssetImporter::Import` and every ownership mutation, including root loads, transaction rollback, public release, dependency release, reset, and payload destruction. Public ownership-changing calls fail during either interval, while Manager-owned dependency resolution continues through private `LoadReference` and rollback uses private `ReleaseInternal`. Tests cover importer callbacks, synchronous failure-log reentry, destructor reentry, preloaded and newly loaded dependencies, returned failures and exceptions, direct release/reset attempts, then exercise the editor demo scene through save, rename, rescan, and reopen.

**Tech Stack:** C++20, AntEngine Asset runtime, Catch2, CMake/CTest, PowerShell.

---

### Task 1: Reproduce Importer Ownership Reentry

**Files:**
- Modify: `tests/Asset/AssetManagerTests.cpp`

- [x] **Step 1: Add a failing ownership matrix**

Add a Catch2 test that runs `preloaded/new dependency x returned failure/exception`. Each importer attempts `manager.Load(dependencyPath)` and, when that succeeds, `manager.Release(handle)`. Assert that importer-side `Load` is rejected, importer-side `Release` cannot consume ownership, and the baseline loaded count, cache lookup, handle validity, and reference count are unchanged after the root load fails. Add a direct `Reset` attempt that returns a valid payload and prove it is rejected without clearing the live cache.

- [x] **Step 2: Add a direct Release regression**

Preload a dependency, capture its handle in an importer callback, call `manager.Release(preloadedHandle)`, and return failure. Assert `Release` returns false and the preloaded acquisition remains live at the original reference count.

- [x] **Step 3: Build and verify RED**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Manager][Transaction][Ownership]'
```

Expected: the new reentry cases fail because current public `Load` and `Release` succeed inside importer execution and rollback releases the same acquisition twice.

### Task 2: Enforce the Pure Importer Boundary

**Files:**
- Modify: `engine/Runtime/Asset/Public/AssetManager.h`
- Modify: `engine/Runtime/Asset/Private/AssetManager.cpp`
- Test: `tests/Asset/AssetManagerTests.cpp`

- [x] **Step 1: Add importer execution state**

Add a private `bool m_bImporterExecutionActive = false;` member and an RAII guard in `AssetManager.cpp` that sets it for exactly the call to `m_Importer->Import(data)` and restores the previous value on every return or exception path.

- [x] **Step 2: Reject public ownership changes during import**

At the start of both public `Load` overloads, return an invalid `AssetLoadResult` with a stable diagnostic when importer execution is active. At the start of public `Release`, return `false`; at the start of `Reset`, record the violation and leave the current registry, importer, cache, and handles unchanged. Keep private `LoadReference` available after import returns so material texture dependencies still load normally.

- [x] **Step 3: Build and verify GREEN**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Manager][Transaction][Ownership]'
```

Expected: all ownership tests pass and existing material dependency tests remain green.

### Task 3: Cover Generated Scene Persistence

**Files:**
- Modify: `tests/Editor/EditorCoreTests.cpp`

- [x] **Step 1: Add the generated-scene end-to-end test**

Open a temporary copy of `SampleProject`, call `BuildAntEditorDemoScene`, adopt its acquisitions, serialize the resulting world into `Startup.antscene`, rename `Triangle.antmesh` and its metadata, rescan, and reopen the saved scene through `EditorContext::LoadSceneAsset`.

- [x] **Step 2: Verify persistent identity after rename**

Assert every reopened static-mesh component retains persistent mesh/material IDs, has valid loaded handles, and resolves the mesh handle to `asset://Game/Meshes/RenamedTriangle.antmesh`.

- [x] **Step 3: Run the editor tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' '[Editor][Asset][Scene][M9]'
```

Expected: generated scene save, rename, rescan, and reopen pass end to end.

### Task 4: Seal the Full Ownership Mutation Lifetime

**Files:**
- Modify: `engine/Runtime/Asset/Public/AssetManager.h`
- Modify: `engine/Runtime/Asset/Private/AssetManager.cpp`
- Test: `tests/Asset/AssetManagerTests.cpp`

- [x] **Step 1: Reproduce synchronous callback reentry**

Install a real synchronous `ILogSink`, trigger an importer failure, and call both public `Load` overloads, `Release`, and `Reset` from the failure-log callback. Assert all calls are rejected and the preloaded handle, cache entry, loaded count, and reference count remain unchanged.

- [x] **Step 2: Guard every ownership mutation interval**

Add an `OwnershipMutationGuard` around both public `Load` overloads, public `Release`, and `Reset`. Reject public `Load`, `Release`, and `Reset` while that guard is active, while preserving the importer-specific violation flag by checking importer execution first. Construct the guard before the root transaction so it remains active through rollback and every payload destructor.

- [x] **Step 3: Separate public release from internal rollback**

Add private `ReleaseInternal` and use it from `AssetLoadTransaction`, public `Release` after acquiring the mutation guard, and recursive dependency release. This keeps Manager-owned rollback functional without reopening public reentry while `HandleTable::Remove` is destroying a payload.

- [x] **Step 4: Cover destructor reentry**

Import a derived `StaticMeshAsset` whose destructor calls both public `Load` overloads, `Release`, and `Reset`. Trigger that destructor from wrong-type transaction rollback, ordinary public release, and reset. Assert all reentrant calls are rejected, handle-table counts and cache keys remain coherent, and the same manager can subsequently load and release assets normally.

- [x] **Step 5: Make ownership state non-transferable**

Delete copy construction, copy assignment, move construction, and move assignment on `AssetManager`. Add `std::is_*` static assertions so later member changes cannot silently reopen whole-manager ownership transfer.

- [x] **Step 6: Run focused ownership verification**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe' '[Asset][Manager][Transaction][Ownership]'
```

Expected: importer, synchronous-log, and destructor reentry cases pass; all manager type-trait assertions compile; and existing material dependency rollback remains green.

### Task 5: Verify and Commit

**Files:**
- Verify only: all files changed above

- [x] **Step 1: Run the corrected focused process tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R 'AntApplicationTests|InvalidProject' --output-on-failure
```

Expected: `AntApplicationTests`, `AntEditorInvalidProject`, and `AntSandboxInvalidProject` all run and pass.

- [x] **Step 2: Run the full gate**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: build succeeds and all 34 configured CTest entries pass.

- [x] **Step 3: Run runtime smoke and hygiene checks**

Run AntEditor and AntSandbox D3D12 project smoke, `git diff --check`, public ownership grep, and an independent code review. Confirm the feature worktree is clean after commit and leave `master` unmerged.

- [x] **Step 4: Commit**

```powershell
git add -- engine/Runtime/Asset/Public/AssetManager.h engine/Runtime/Asset/Private/AssetManager.cpp tests/Asset/AssetManagerTests.cpp tests/Editor/EditorCoreTests.cpp docs/superpowers/plans/2026-07-13-m9-importer-ownership-closure.md
git commit -m "fix: seal m9 importer ownership boundary"
```
