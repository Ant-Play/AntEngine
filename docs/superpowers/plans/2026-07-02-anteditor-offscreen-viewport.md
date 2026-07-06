# AntEditor Offscreen Viewport Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Render the AntEditor scene into an offscreen RHI texture and present it in the docked viewport panel as an ImGui image.

**Architecture:** Add the smallest RHI texture/render-pass API needed for one editor viewport color target plus depth. D3D12 owns the RTV/SRV descriptors and exposes an opaque shader-resource handle; `FirstLightRenderer` renders the scene into that texture before the swap-chain ImGui pass; `EditorViewportPanel` becomes a passive image presenter and size requester.

**Tech Stack:** C++20, CMake `windows-vs2026`, Catch2, D3D12, Dear ImGui docking backend, AntEngine RHI/Renderer/DebugUI.

---

## File Structure

- Create: `docs/architecture/milestone-5-editor-offscreen-viewport.md`
  - Architecture source of truth for the offscreen editor viewport.
- Modify: `engine/Runtime/RHI/Public/RHIResource.h`
  - Adds `TextureUsage`, `TextureDesc`, `ShaderResourceViewHandle`, and `IRHITexture`.
- Modify: `engine/Runtime/RHI/Public/RHIFrame.h`
  - Adds `TextureRenderPassDesc`.
- Modify: `engine/Runtime/RHI/Public/RHIDevice.h`
  - Adds `IRHIDevice::CreateTexture`, `IRHICommandList::BeginTextureRenderPass`, and `IRHICommandList::EndTextureRenderPass`.
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.h`
  - D3D12 `IRHITexture` implementation, color resource, RTV, SRV handle, and lazy depth buffer.
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp`
  - Texture validation, resource creation, descriptor allocation/free, transitions support.
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
  - Adds `CreateTexture` and internal SRV descriptor allocation helpers usable by texture code.
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`
  - Implements `CreateTexture`; keeps ImGui and viewport SRVs in the same shader-visible heap.
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.h`
  - Adds texture render-pass command-list entry points and active texture state.
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
  - Implements texture render-pass barriers, clear, RTV/DSV binding, viewport/scissor state.
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
  - Adds the new D3D12 texture files.
- Modify: `engine/Runtime/DebugUI/Public/DebugUIFrame.h`
  - Removes scene draw callback fields and adds passive viewport image fields.
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp`
  - Replaces `AddCallback` scene drawing with `ImGui::Image` and draw-list stats overlay.
- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
  - Adds offscreen viewport texture ownership and removes DebugUI scene callback entry point.
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
  - Reorders frame rendering around offscreen scene pass plus full swap-chain UI pass.
- Modify: `engine/Runtime/Renderer/Public/SceneRenderer.h`
  - Adds a viewport-size override for camera aspect and view uniform data.
- Modify: `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
  - Uses the viewport-size override when deriving render camera state.
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorDockspacePanel.cpp`
  - Keeps dockspace sizing tied to an explicit main-menu strip before docked panels.
- Modify: `tests/RHI/RHITests.cpp`
  - Adds public RHI texture desc and fake command-list pass coverage.
- Modify: `tests/RHI/D3D12RenderPassSourceTests.cpp`
  - Replaces swap-chain sub-rect expectations with offscreen RTV/SRV/pass source checks.
- Create: `tests/RHI/D3D12TextureSourceTests.cpp`
  - Source-level checks for `D3D12Texture` resource flags, descriptors, and state transitions.
- Modify: `tests/DebugUI/DebugUISystemTests.cpp`
  - Covers viewport image fields and removal of draw callback fields.
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`
  - Covers offscreen viewport texture sequencing and removal of DebugUI scene draw callback.
- Modify: `tests/Editor/EditorCoreTests.cpp`
  - Covers viewport panel image presentation and stable overlay/cursor behavior by source checks.
- Modify: `tests/CMakeLists.txt`
  - Adds any new source test files to the appropriate test targets.

## Task 1: Public RHI Texture API

**Files:**
- Modify: `engine/Runtime/RHI/Public/RHIResource.h`
- Modify: `engine/Runtime/RHI/Public/RHIFrame.h`
- Modify: `engine/Runtime/RHI/Public/RHIDevice.h`
- Modify: `tests/RHI/RHITests.cpp`

- [ ] **Step 1: Write failing RHI API tests**

