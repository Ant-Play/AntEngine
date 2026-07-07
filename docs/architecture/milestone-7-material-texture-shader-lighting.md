# Milestone 7 Materials, Textures, Shader Binding, And Basic Lighting

Milestone 7 turns the Milestone 6 backend-neutral renderer foundation into the
first content-driven rendering path. The current renderer can draw scene meshes,
track resources, run a small render graph, and validate the same frame flow
through D3D12RHI and NullRHI. The next useful step is to let scene data carry
real material and texture references instead of only a flat base-color constant.

This milestone sits between Milestone 6 and the reflection/serialization/script
work. Reflection remains valuable, but material and texture data should first
exist as explicit runtime contracts so the later metadata and serialization work
has concrete engine concepts to describe.

## Goal

Milestone 7 is complete when Sandbox and AntEditor can render static meshes
using material data that may reference a texture, the shader contract is no
longer hard-coded entirely inside the D3D12 pipeline implementation, and a
small direct-lighting path proves the renderer can consume light components.

The practical result should be:

- `StaticMeshComponent` can reference material data instead of only carrying a
  local base color.
- Asset code can represent material and texture data at the CPU level.
- Renderer code can translate material and texture references into mesh pass
  inputs.
- RHI exposes the minimal texture, sampler, and shader-resource binding
  contracts needed by the base pass.
- D3D12RHI can bind and sample a texture in the mesh pixel shader.
- NullRHI can validate the same binding calls without native GPU objects.
- Scene can expose minimal light components without depending on Renderer or
  RHI.
- The base pass can shade with at least one direct light plus material color.

## Non-Goals

Milestone 7 does not include:

- a UE-style material graph;
- material editor UI;
- shader parameter macro reflection;
- shader permutation management at UE scale;
- PBR feature parity;
- shadows;
- deferred lighting;
- GPUScene, Nanite, Lumen, virtual shadow maps, ray tracing, or path tracing;
- a full asset database, dependency tracker, or hot-reload system;
- reflection metadata, scene serialization, or scripting.

## Workstream 1: Material And Texture Asset Data

Add small CPU-side asset types before introducing a full asset manager.

Add or update:

- `engine/Runtime/Asset/Public/TextureAsset.h`
- `engine/Runtime/Asset/Private/TextureAsset.cpp`
- `engine/Runtime/Asset/Public/MaterialAsset.h`
- `engine/Runtime/Asset/Private/MaterialAsset.cpp`
- `engine/Runtime/Asset/CMakeLists.txt`
- `tests/Asset`

Core behavior:

- `TextureAsset` stores validated 2D texture pixels, dimensions, format, and a
  debug name.
- `MaterialAsset` stores base color plus an optional texture reference.
- Keep ownership simple with `std::shared_ptr` references, matching the current
  `StaticMeshAsset` path.
- Do not introduce a global asset manager in this milestone.

## Workstream 2: Scene Material References

Move mesh material data out of ad hoc component-only color state.

Add or update:

- `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- `engine/Runtime/Scene/Private/StaticMeshComponent.cpp`
- `tests/Scene/SceneLifecycleTests.cpp`

Core behavior:

- `StaticMeshComponent` can reference a `MaterialAsset`.
- material changes advance a material revision that renderer sync can observe.
- the existing base-color path remains as a compatibility adapter until
  Sandbox and AntEditor demo scenes use material assets.
- Scene remains renderer-free and RHI-free.

## Workstream 3: RHI Texture And Sampler Binding

Extend the RHI base-pass binding contract just enough for one sampled texture.

Add or update:

- `engine/Runtime/RHI/Public/RHIResource.h`
- `engine/Runtime/RHI/Public/RHIFrame.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Backends/D3D12RHI`
- `engine/Runtime/RHI/Backends/NullRHI`
- `tests/RHI`

Core behavior:

- expose a minimal sampler description and sampler binding contract;
- let mesh uniform or mesh material binding reference one shader-resource view;
- keep public handles backend-neutral;
- D3D12RHI owns native descriptors and root/signature details privately;
- NullRHI records and validates texture/sampler binding without sampling.

## Workstream 4: Shader Compiler And Shader Contract Boundary

Extract the base-pass shader source and compile path out of the D3D12 pipeline
body without building a production shader system.

Add or update:

- `engine/Runtime/RenderCore/Public`
- `engine/Runtime/Renderer`
- `engine/Runtime/RHI/Backends/D3D12RHI`
- `engine/Shaders` or an equivalent shader source folder
- `tests/RHI`
- `tests/Renderer`

Core behavior:

- shader source lives outside large C++ string literals;
- the renderer owns a small shader contract for base-pass material inputs;
- D3D12RHI compiles or receives compiled shader bytecode through an explicit
  boundary;
- tests can verify that the base-pass shader consumes material color and the
  optional albedo texture.

## Workstream 5: Renderer Material And Texture Resources

Mirror material and texture assets into renderer-owned resources.

Add or update:

- `engine/Runtime/Renderer/Public`
- `engine/Runtime/Renderer/Private`
- `engine/Runtime/RenderCore/Public`
- `tests/Renderer`

Core behavior:

- `SceneRenderer::SyncWorld` detects material and texture changes.
- renderer-owned material state carries base color, optional texture resource,
  and material revision.
- texture upload happens through render-resource lifetime rules introduced in
  Milestone 6.
- `MeshBatch` or an adjacent base-pass input type carries material bindings to
  `BasePassProcessor`.

## Workstream 6: Minimal Light Components And Base-Pass Lighting

Add the first light data path only after material and texture binding are
stable.

Add or update:

- `engine/Runtime/Scene/Public`
- `engine/Runtime/Scene/Private`
- `engine/Runtime/RenderCore/Public`
- `engine/Runtime/Renderer`
- `tests/Scene`
- `tests/Renderer`

Core behavior:

- add a minimal directional or point light component;
- keep light components renderer-free and RHI-free;
- renderer sync gathers light data into a small light uniform payload;
- the base pass shades material color with the first direct-light model;
- Sandbox and AntEditor demo scenes include at least one visible light.

## Verification Gates

Focused validation for this milestone should include:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntAssetTests|AntSceneTests|AntRHITests|AntNullRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

Full merge gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

## Definition Of Done

Milestone 7 is complete when:

- material and texture asset data exist and have focused tests;
- `StaticMeshComponent` can reference material data and advances material
  revisions on changes;
- renderer scene sync updates material and texture bindings without rebuilding
  unrelated mesh buffers;
- D3D12RHI can bind and sample one material texture in the base pass;
- NullRHI validates texture and sampler binding on the same command path;
- shader source and base-pass shader contract are no longer buried entirely in
  one D3D12 pipeline string;
- a minimal light component path reaches base-pass shading;
- Sandbox and AntEditor render smoke tests prove the material/texture/light path
  through D3D12, and NullRHI smokes still validate command flow;
- public boundary checks and full verification gates pass.

## Follow-Up Roadmap

After this milestone:

- Milestone 8 becomes Reflection, Serialization, and Script Prototype.
- A later gameplay milestone can add GameFramework concepts such as game mode,
  pawn, controller, and gameplay component patterns.
- Later renderer milestones can grow resource pooling, graph pass culling,
  graph trace dumps, copy passes, compute passes, transient resource allocation,
  VulkanRHI, shadows, and richer lighting.
