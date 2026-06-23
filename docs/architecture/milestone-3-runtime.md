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
7. D3D12 executes `IRHICommandList::DrawMesh` for the extracted mesh.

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

Milestone 3 proves the data path, not a full material or transform pipeline.

- Mesh vertex data is position-only and packed as `float3 POSITION`.
- The D3D12 mesh shader currently writes input positions directly to
  `SV_POSITION`.
- `CameraComponent` and `StaticMeshComponent` transforms are extracted and
  tested, but they do not yet drive GPU object/world/view/projection constants.
- There is no asset manager or asset handle system; Sandbox holds the shared
  mesh asset lifetime explicitly.
- `SceneRenderer` rebuilds mesh resources when `Build` is called; it is not a
  streaming resource cache.
- Resource lifetime is conservative because `FirstLightRenderer` waits for the
  graphics queue to idle every frame.

These are deliberate Milestone 3 boundaries. The next rendering step should add
a mesh constant path before claiming camera-driven or transform-driven scene
rendering.

## Verification

The current verification surface is:

- `AntSceneTests`: actor/component lifecycle, transform hierarchy, camera and
  static mesh components, const traversal.
- `AntRendererTests`: static mesh resource upload and scene extraction/draw.
- `AntSandboxRenderSmoke`: bounded D3D12 render smoke that now requires the
  scene path log `Scene renderer built 1 static mesh draws`.