Add tests that construct a render-target plus shader-resource `TextureDesc`,
check bitwise texture usage helpers, and verify a fake command list can record
a texture render pass independently from swap-chain passes.

- [ ] **Step 2: Run red test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests
```

Expected: compile failure because `TextureDesc`, `IRHITexture`, and texture pass APIs do not exist.

- [ ] **Step 3: Add the public API**

Add `TextureUsage`, `TextureDesc`, `ShaderResourceViewHandle`, and
`IRHITexture` to `RHIResource.h`. Add `TextureRenderPassDesc` to `RHIFrame.h`.
Add `CreateTexture`, `BeginTextureRenderPass`, and `EndTextureRenderPass` to
`RHIDevice.h`.

- [ ] **Step 4: Run green RHI API test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests
& '.\out\build\windows-vs2026\tests\Debug\AntRHITests.exe' "[RHI]"
```

Expected: `AntRHITests` pass.

## Task 2: D3D12 Texture Resource

**Files:**
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
- Create: `tests/RHI/D3D12TextureSourceTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing D3D12 texture source tests**

Add source tests that assert `D3D12Texture` derives from `IRHITexture`, creates
`D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET` for render targets, creates RTV and
SRV descriptors, returns `ShaderResourceViewHandle`, and frees SRV descriptors.

- [ ] **Step 2: Run red D3D12 test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests
```

Expected: compile failure or source-test failure because `D3D12Texture` does not exist.

- [ ] **Step 3: Implement `D3D12Texture`**

Create a focused class that validates color render-target textures, creates the
native texture resource, owns an RTV descriptor heap, allocates an SRV from the
existing shader-visible ImGui heap, and exposes native handles for the command
list.

- [ ] **Step 4: Implement `D3D12Device::CreateTexture`**

Wire `CreateTexture` to construct `D3D12Texture`. Reuse the existing ImGui SRV
descriptor heap for viewport texture SRVs so `ImGui_ImplDX12_RenderDrawData`
can sample the texture without binding a second shader-visible heap.

- [ ] **Step 5: Run green D3D12 texture test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests
& '.\out\build\windows-vs2026\tests\Debug\AntD3D12RHITests.exe' "[RHI][D3D12]"
```

Expected: D3D12 source tests pass.

## Task 3: D3D12 Texture Render Pass

**Files:**
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
- Modify: `tests/RHI/D3D12RenderPassSourceTests.cpp`

- [ ] **Step 1: Write failing texture render-pass source tests**

Add assertions for `BeginTextureRenderPass`, `EndTextureRenderPass`, transition
barriers from shader resource to render target and back, local texture viewport
resolution, and lazy depth buffer reuse.

- [ ] **Step 2: Run red test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests
```

Expected: source tests fail because texture render-pass code does not exist.

- [ ] **Step 3: Implement texture pass commands**

Cast `TextureRenderPassDesc::m_ColorTarget` to `D3D12Texture`, transition it to
`D3D12_RESOURCE_STATE_RENDER_TARGET`, bind its RTV and optional depth buffer,
clear color/depth, set `m_CurrentRenderTargetFormat`, depth state, and a local
viewport. `EndTextureRenderPass` transitions the color target back to
`D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE`.

- [ ] **Step 4: Run green render-pass test**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests
& '.\out\build\windows-vs2026\tests\Debug\AntD3D12RHITests.exe' "[RHI][D3D12][Viewport]"
```

Expected: source tests pass.

## Task 4: DebugUI Viewport Image Seam

**Files:**
- Modify: `engine/Runtime/DebugUI/Public/DebugUIFrame.h`
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp`
- Modify: `tests/DebugUI/DebugUISystemTests.cpp`
- Modify: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Write failing DebugUI/editor tests**

Update tests so they reject `DebugUIDrawCallback`, reject `AddCallback` in the
viewport panel, and require `DebugUIViewportImage` plus `ImGui::Image`.

