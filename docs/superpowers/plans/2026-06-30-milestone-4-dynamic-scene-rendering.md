# Milestone 4 Dynamic Scene Rendering Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a live renderer scene so actor transform, mesh asset, camera, and removal changes reach rendering after the initial scene build.

**Architecture:** Add generic Scene revisions, sync them into renderer-owned `RenderPrimitive` records, then draw through explicit view/primitive uniform data, `MeshBatch`, and `BasePassProcessor`. Keep D3D12 row-vector math and initially adapt the uniform data to the existing simple mesh pipeline.

**Tech Stack:** C++20, Catch2, CMake `windows-vs2026`, D3D12 backend, `G:\cmake-4.3.2-windows-x86_64\bin`.

---

### Task 1: Scene Revisions

**Files:**
- Modify: `engine/Runtime/Scene/Public/SceneComponent.h`
- Modify: `engine/Runtime/Scene/Private/SceneComponent.cpp`
- Modify: `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- Modify: `engine/Runtime/Scene/Private/StaticMeshComponent.cpp`
- Modify: `tests/Scene/SceneLifecycleTests.cpp`

- [x] **Step 1: Write failing Scene revision tests**

Add tests proving `GetTransformRevision()` starts at zero, transform setters advance it on meaningful changes, attach/detach advance it when hierarchy state changes, and `GetStaticMeshRevision()` advances only when asset identity changes.

- [x] **Step 2: Run red test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSceneTests
& 'G:\AntEngine\.worktrees\milestone-4-dynamic-scene-rendering\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe' "[Scene]"
```

Expected: compile failure or test failure because revision accessors do not exist.

- [x] **Step 3: Implement minimal revisions**

Add `std::uint64_t m_TransformRevision = 0`, `GetTransformRevision()`, and an internal `AdvanceTransformRevision()`. Add `std::uint64_t m_StaticMeshRevision = 0` and `GetStaticMeshRevision()`. Increment only when stored values or hierarchy state actually change.

- [x] **Step 4: Run green test**

Run the same commands. Expected: `AntSceneTests` pass.

### Task 2: RenderScene Cache

**Files:**
- Create: `engine/Runtime/Renderer/Public/RenderScene.h`
- Create: `engine/Runtime/Renderer/Private/RenderScene.cpp`
- Modify: `engine/Runtime/Renderer/CMakeLists.txt`
- Create: `tests/Renderer/RenderSceneTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing RenderScene tests**

Cover id allocation, key lookup, generation change after removal, dirty flag transitions, and preservation of `PreviousLocalToWorld` when current transform changes.

- [x] **Step 2: Run red test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests
```

Expected: compile failure because `RenderScene.h` does not exist.

- [x] **Step 3: Implement RenderScene**

Implement `RenderPrimitiveKey`, `RenderPrimitiveId`, `RenderPrimitiveDirtyFlags`, `RenderPrimitive`, and `RenderScene` with add/find/remove/mark-seen helpers.

- [x] **Step 4: Run green test**

Build and run `AntRendererTests`. Expected: pass.

### Task 3: SceneRenderer SyncWorld

**Files:**
- Modify: `engine/Runtime/Renderer/Public/SceneRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `tests/Renderer/StaticMeshRenderResourceTests.cpp`

- [x] **Step 1: Write failing sync tests**

Extend renderer tests to prove initial build creates one primitive, transform-only sync updates draw constants without increasing `TestDevice::m_CreateBufferCount`, mesh asset sync rebuilds only one primitive, inactive or destroyed components remove only their primitive, and camera changes update view data.

- [x] **Step 2: Run red test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests
```

Expected: tests fail because `SyncWorld` and render-scene state do not exist.

- [x] **Step 3: Implement sync path**

Make `Build` reset and call `SyncWorld`. Store attached world pointer for per-frame sync. Replace primary mesh vectors with `RenderScene`. Keep public draw count and camera accessors.

- [x] **Step 4: Run green test**

Build and run `AntRendererTests`. Expected: pass.

