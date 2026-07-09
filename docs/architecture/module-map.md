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
- diagnostics build gates through `ANT_DO_CHECK`, `ANT_DO_GUARD_SLOW`,
  `ANT_DO_ENSURE`, and `ANT_NO_LOGGING`
- UE-like assertions, verifies, ensures, slow guards, no-entry, no-reentry,
  no-recursion, and unimplemented guards through the `ANT_` diagnostics macros
- logging categories, registry, runtime suppression, log commands, and sinks
  through `ANT_LOG`, `ANT_CLOG`, `LogCategory`, and `LogRegistry`
- log redirector, fixed backlog, optional async queue, sink traits, structured
  log fields, verbose text formatting, and JSON-lines formatting
- handled ensure and fatal diagnostic report model, formatting, file writing,
  and stack-trace facade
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
- backend selection through `RHIBackendType`, `DeviceDesc::m_Backend`, and
  `Ant::RHI::CreateDevice`
- backend-neutral resource metadata through `RHIResourceType`, debug names,
  current `ResourceAccess`, and `ResourceTransitionDesc`
- generic indexed mesh draw packet contracts through `DrawMeshDesc`
- public headers that compile without Windows, D3D12, DXGI, WRL, or ImGui
- backend-neutral ownership boundaries consumed by renderer code

### D3D12RHI Backend

Path: `engine/Runtime/RHI/Backends/D3D12RHI`

Responsibilities:

- first RHI backend implementation for Windows Direct3D 12
- D3D12 device, DXGI factory/adapter, swap chain, RTV heap, command queue/list,
  fence, mesh pipeline, frame resources, deferred deletion, and ImGui bridge
- translation from backend-neutral `ResourceAccess` to D3D12 resource states
- queue/fence-aware release for buffers, referenced draw resources, textures,
  depth attachments, and shader-resource descriptor reuse
- D3D12-specific includes, COM pointers, DXGI formats, descriptor heaps, and
  native command list details
- registration through `Ant::D3D12::RegisterD3D12Backend`

The target remains `Ant::D3D12RHI`, with public include
`D3D12RHI.h`, so consumers do not depend on the physical backend folder
layout.

### NullRHI Backend

Path: `engine/Runtime/RHI/Backends/NullRHI`

Responsibilities:

- backend implementation with no native graphics API objects
- records and validates command-list, resource-transition, render-pass, draw,
  queue, fence, swap-chain, buffer, and texture contracts
- provides focused backend-neutral tests where hardware output is unnecessary
- registration through `Ant::NullRHI::RegisterNullBackend`
- depends on RHI only

### RenderCore

Path: `engine/Runtime/RenderCore`

Responsibilities:

- frame-level render helpers such as `RenderFrame` and `FrameRenderContext`
- explicit synchronous render-resource lifetime through `RenderResource`
- render-facing large-world helpers such as `RenderRelativeMatrix`
- scene-free render packets such as `RenderCamera` and `RenderMesh`
- frame-local render graph declarations through `RenderGraphBuilder`, typed
  imported texture/swap-chain handles, raster pass descriptors, and linear
  execution/validation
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
- `StaticMeshRenderResource` upload from CPU mesh assets to RHI buffers through
  `RenderResource` lifetime
- RenderGraph pass construction for scene, editor viewport, swap-chain, and
  DebugUI ordering
- user-facing render orchestration for Sandbox
- public API that stays D3D12-free and ImGui-free
- depends publicly on Application, Core, RHI, RenderCore, and Scene
- uses Asset and DebugUI privately
- creates devices through the backend-neutral RHI factory

Programs and backend modules own concrete backend registration. DebugUI and
backend adapters absorb ImGui and native backend binding details.

### DebugUI

Path: `engine/Runtime/DebugUI`

Responsibilities:

- reusable development-tool panel host built on Dear ImGui;
- DebugUI frame context and panel contracts consumed by Sandbox and AntEditor;
- backend bridge for initializing, handling native messages, rendering draw
  data, persisting layout settings, and exposing texture handles to ImGui;
- optional tracing hooks for diagnosing transient panel, item, and layout
  issues;
- public headers that stay free of Windows, D3D12, DXGI, WRL, and ImGui types.

DebugUI is a development-tooling layer, not the final retained editor UI
architecture. An engine-owned retained UI layer, tentatively `AntUI`, remains
deferred until real editor workflows make the requirements concrete.

## Editor

### AntEditor

Path: `engine/Editor/AntEditor`

Responsibilities:

- editor-side models for scene hierarchy, inspector, asset browser, selection,
  log views, and diagnostics reports;
- private ImGui panel adapters that present those models through DebugUI;
- diagnostics panels for log category overrides, handled ensure summaries, and
  recent fatal/ensure reports;
- viewport panel size request and image presentation for the offscreen editor
  viewport;
- public editor headers that stay model-oriented and ImGui-free;
- current target `AntEditorCore` with alias `Ant::EditorCore`.

`AntEditorCore` intentionally keeps private ImGui panel implementation inside
the target for Milestone 5. A separate `AntEditorImGui` target is deferred until
the editor panel surface grows enough to need that boundary.

## Programs

### Sandbox

Path: `programs/Sandbox`

Responsibilities:

- first executable smoke test and runtime playground
- proves Runtime modules can be linked into a program
- runs through `EngineLoop`
- supports `--smoke` for log-only automated checks
- supports `--smoke-render` for bounded D3D12 first-light render checks
- supports `--smoke-render --rhi=null` for bounded NullRHI renderer contract
  checks
- supports `--debug-ui` with `--smoke-render` to exercise the DebugUI-backed
  first-light overlay
- supports `--log-cmds` for startup log category and global verbosity commands
- writes handled ensure and fatal diagnostics reports under `Saved/Diagnostics`
- registers D3D12 on Windows and NullRHI at the program boundary
- becomes the early runtime playground before the editor exists

### AntEditor

Path: `programs/AntEditor`

Responsibilities:

- standalone mini editor executable for DebugUI and editor workflow validation;
- owns the AntEditor demo world and panel registry wiring;
- runs through `EngineLoop`;
- supports `--smoke` for log-only automated checks;
- supports `--smoke-render` for bounded render smoke checks;
- supports `--smoke-render --rhi=null` for bounded NullRHI renderer lifecycle
  checks with DebugUI disabled;
- supports `--log-cmds` for startup log category and global verbosity commands;
- writes handled ensure and fatal diagnostics reports under `Saved/Diagnostics`;
- registers D3D12 on Windows and NullRHI at the program boundary;
- validates dock layout, viewport presentation, resize behavior, and editor
  panel interactions during Milestone 5.

## Tests

Path: `tests`

Responsibilities:

- CTest-driven checks
- focused tests per Runtime module
- `AntNullRHITests` for backend-neutral RHI contract validation
- `AntRenderCoreTests` for render-resource lifecycle and render graph behavior
- `AntSandboxNullRHISmoke` for renderer frame-flow validation through NullRHI
- `AntEditorNullRHISmoke` for AntEditor renderer lifecycle validation through
  NullRHI
- log-only and render smoke checks through Sandbox and AntEditor
- no dependency from Runtime modules back to test code
