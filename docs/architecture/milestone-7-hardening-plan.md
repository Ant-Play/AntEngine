# Milestone 7 Hardening Implementation Plan

Status: completed.

This document is the post-landing hardening slice for Milestone 7. It keeps M7
closed around materials, textures, shader binding, and basic direct lighting,
then adds the missing proof and resource fixes that were intentionally left as
non-blocking debt in `milestone-7-closure.md`.

## Goal

Turn the M7 closure from "render-path smoke tested" into "render-path visually
proved and resource-debt reduced" without pulling M8 systems into M7.

## Scope

In scope:

- commit the M7 closure documents that describe the landed runtime path;
- add a deterministic D3D12 pixel/readback gate for textured material plus
  directional-light rendering;
- move D3D12 vertex and index buffers from upload heap resources to default
  heap resources with one-shot upload staging;
- keep uniform buffers and transient mesh uniform uploads on upload heap;
- update the closure record after the new gates pass.

Out of scope:

- public cross-RHI screenshot or readback API;
- PBR, shadows, deferred or clustered lighting, ray tracing, material graphs,
  reflection, serialization, scripting, asset database, hot reload, or Vulkan.

## Architecture

The visual gate is D3D12-private for now. Tests may include D3D12 private
headers and call a private `D3D12Texture` readback helper, but public RHI,
Renderer, Scene, DebugUI, and Asset boundaries must not expose readback rows,
native resources, descriptor handles, or D3D12 types.

The buffer fix follows the existing `D3D12Texture::UploadInitialData` shape:
create GPU-local default heap resources for static draw buffers, use a short
lived upload heap staging buffer plus a direct command list, wait for the upload
fence before returning, then leave the draw buffer in vertex/index access.
Uniform buffers remain CPU-visible upload heap resources because they represent
small CPU-updated data rather than static mesh memory.

## Task 1: Document Closure And Boundaries

Files:

- `docs/architecture/milestone-7-closure.md`
- `docs/architecture/milestone-7-landing-plan.md`
- `docs/architecture/milestone-7-material-texture-shader-lighting.md`
- `docs/architecture/milestone-7-rhi-view-binding-debugui-fix.md`
- `docs/architecture/milestone-7-hardening-plan.md`

Steps:

- [x] Verify the existing M7 closure docs do not claim PBR, shadows, material
  graph, serialization, or script support.
- [x] Add this hardening plan as the active M7.1 document.
- [x] After implementation, update the closure doc so the remaining debt list
  removes the completed readback and upload-heap items.

Verification:

```powershell
rg -n "PBR|shadow|material graph|serialization|script|upload-heap|readback|pixel" docs/architecture/milestone-7*.md
git diff --check -- docs/architecture/milestone-7*.md
```

## Task 2: D3D12 Static Buffer Default-Heap Upload

Files:

- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Buffer.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Buffer.cpp`
- `tests/RHI/D3D12LifetimeSourceTests.cpp`
- `tests/RHI/D3D12CommandSubmissionTests.cpp`

Steps:

- [x] Add failing source coverage that requires vertex/index buffers to use
  `D3D12_HEAP_TYPE_DEFAULT`, `D3D12_RESOURCE_STATE_COPY_DEST`, a staging
  upload buffer, `CopyBufferRegion`, and a post-copy transition to
  `D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER |
  D3D12_RESOURCE_STATE_INDEX_BUFFER`.
- [x] Add runtime coverage that creates D3D12 vertex and index buffers with
  initial data and confirms their native resources report
  `D3D12_HEAP_TYPE_DEFAULT`.
- [x] Refactor `D3D12Buffer` so uniform buffers still map upload heap resources,
  while vertex/index buffers allocate default heap resources.
- [x] Upload initial vertex/index data through a temporary upload buffer and
  direct command list, signal and wait a one-shot fence, then return with the
  default heap resource ready for draw use.
- [x] Keep existing queue-owned deferred deletion for the final buffer resource.

Verification:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntD3D12RHITests"
```

## Task 3: D3D12 Deterministic Pixel Readback Gate

Files:

- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp`
- `tests/RHI/D3D12TextureSourceTests.cpp`
- `tests/RHI/D3D12CommandSubmissionTests.cpp`

Steps:

- [x] Add failing source coverage for a private D3D12 texture readback helper
  that creates a readback heap buffer, copies the texture with
  `CopyTextureRegion`, handles row pitch, waits on a fence, and does not add a
  public RHI method.
- [x] Add runtime coverage that renders a mesh into a small offscreen D3D12
  render target using the real textured material binding path and enabled
  directional-light uniform data.
- [x] Read back the render target and assert the center pixel matches the
  expected lit texture result, with enough tolerance for UNORM conversion.
- [x] Keep the helper D3D12-private; this is a proof gate, not a frozen public
  backend-neutral readback contract.

Verification:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntD3D12RHITests"
```

## Task 4: Final M7.1 Gate

Files:

- all touched implementation and docs files

Steps:

- [x] Run the focused RHI gate.
- [x] Run the focused M7 gate.
- [x] Run the full build and full CTest suite.
- [x] Run whitespace and public-boundary scans.
- [x] Commit the closure docs and hardening implementation together or as a
  docs commit plus implementation commit if the review surface is clearer.

Focused M7 gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntAssetTests|AntSceneTests|AntRHITests|AntNullRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Full gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Boundary scan:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI|ShaderResourceViewHandle|m_TextureId|uintptr_t|Readback|readback" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

## Definition Of Done

- M7 docs are coherent and checked in.
- D3D12 static vertex/index buffers are GPU-local default heap resources.
- Uniform buffers remain upload heap resources.
- A D3D12 runtime test proves the textured material plus direct-light path by
  reading back an offscreen render target pixel.
- No public boundary exposes D3D12 readback or native resource details.
- Focused and full verification gates pass.
