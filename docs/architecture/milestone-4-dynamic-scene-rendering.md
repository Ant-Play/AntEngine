# Milestone 4 Dynamic Scene Rendering

Milestone 4 turns the Milestone 3 static world-to-renderer snapshot into a
live render scene with explicit frame data. It is the renderer foundation that
should land before the Mini Editor milestone.

The goal is not to import Unreal Engine scale systems such as GPUScene, Nanite,
PSO precaching, or a full render graph. The goal is to align AntEngine's
boundaries with the useful UE shape:

- scene components create, update, and remove render-facing primitive records;
- renderer code owns uploaded resources and mirrored primitive state;
- view and primitive uniforms are first-class render data;
- mesh batches flow through a pass processor before reaching RHI draws;
- frame-lifetime uniform data has a clear allocation and binding path.

## UE Reference Shape

The UE 5.8 reference path is:

- `UPrimitiveComponent::CreateRenderState_Concurrent`,
  `SendRenderTransform_Concurrent`, and `DestroyRenderState_Concurrent`
  produce add, transform-update, and removal work for renderer-facing
  primitives.
- `FScene::BatchAddPrimitivesInternal`,
  `FScene::UpdatePrimitiveTransformInternal`, and the removal path own the
  render scene side of those updates.
- `FPrimitiveSceneProxy` and `FPrimitiveSceneInfo` mirror game/component data
  into renderer-owned state.
- `FViewUniformShaderParameters`,
  `FPrimitiveUniformShaderParameters`, and
  `FDynamicPrimitiveUniformBuffer` make view and primitive data explicit.
- `FMeshBatch` and `MeshPassProcessor` separate mesh collection from backend
  draw submission.

AntEngine should copy these boundaries, not their full production weight.

## Current Baseline

Milestone 3 already proves the first world-driven render path:

1. `programs/Sandbox` creates a `World`.
2. Actors own `CameraComponent` and `StaticMeshComponent` data.
3. `SceneRenderer::Build` traverses the world.
4. `StaticMeshRenderResource` uploads static mesh vertex and index buffers.
5. `SceneRenderer::Draw` binds `LocalToWorld` plus `ViewProjection` through
   `IRHICommandList::SetMeshTransformConstants`.
6. D3D12 consumes those values as root constants for the first mesh pipeline.

The important limitation is that `SceneRenderer::Build` is a full snapshot
build. Once it has cached resources and local-to-world matrices, later world
changes are not synchronized unless the whole scene is rebuilt.

## Target Runtime Flow

Milestone 4 should end with this flow:

```text
Scene World
  Actor / CameraComponent / StaticMeshComponent
    |
    | SceneRenderer::SyncWorld
    v
Renderer RenderScene
  RenderPrimitiveId -> RenderPrimitive
  StaticMeshRenderResource cache
  LocalToWorld / PreviousLocalToWorld
  dirty state
    |
    | gather visible mesh batches
    v
RenderCore
  ViewUniformData
  PrimitiveUniformData
  MeshBatch
    |
    | BasePassProcessor
    v
RHI
  transient uniform binding
  DrawMesh
```

## Workstream 1: Scene Revisions

Scene remains renderer-free. It only exposes generic data revisions that any
runtime system can observe.

Add or update:

- `engine/Runtime/Scene/Public/SceneComponent.h`
- `engine/Runtime/Scene/Private/SceneComponent.cpp`
- `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- `engine/Runtime/Scene/Private/StaticMeshComponent.cpp`
- `engine/Runtime/Scene/Public/ActorHandle.h`

Required behavior:

- `SceneComponent` exposes a transform revision.
- `SetRelativeTransform`, `SetRelativeLocation`, `AttachTo`, and
  `DetachFromParent` advance the transform revision when world transform state
  can change.
- `StaticMeshComponent` exposes a static mesh revision.
- `SetStaticMesh` advances that revision when the referenced mesh asset
  changes.
- The names stay generic. Do not introduce renderer-specific concepts into
  `Scene`.

## Workstream 2: RenderScene And RenderPrimitive

Add a renderer-owned scene cache. This replaces the current pair of
`m_StaticMeshResources` and `m_StaticMeshLocalToWorld` vectors as the primary
scene state.

Add or update:

- `engine/Runtime/Renderer/Public/RenderScene.h`
- `engine/Runtime/Renderer/Private/RenderScene.cpp`
- `engine/Runtime/Renderer/Public/SceneRenderer.h`
- `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- `engine/Runtime/Renderer/Public/StaticMeshRenderResource.h`
- `engine/Runtime/Renderer/Private/StaticMeshRenderResource.cpp`

Core types:

```cpp
struct RenderPrimitiveKey
{
    Ant::Scene::ActorHandle m_Actor;
    Ant::Scene::ComponentHandle m_Component;
};

struct RenderPrimitiveId
{
    std::uint32_t m_Index = 0;
    std::uint32_t m_Generation = 0;
};

enum class RenderPrimitiveDirtyFlags : std::uint8_t
{
    None = 0,
    Added = 1 << 0,
    Transform = 1 << 1,
    Resource = 1 << 2,
    Removed = 1 << 3,
};
```

`RenderPrimitive` should store:

- stable key and id;
- the current static mesh asset reference or comparable identity;
- `StaticMeshRenderResource`;
- current and previous local-to-world matrices;
- cached scene transform revision;
- cached static mesh revision;
- dirty flags;
- a "seen this sync" marker used to remove stale primitives.

Required behavior:

- `SceneRenderer::Build(device, world)` becomes a reset plus initial
  `SyncWorld(device, world)` call.
- `SceneRenderer::SyncWorld(device, world)` runs before each draw when a world
  is attached.
- New mesh components create primitives and upload resources.
- Transform-only changes update matrices without rebuilding mesh resources.
- Mesh asset changes rebuild only the affected primitive resource.
- Removed or inactive components remove only the affected primitive.
- `PreviousLocalToWorld` is preserved across syncs, even before velocity or
  temporal passes exist.

## Workstream 3: View And Primitive Uniform Data

Split render data from the temporary Milestone 3 `MeshTransformConstants`
adapter.

Add or update:

- `engine/Runtime/RenderCore/Public/ViewUniformData.h`
- `engine/Runtime/RenderCore/Public/PrimitiveUniformData.h`
- `engine/Runtime/RenderCore/Public/RenderCamera.h`
- `engine/Runtime/RenderCore/Public/RenderMesh.h`
- `engine/Runtime/RHI/Public/RHIFrame.h`

`ViewUniformData` should include:

- view matrix;
- projection matrix;
- view-projection matrix;
- previous view-projection matrix;
- camera world position;
- viewport size;
- temporal jitter, initially zero.

`PrimitiveUniformData` should include:

- local-to-world matrix;
- previous local-to-world matrix;
- primitive id;
- bounds or a conservative bounds value;
- primitive flags.

The existing `MeshTransformConstants` path can remain as an adapter while D3D12
still consumes root constants, but the renderer-side model should treat view
and primitive uniforms as explicit data.

## Workstream 4: MeshBatch And BasePassProcessor

Add a small mesh pass boundary above RHI. This mirrors UE's `FMeshBatch` and
`MeshPassProcessor` shape without adding the full material or PSO system.

Add or update:

- `engine/Runtime/RenderCore/Public/MeshBatch.h`
- `engine/Runtime/Renderer/Public/BasePassProcessor.h`
- `engine/Runtime/Renderer/Private/BasePassProcessor.cpp`
- `engine/Runtime/Renderer/Private/SceneRenderer.cpp`

`MeshBatch` should carry:

- borrowed `RenderMesh`;
- primitive id or primitive uniform reference;
- pass flags, initially only base pass;
- optional debug label;
- validation for geometry, primitive data, and pass flags.

