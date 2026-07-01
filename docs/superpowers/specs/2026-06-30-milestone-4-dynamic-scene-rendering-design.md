# Milestone 4 Dynamic Scene Rendering Design

## Goal

Milestone 4 turns the Milestone 3 one-shot world snapshot into a live renderer scene. World changes after the initial build must reach rendering without rebuilding every mesh resource.

## Architecture

Copy UE's boundary shape, not its production machinery:

```text
Scene component revisions
  -> SceneRenderer::SyncWorld
  -> RenderScene / RenderPrimitive
  -> ViewUniformData / PrimitiveUniformData
  -> MeshBatch
  -> BasePassProcessor
  -> RHI mesh uniform binding + DrawMesh
```

`Scene` remains renderer-free. Components expose generic revisions for transform and static mesh identity. `Renderer` owns uploaded resources, primitive ids, cached current and previous transforms, dirty flags, and per-sync removal state.

## Scope

Implement:

- transform revision on `SceneComponent`;
- static mesh revision on `StaticMeshComponent`;
- renderer-owned `RenderScene` and `RenderPrimitive` cache keyed by actor and component handles;
- `SceneRenderer::SyncWorld` as the per-frame world synchronization entry point;
- transform-only sync without mesh buffer rebuild;
- mesh asset changes rebuilding only the affected primitive;
- inactive, removed, or missing components removing only their primitive;
- explicit `ViewUniformData` and `PrimitiveUniformData`;
- `MeshBatch` plus `BasePassProcessor` as the mesh pass boundary;
- backend-neutral mesh uniform binding in RHI;
- D3D12 consuming view and primitive uniform data while preserving row-vector `mul(vector, matrix)` math;
- Sandbox actor-handle retention and bounded dynamic smoke rendering.

## Non-Goals

Do not add UE's render-thread command queue, packed primitive arrays, GPUScene, Nanite, Lumen, material system, render graph, PSO precaching, instance culling, ray tracing, editor selection, reflection captures, or a full GPU lifetime overhaul.

## Data Model

`RenderPrimitiveKey` stores `ActorHandle` and `ComponentHandle`.

`RenderPrimitiveId` stores index and generation.

`RenderPrimitive` stores stable key/id, static mesh asset identity, `StaticMeshRenderResource`, current and previous local-to-world matrices, cached transform revision, cached static mesh revision, dirty flags, and last-seen sync serial.

`ViewUniformData` stores view, projection, view-projection, previous view-projection, camera world position, viewport size, and temporal jitter.

`PrimitiveUniformData` stores local-to-world, previous local-to-world, primitive id, conservative bounds, and primitive flags.

`MeshBatch` stores a borrowed `RenderMesh`, primitive id, primitive uniform data pointer, base-pass flag, and optional debug label.

## Runtime Flow

`SceneRenderer::Build(device, world)` resets state and calls `SyncWorld(device, world)`.

`SceneRenderer::SyncWorld(device, world)` scans active camera and static mesh components. New mesh components allocate a `RenderPrimitive` and upload mesh buffers. Transform revision changes update only matrices. Static mesh revision changes rebuild only that primitive resource. Unseen primitives are removed after the scan.

`SceneRenderer::Draw(commandList)` gathers base-pass mesh batches from `RenderScene`, builds view and primitive uniform data, and submits each batch through `BasePassProcessor`.

`FirstLightRenderer::RenderFrame` calls `SyncWorld` before drawing when a world is attached.

## Testing

Use TDD for each layer:

- `AntSceneTests`: revisions advance only on meaningful changes.
- `AntRendererTests`: `SyncWorld` adds, updates, rebuilds, and removes primitives without broad rebuilds.
- `AntRenderCoreTests`: uniform data and `MeshBatch` validation.
- `AntRHITests`: generic mesh uniform binding API.
- `AntD3D12RHITests`: D3D12 uniform state validation.
- `AntSandboxModeTests` and smoke render: dynamic scene remains bounded.

## Verification

Run focused gates first:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntSceneTests AntAssetTests AntRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandboxModeTests AntSandbox
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntApplicationTests|AntSceneTests|AntAssetTests|AntRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxModeTests|AntSandboxSmoke|AntSandboxRenderSmoke"
```

Then run the full merge gate when focused gates pass:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```