- [ ] **Step 2: Run red tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntDebugUITests AntEditorTests
```

Expected: tests fail because callback fields and callback panel code still exist.

- [ ] **Step 3: Replace callback fields with image fields**

Add `DebugUIViewportImage` with an opaque `std::uintptr_t m_TextureId` and
display dimensions. Keep `DebugUIViewportRect` as the viewport size request.
Remove `DebugUIDrawCallback`, `m_RenderViewportDrawCallback`, and
`m_RenderViewportDrawUserData`.

- [ ] **Step 4: Update `EditorViewportPanel`**

Use `GetContentRegionAvail()` as the desired viewport size. When a texture id is
available, draw it with `ImGui::Image`; otherwise reserve the content area with
`InvisibleButton`. Draw stats through the window draw list as an overlay so the
layout cursor is not moved back over the canvas.

- [ ] **Step 5: Run green DebugUI/editor tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntDebugUITests AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntDebugUITests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe'
```

Expected: DebugUI and editor source tests pass.

## Task 5: Renderer Offscreen Viewport Ownership

**Files:**
- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`

- [ ] **Step 1: Write failing renderer lifetime/source tests**

Update tests to require `CreateTexture`, `BeginTextureRenderPass`, and
`EndTextureRenderPass` in `FirstLightRenderer`, and to reject
`DrawViewportSceneForDebugUI` and `m_RenderViewportDrawCallback`.

- [ ] **Step 2: Run red renderer tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests
```

Expected: tests fail because the renderer still draws through the DebugUI callback.

- [ ] **Step 3: Add viewport texture state**

Add `std::unique_ptr<Ant::RHI::IRHITexture> m_EditorViewportTexture`, cached
width/height, and helpers to ensure/recreate the texture. Use `WaitForIdle()`
before replacing an existing texture.

- [ ] **Step 4: Reorder `RenderFrame`**

Draw panels once to discover the requested viewport size and pass the current
texture id. If the viewport is valid, create/resize the texture, render the
scene into a texture pass, then render ImGui to a full swap-chain pass. If no
DebugUI viewport is valid, keep the old direct swap-chain scene path for
Sandbox and non-editor rendering.

- [ ] **Step 5: Run green renderer tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests
& '.\out\build\windows-vs2026\tests\Debug\AntRendererTests.exe'
```

Expected: renderer tests pass.

## Task 6: Viewport Aspect And Dockspace Sizing

**Files:**
- Modify: `engine/Runtime/Renderer/Public/SceneRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorDockspacePanel.cpp`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`
- Modify: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Write failing aspect/layout tests**

Add source tests requiring a renderer viewport-size override and requiring the
dockspace to use content-region sizing after the menu bar.

- [ ] **Step 2: Run red tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntEditorTests
```

Expected: tests fail because camera aspect remains fixed and dockspace sizing is not explicit enough.

- [ ] **Step 3: Implement renderer viewport-size override**

Add `SceneRenderer::SetViewportSize(std::uint32_t width, std::uint32_t height)`.
Use the override when building `RenderCamera` projection and view uniform
viewport dimensions.

- [ ] **Step 4: Stabilize dockspace host sizing**

Submit the menu through `ImGui::BeginMainMenuBar()`, then position the dockspace
host below the current frame's menu-bar height. Avoid local `BeginMenuBar()`
state and keep the host window non-persistent so OS resize cannot replay stale
host geometry.

Also resynchronize the Win32 client size on `WM_EXITSIZEMOVE` after interactive
resize so the renderer and swap chain do not remain on a transient drag size.

- [ ] **Step 5: Run green aspect/layout tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntRendererTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe'
```

Expected: renderer and editor source tests pass.

## Task 7: Focused Verification

**Files:**
- Verify all files above.

- [ ] **Step 1: Run focused build**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests AntD3D12RHITests AntDebugUITests AntRendererTests AntEditorTests AntEditor
```

Expected: all targets build.

- [ ] **Step 2: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntRHITests|AntD3D12RHITests|AntDebugUITests|AntRendererTests|AntEditorTests|AntEditorRenderSmoke"
```

Expected: all selected tests pass.

- [ ] **Step 3: Run public boundary check**

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|ImGui|ImVec|ImTextureID" engine/Runtime/RHI/Public engine/Runtime/DebugUI/Public engine/Runtime/Renderer/Public engine/Editor/AntEditor/Public
```

Expected: no matches.

- [ ] **Step 4: Manual AntEditor smoke**

Launch AntEditor from the debug build, then verify:

- hovering scene hierarchy rows does not flash;
- switching left tabs does not flash the log filter text boxes;
- drag-resizing the OS window does not push dock tabs or content under the title bar;
- viewport image keeps correct aspect and does not stretch stale swap-chain pixels;
- docking layout still persists after restart.