`BasePassProcessor` should:

- accept mesh batches plus view and primitive uniform data;
- validate the batch;
- submit the current RHI draw path;
- stay independent of D3D12-specific types.

## Workstream 5: Transient Uniform Upload

`BufferUsage::Uniform` already exists, but Milestone 3 does not have a real
uniform upload and binding path. Milestone 4 should introduce a conservative
frame-lifetime path.

Add or update:

- `engine/Runtime/RHI/Public/RHIResource.h`
- `engine/Runtime/RHI/Public/RHIFrame.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Buffer.*`

Required behavior:

- RHI exposes a backend-neutral way to bind mesh view and primitive uniform
  payloads.
- D3D12 implements this with per-frame upload memory or an equivalent transient
  path.
- The public renderer API does not expose D3D12 GPU virtual addresses,
  descriptors, or native handles.
- `SetMeshTransformConstants` can remain temporarily, but the milestone is not
  complete until the primary renderer path goes through the new uniform data
  boundary.

Removing the current per-frame `WaitForIdle()` is not required for this
milestone. If it is removed, deferred deletion and frame fence ownership must
be handled in the same change.

## Workstream 6: Sandbox Dynamic Proof

Sandbox should become the live proof that world changes reach the renderer.

Add or update:

- `programs/Sandbox/src/Main.cpp`
- `programs/Sandbox/src/SandboxRunMode.h`

Required behavior:

- Sandbox keeps actor handles for the camera and mesh actors it creates.
- `Tick` moves the mesh, the camera, or both over time.
- `--smoke-render` remains bounded to three frames.
- Renderer smoke still initializes D3D12, builds the scene path, draws frames,
  and exits without manual interaction.

## Verification Gates

Focused gate:

```powershell
cmake --preset windows-vs2026
cmake --build --preset windows-vs2026-debug --target AntApplicationTests AntSceneTests AntAssetTests AntRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandboxModeTests AntSandbox
ctest --preset windows-vs2026-debug --output-on-failure -R "AntApplicationTests|AntSceneTests|AntAssetTests|AntRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxModeTests|AntSandboxSmoke|AntSandboxRenderSmoke"
```

Full merge gate:

```powershell
cmake --build --preset windows-vs2026-debug
ctest --preset windows-vs2026-debug --output-on-failure
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl)|ID3D|IDXGI|Microsoft::WRL|HWND" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public
```

Expected: no matches.

## Definition Of Done

Milestone 4 is complete when:

- moving an actor after initial scene sync updates the draw constants or
  uniform data without rebuilding every mesh resource;
- moving the active camera updates view uniform data;
- changing a `StaticMeshComponent` mesh reference rebuilds only that primitive;
- destroying or deactivating an actor removes only that primitive from the
  render scene;
- `SceneRenderer` has an explicit per-frame `SyncWorld` path;
- renderer drawing goes through `MeshBatch` and `BasePassProcessor`;
- view and primitive uniform structs are explicit renderer data;
- D3D12 consumes the new uniform data path, not only ad hoc root constants;
- the focused and full verification gates pass.

## Non-Goals

Milestone 4 does not include:

- Mini Editor UI;
- scene hierarchy, inspector, asset browser, or editor viewport panels;
- a full material system;
- render graph or frame graph;
- GPUScene;
- Nanite, instance culling, ray tracing, or PSO precaching;
- second backend work;
- complete GPU lifetime overhaul unless paired with deferred deletion and
  frame fences.

## Follow-Up Roadmap

After this milestone:

- Milestone 5 becomes Mini Editor and Debug Tooling.
- Milestone 6 becomes RHI and Renderer Growth.
- Milestone 7 becomes Materials, Textures, Shader Binding, and Basic Lighting.
- Milestone 8 becomes Reflection, Serialization, and Script Prototype.
