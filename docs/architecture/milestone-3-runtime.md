# Milestone 3 Runtime

Milestone 3 adds the first minimal game-runtime path: a `World` owns thin
`Actor` objects, actors own components, static mesh components reference CPU
mesh assets, and the renderer extracts those components into render resources.

The design intentionally avoids copying UE's heavier Actor shape. `Actor` is
an owner, identity, lifecycle, root-component facade, and component container.
Camera, static mesh, transform hierarchy, and rendering data live outside the
Actor object itself.

## Runtime Flow

The current end-to-end Sandbox render path is:

1. `programs/Sandbox` creates a `World`.
2. It spawns plain actors and adds `CameraComponent` / `StaticMeshComponent`.
3. `StaticMeshComponent` references a `StaticMeshAsset`; it does not own RHI
   buffers.
4. `FirstLightRenderer` receives the world through `FirstLightRendererDesc`.
5. `SceneRenderer` traverses the world through const traversal APIs and builds
   renderer-owned `StaticMeshRenderResource` objects.
6. `StaticMeshRenderResource` uploads position/index data into RHI buffers and
   exposes a borrowed `RenderMesh` draw packet.
7. `SceneRenderer` binds per-mesh `LocalToWorld` and camera `ViewProjection`
   constants through `IRHICommandList::SetMeshTransformConstants`.
8. D3D12 executes `IRHICommandList::DrawMesh` for the extracted mesh and uses
   root constants in the mesh vertex shader.

If no world is supplied, `FirstLightRenderer` keeps its internal demo mesh path
for low-level renderer smoke testing. If a world is supplied, it uses the world
scene and does not silently fall back to the internal demo mesh.

## Actor And Component Boundary

`Actor` remains intentionally small:

- name, debug label, world/handle identity
- pending-kill state
- component ownership
- root `SceneComponent` pointer
- transform facade that delegates to the root component
- lifecycle dispatch to actors and components
- typed component lookup and const traversal

Scene data belongs to components:

- `SceneComponent` stores relative transform and attachment links.
- `CameraComponent` stores perspective parameters and derives camera matrices
  from the component world transform.
- `StaticMeshComponent` stores a shared reference to a CPU `StaticMeshAsset`.

Renderer data belongs to renderer code:

- `StaticMeshRenderResource` owns RHI buffers.
- `RenderMesh` is a render packet borrowing those buffers.
- `SceneRenderer` extracts world/components into renderer-owned resources.

## Current Limitations

Milestone 3 proves the data path and the first camera-driven mesh transform
path, not a full material or renderer resource-management pipeline.

- Mesh vertex data is position-only and packed as `float3 POSITION`.
- Mesh rendering binds a minimal per-draw `LocalToWorld` plus `ViewProjection`
  constant path. It is intentionally implemented as D3D12 root constants
  through the RHI command list, not as the final uniform-buffer or
  descriptor-heap allocator.
- There is no asset manager or asset handle system; Sandbox holds the shared
  mesh asset lifetime explicitly.
- `SceneRenderer` rebuilds mesh resources when `Build` is called; it is not a
  streaming resource cache.
- Resource lifetime is conservative because `FirstLightRenderer` waits for the
  graphics queue to idle every frame.

These are deliberate Milestone 3 boundaries. The next rendering step is
Milestone 4 dynamic scene rendering: add live scene updates, renderer-owned
primitive state, explicit view and primitive uniforms, and a real per-frame
uniform allocation or binding path instead of another one-off transform
binding. See `docs/architecture/milestone-4-dynamic-scene-rendering.md`.

## Verification

The current verification surface is:

- `AntSceneTests`: actor/component lifecycle, transform hierarchy, camera and
  static mesh components, const traversal.
- `AntRenderCoreTests`: render mesh conversion into RHI mesh transform
  constants.
- `AntRendererTests`: static mesh resource upload, scene extraction, and
  per-draw mesh constants binding.
- `AntD3D12RHITests`: D3D12 private mesh transform state rejects missing or
  non-finite constants.
- `AntSandboxRenderSmoke`: bounded D3D12 render smoke that now requires the
  scene path log `Scene renderer built 1 static mesh draws`.
