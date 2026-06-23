# Module Map

Milestone 3 adds the first minimal game-runtime path while keeping Runtime organized by
large domains. Runtime modules use UE-like `Public` and `Private` boundaries,
with public headers grouped by feature instead of an extra module-name folder.
Graphics API implementations live under `RHI/Backends` instead of standing
beside broad modules such as `Core`, `GeometryCore`, or `Application`.

## Runtime

### Core

Path: `engine/Runtime/Core`

Responsibilities:

- engine name and version
- UE-like assertions through `ANT_CHECK`, `ANT_VERIFY`, and `ANT_ENSURE`
- logging categories through `ANT_LOG`, `ANT_CLOG`, and `LogCategory`
- monotonic time utilities through `PlatformTime`, `TimeSpan`, `Timeout`, and `App`
- public service headers grouped under `Misc`, `Logging`, and `HAL`
- foundational Math headers under `Core/Public/Math`, included as `Math/...`
- core scalar, vector, matrix, quaternion, transform, color, random, range,
  precision, SIMD facade, and utility math types
- no dependency on GeometryCore, rendering, scene, editor, or game modules

### GeometryCore

Path: `engine/Runtime/GeometryCore`

Responsibilities:

- advanced geometry primitives and query helpers that sit above Core Math
- collision broadphase and narrowphase helpers
- computational geometry such as convex hull, Delaunay, and exact predicates
- spatial structures such as octrees, AABB trees, spatial hash grids, and mesh
  occupancy helpers
- depends on Core
- no dependency on RenderCore, Renderer, RHI, Application, scene, editor, or game
  modules

### Application

Path: `engine/Runtime/Application`

Responsibilities:

- platform-neutral application and window interfaces
- normalized keyboard, mouse, and window events
- generic raw native message observation for systems such as DebugUI
- Windows application and window implementation for the first platform
- `EngineLoop` lifecycle: pre-init, init, per-frame tick, exit
- no renderer, RHI, D3D12, ImGui, scene, editor, or gameplay ownership

### RHI

Path: `engine/Runtime/RHI`

Responsibilities:

- API-neutral graphics contracts for devices, swap chains, command lists,
  queues, frame data, resources, formats, clear colors, and viewports
- generic indexed mesh draw packet contracts through `DrawMeshDesc`
- public headers that compile without Windows, D3D12, DXGI, WRL, or ImGui
- backend-neutral ownership boundaries consumed by renderer code

### D3D12RHI Backend

Path: `engine/Runtime/RHI/Backends/D3D12RHI`

Responsibilities:

- first RHI backend implementation for Windows Direct3D 12
- D3D12 device, DXGI factory/adapter, swap chain, RTV heap, command queue/list,
  fence, first-light pipeline, and backend-specific extension hooks
- D3D12-specific includes, COM pointers, DXGI formats, descriptor heaps, and
  native command list details

The target remains `Ant::D3D12RHI`, with public include
`D3D12RHI.h`, so consumers do not depend on the physical backend folder
layout.

### RenderCore

Path: `engine/Runtime/RenderCore`

Responsibilities:

- frame-level render helpers such as `RenderFrame` and `FrameRenderContext`
- render-facing large-world helpers such as `RenderRelativeMatrix`
- scene-free render packets such as `RenderCamera` and `RenderMesh`
- future render resources, pass helpers, and render graph foundations
- depends on Core and RHI
- does not depend on D3D12RHI, Renderer, Application, scene, editor, or gameplay

### Asset

Path: `engine/Runtime/Asset`

Responsibilities:

- CPU-side asset data that can be consumed by runtime systems
- `StaticMeshAsset` position/index data and validation
- `.antmesh` text loader for small milestone meshes
- depends on Core
- no dependency on Scene, Renderer, RenderCore, RHI, Application, editor, or
  gameplay modules

### Scene

Path: `engine/Runtime/Scene`

Responsibilities:

- minimal `World`, `Level`, `Actor`, and component lifecycle
- thin actors that own components and expose root transform facade only
- `SceneComponent` transform hierarchy and attachment constraints
- `CameraComponent` and `StaticMeshComponent` data components
- const traversal used by renderer-side scene extraction
- depends on Core
- no dependency on Renderer, RenderCore, RHI, Application, editor, or gameplay
  modules

### Renderer

Path: `engine/Runtime/Renderer`

Responsibilities:

- first-light and minimal scene drawing policy for clear, mesh draws, and
  overlay content
- `SceneRenderer` extraction from Scene components into renderer-owned resources
- `StaticMeshRenderResource` upload from CPU mesh assets to RHI buffers
- user-facing render orchestration for Sandbox
- public API that stays D3D12-free and ImGui-free
- depends publicly on Application, Core, RHI, and RenderCore
- uses Asset, Scene, D3D12RHI, and ImGui privately

Renderer private implementation may temporarily consume D3D12RHI extension hooks
for early milestones. Longer term, DebugUI and backend adapters should absorb
ImGui and native backend binding details.

### DebugUI

Status: future Runtime module

Dear ImGui is currently vendored to prove first-light overlays. Its long-term
role is DebugUI: render stats, frame overlays, profiling panels, and temporary
inspection tools. It should not become the final editor UI architecture.

When this module is introduced:

- shared debug panel content lives once;
- D3D12, Vulkan, or other graphics APIs get small DebugUI backend adapters;
- RHI backends expose native hooks only where needed;
- Application remains a generic window/message provider.

An engine-owned retained UI layer, tentatively `AntUI`, is deferred until late
phase A or phase C, after real editor workflows make the requirements concrete.

## Programs

### Sandbox

Path: `programs/Sandbox`

Responsibilities:

- first executable smoke test and runtime playground
- proves Runtime modules can be linked into a program
- runs through `EngineLoop`
- supports `--smoke` for log-only automated checks
- supports `--smoke-render` for bounded D3D12 first-light render checks
- becomes the early runtime playground before the editor exists

## Tests

Path: `tests`

Responsibilities:

- CTest-driven checks
- focused tests per Runtime module
- log-only and render smoke checks through Sandbox
- no dependency from Runtime modules back to test code