### Task 4: RenderCore Uniforms, MeshBatch, BasePassProcessor

**Files:**
- Create: `engine/Runtime/RenderCore/Public/ViewUniformData.h`
- Create: `engine/Runtime/RenderCore/Public/PrimitiveUniformData.h`
- Create: `engine/Runtime/RenderCore/Public/MeshBatch.h`
- Modify: `engine/Runtime/RenderCore/Public/RenderCamera.h`
- Modify: `engine/Runtime/RenderCore/Public/RenderMesh.h`
- Modify: `engine/Runtime/RenderCore/CMakeLists.txt`
- Create: `engine/Runtime/Renderer/Public/BasePassProcessor.h`
- Create: `engine/Runtime/Renderer/Private/BasePassProcessor.cpp`
- Modify: `engine/Runtime/Renderer/CMakeLists.txt`
- Modify: `tests/RenderCore/RenderFrameTests.cpp`
- Create: `tests/Renderer/BasePassProcessorTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing uniform and mesh batch tests**

Test view uniform derivation from `RenderCamera`, primitive uniform conversion to current `MeshTransformConstants`, mesh batch validation, and base pass submission order.

- [x] **Step 2: Run red tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRenderCoreTests AntRendererTests
```

Expected: compile failure because new headers and processor do not exist.

- [x] **Step 3: Implement data and processor**

Add explicit structs and keep an adapter to `MeshTransformConstants` while RHI/D3D12 transition to uniform binding.

- [x] **Step 4: Run green tests**

Build and run `AntRenderCoreTests` and `AntRendererTests`. Expected: pass.

### Task 5: RHI and D3D12 Mesh Uniform Binding

**Files:**
- Modify: `engine/Runtime/RHI/Public/RHIFrame.h`
- Modify: `engine/Runtime/RHI/Public/RHIDevice.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshTransformState.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.cpp`
- Modify: `tests/RHI/RHITests.cpp`
- Modify: `tests/RHI/D3D12MeshTransformStateTests.cpp`

- [x] **Step 1: Write failing RHI tests**

Test generic command list can record mesh uniform data and D3D12 rejects draws without mesh uniform data or with non-finite uniform matrices.

- [x] **Step 2: Run red tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests AntD3D12RHITests
```

Expected: compile failure or test failure because mesh uniform binding does not exist.

- [x] **Step 3: Implement binding**

Add a backend-neutral mesh uniform payload to RHI. D3D12 may continue using 32-bit root constants internally for this milestone, but the public path should accept view and primitive uniform data rather than renderer-built ad hoc transform constants.

- [x] **Step 4: Run green tests**

Build and run `AntRHITests` and `AntD3D12RHITests`. Expected: pass.

### Task 6: Sandbox Dynamic Proof

**Files:**
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `tests/Sandbox/SandboxModeTests.cpp` if the run mode needs more assertions

- [x] **Step 1: Write or update bounded proof tests**

Keep `--smoke-render` bounded to three frames and ensure the mode parser stays unchanged.

- [x] **Step 2: Implement dynamic tick**

Store camera and mesh handles on `SandboxListener`; update mesh or camera transform before rendering each frame.

- [x] **Step 3: Run focused smoke gate**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSandboxModeTests AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSandboxModeTests|AntSandboxRenderSmoke"
```

Expected: pass.

### Task 7: Final Gates

**Files:**
- Verify public headers under `engine/Runtime/*/Public`
- Verify all modified tests

- [x] **Step 1: Run focused milestone gate**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntSceneTests AntAssetTests AntRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandboxModeTests AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntApplicationTests|AntSceneTests|AntAssetTests|AntRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxModeTests|AntSandboxSmoke|AntSandboxRenderSmoke"
```

- [x] **Step 2: Run public boundary check**

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl)|ID3D|IDXGI|Microsoft::WRL|HWND" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public
```

Expected: no matches.

- [x] **Step 3: Run full merge gate**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: all tests pass.
