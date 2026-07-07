# Milestone 6 RHI And Renderer Growth

Milestone 6 turns the current D3D12-first renderer into a backend-neutral
renderer foundation. The goal is to move closer to the useful Unreal Engine 5.8
shape while keeping AntEngine small, testable, and direct.

This milestone is not a Vulkan milestone. The second backend target is
`NullRHI`, because it proves the RHI contract without pulling in Vulkan
swap-chain, descriptor, shader-toolchain, and barrier complexity before the
engine boundary is ready.

The goal is not to import UE's complete RHI, RDG, legacy platform matrix,
feature-level fallback layers, shader-parameter macro system, or historical
compatibility paths. The goal is to align AntEngine with the UE boundaries that
make renderer code backend-neutral and resource lifetime explicit.

## Goal

Milestone 6 is complete when Renderer and RenderCore can build and execute the
same scene-rendering flow through backend-neutral RHI contracts, D3D12 remains
the real graphics backend, and NullRHI can validate command recording,
resource lifetime, render-pass ordering, and draw submission without native
graphics API objects.

The practical result should be:

- Renderer no longer includes or links `D3D12RHI` directly.
- RHI device creation goes through a small backend factory.
- Render resources have explicit initialization and release state.
- RHI resources have backend-neutral access states and transitions.
- The editor viewport path is expressed as a small render graph or frame graph.
- NullRHI exercises the same Renderer and RenderCore contracts as D3D12 where
  hardware output is not required.

## UE Reference Shape

The UE 5.8 reference systems are:

- `FDynamicRHI`, `FRHICommandList`, `FRHIResource`, `FRHITexture`, and
  `FRHIBuffer` define the backend-neutral RHI contract.
- `FRenderResource`, `InitRHI`, `ReleaseRHI`, `BeginInitResource`, and
  `BeginReleaseResource` separate CPU-side render resources from RHI objects.
- `ERHIAccess` and `FRHITransitionInfo` express resource access and transitions
  before D3D12, Vulkan, or another backend translates them.
- `FRDGBuilder`, `FRDGPass`, `FRDGTexture`, and `FRDGBuffer` let renderer code
  declare passes and resources while the graph owns dependencies, barriers,
  lifetimes, validation, and execution.
- UE's null backend lives in the `NullDrv` module and provides a real dynamic
  RHI boundary for running without a graphics driver.

AntEngine should copy these boundaries, not their full production weight.
AntEngine's `NullRHI` intentionally does more validation than UE `NullDrv`:
its backend-module boundary follows UE's shape, while its command-list,
resource, and pass-order checks borrow the spirit of UE RHI validation and RDG
validation instead of copying UE's no-op null backend behavior.

## Current Baseline

Milestone 4 and Milestone 5 already landed useful pieces:

- `SceneRenderer::SyncWorld` mirrors `Scene` components into renderer-owned
  `RenderScene` primitives.
- `ViewUniformData`, `PrimitiveUniformData`, `RenderMesh`, `MeshBatch`, and
  `BasePassProcessor` provide the first RenderCore-to-RHI draw path.
- D3D12 has command submission, frame resource rings, transient uniform upload,
  texture render passes, depth buffers, deferred deletion, and render-target
  state tracking.
- DebugUI owns the Dear ImGui lifecycle, and AntEditor renders the scene into
  an offscreen RHI texture before presenting it through the swap-chain UI pass.

Milestone 6 has now landed the backend-neutral renderer foundation:

- `RHIBackendType`, `DeviceDesc::m_Backend`, and `Ant::RHI::CreateDevice`
  select devices through a small RHI factory.
- D3D12 device creation is behind `Ant::D3D12::RegisterD3D12Backend`.
- `AntRenderer` no longer links `Ant::D3D12RHI` or includes `D3D12RHI.h`.
- Sandbox and AntEditor register D3D12 at the program boundary.
- `AntNullRHI` builds as a normal backend target with focused contract tests.
- the legacy D3D12 first-light triangle extension has been removed from the
  normal renderer/backend public path.
- `RenderResource` provides explicit synchronous render-resource lifetime.
- `StaticMeshRenderResource` uses that lifecycle while preserving deterministic
  rebuild failure behavior.
- RHI resources expose backend-neutral type, debug name, current access, and
  transition contracts.
- D3D12 and NullRHI implement the transition API; D3D12 texture/depth/SRV
  release is queue/fence-aware where the current renderer needs it.
- `RenderGraphBuilder` owns the linear scene, editor viewport, swap-chain, and
  DebugUI pass order.
- Sandbox and AntEditor can run bounded renderer frame flow through NullRHI with
  `--smoke-render --rhi=null`.

## Target Runtime Flow

Milestone 6 should end with this flow:

```text
Application / Program
  Backend selection: Default, D3D12, or Null
    |
    v
RHI
  CreateDevice(DeviceDesc)
  IRHIDevice / IRHICommandList / IRHICommandQueue
  IRHIResource metadata
  ResourceAccess / TransitionDesc
    |
    v
RenderCore
  RenderResource
  RenderGraphBuilder
  imported swap-chain and texture resources
  pass declarations and validation
    |
    v
Renderer
  FirstLightRenderer orchestration
  SceneRenderer adds base pass work
  DebugUI adds overlay pass work
    |
    v
Backends
  D3D12RHI executes real GPU commands
  NullRHI records and validates command intent
```

## Development Rules

Milestone 6 touches architecture boundaries. Follow these project rules during
all implementation work.

### Module Boundaries

- Public `RHI`, `RenderCore`, `Renderer`, `DebugUI`, `Scene`, and `Application`
  headers must not include Windows, D3D12, DXGI, WRL, Vulkan, or ImGui headers.
- `Renderer` must not link `Ant::D3D12RHI`, `Ant::NullRHI`, or future concrete
  backend targets. Backend choice belongs in RHI creation code and programs.
- `RenderCore` may depend on `Core` and `RHI`; it must not depend on Renderer,
  Scene, DebugUI, D3D12RHI, NullRHI, Application, editor, or programs.
- `Scene` remains renderer-free. It exposes component data and revisions, not
  render resources, graph resources, or RHI handles.
- `DebugUI` keeps Dear ImGui and backend bridge code private. Public DebugUI
  types may carry backend-neutral texture view handles, but not ImGui or D3D12
  native handles.
- Backend implementations live under `engine/Runtime/RHI/Backends`.

### Naming And Style

- Use the root namespace `Ant`.
- Add module namespaces that match existing names, such as `Ant::RHI`,
  `Ant::Render`, `Ant::D3D12`, and `Ant::DebugUI`.
- Types use `PascalCase`.
- Functions and methods use `PascalCase`.
- Local variables use `camelCase`.
- Member variables use `m_`.
- Static variables use `s_`.
- Global variables use `g_`.
- Boolean variables may use a `b` marker, such as `bIsVisible` or
  `m_bInitialized`.
- Engine macros use the `ANT_` prefix.
- Log categories use the `Log` prefix and the existing logging macros.
- Files should match the primary concept in the file.

### CMake And Source Layout

- Keep the project C++20-only and CMake-driven.
- Keep one CMake target per module or backend.
- Keep `Public` headers API-clean and put native implementation details in
  `Private`.
- Add `AntNullRHI` as a backend target under
  `engine/Runtime/RHI/Backends/NullRHI`.
- NullRHI should be available on all platforms that build RHI.
- D3D12RHI should remain Windows-only.
- Do not hand-edit or commit generated `.slnx`, `.vcxproj`, or build outputs.

### Testing Discipline

- Every public contract change needs a focused test.
- Prefer backend contract tests on NullRHI when hardware output is unnecessary.
- Keep D3D12 tests for native resource lifetime, descriptor, barrier, and
  command-submission behavior.
- Keep smoke tests bounded and command-line driven.
- Use the explicit CMake path
  `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` when validating the Visual
  Studio 2026 preset on this machine.
- Treat `out/build/windows-vs2026/CMakeFiles/generate.stamp` access-denied
  failures as environment noise until an unsandboxed rerun proves otherwise.

### UE Convergence Rules

- Borrow UE boundaries and terminology when they clarify long-term direction.
- Do not copy UE source.
- Do not reproduce UE systems whose complexity exists for historical
  compatibility, multi-platform scale, or advanced renderer features that
  AntEngine does not yet have.
- When in doubt, prefer the smallest explicit contract that can be validated
  by tests and exercised by both D3D12RHI and NullRHI.

## Workstream 1: Backend Factory And NullRHI

Status: landed. Backend selection moved out of
Renderer, D3D12 registration moved to programs, and NullRHI provides the first
backend contract test surface.

Add or update:

- `engine/Runtime/RHI/Public/RHIBackend.h`
- `engine/Runtime/RHI/Private/RHIBackend.cpp`
- `engine/Runtime/RHI/Backends/NullRHI/CMakeLists.txt`
- `engine/Runtime/RHI/Backends/NullRHI/Public/NullRHI.h`
- `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- `engine/Runtime/RHI/Backends/D3D12RHI/Public/D3D12RHI.h`
- `engine/Runtime/Renderer/CMakeLists.txt`
- `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- `programs/Sandbox/src/Main.cpp`
- `programs/AntEditor/src/Main.cpp`
- top-level `CMakeLists.txt`
- `tests/CMakeLists.txt`
- `tests/RHI/NullRHITests.cpp`

Core behavior:

- introduce `RHIBackendType` with at least `Default`, `D3D12`, and `Null`;
- extend `DeviceDesc` with backend selection;
- expose a backend-neutral `CreateDevice(const DeviceDesc&)`;
- keep D3D12 device creation behind the D3D12 backend registration path;
- remove `#include "D3D12RHI.h"` from Renderer implementation files;
- remove the `Ant::D3D12RHI` link from `AntRenderer`;
- delete or quarantine the legacy D3D12 first-light triangle extension from
  the normal renderer path;
- implement NullRHI device, swap-chain, command-list, queue, buffer, and
  texture classes that record and validate command intent.

NullRHI should validate:

- command lists must begin before recording commands;
- render passes cannot be nested;
- draw calls require an active render pass;
- submitted command lists must be ended before queue execution;
- fence values and present counts advance predictably;
- invalid buffers, textures, pass descriptions, and draw packets fail loudly.

NullRHI now validates resource access transitions through the public Workstream
4 contract.

## Workstream 2: RenderResource Lifetime

Status: landed.

Introduce a lightweight RenderCore resource lifecycle inspired by UE's
`FRenderResource`.

Add or update:

- `engine/Runtime/RenderCore/Public/RenderResource.h`
- `engine/Runtime/RenderCore/Private/RenderResource.cpp`
- `engine/Runtime/Renderer/Public/StaticMeshRenderResource.h`
- `engine/Runtime/Renderer/Private/StaticMeshRenderResource.cpp`
- `engine/Runtime/Renderer/Private/RenderScene.cpp`
- `tests/RenderCore/RenderResourceTests.cpp`
- `tests/Renderer/StaticMeshRenderResourceTests.cpp`

Core behavior:

- provide explicit states such as `Uninitialized`, `Initialized`, and
  `Released`;
- expose `InitResource(IRHIDevice&)`, `ReleaseResource()`, `IsInitialized()`,
  and debug-name accessors;
- let derived resources implement `InitRHI(IRHIDevice&)` and `ReleaseRHI()`;
- keep `StaticMeshRenderResource` responsible for CPU mesh packing and RHI
  buffer creation, but route its lifetime through `RenderResource`;
- ensure repeated init, failed init, reset, and release paths are deterministic;
- keep ownership simple with `std::unique_ptr` until a real shared-resource
  manager is needed.

This is not a render thread system. `BeginInitResource` and asynchronous
release should remain deferred until AntEngine has an actual render-thread
queue that needs them.

## Workstream 3: RHI Resource Metadata And Deferred Release

Status: landed for the resource metadata and current renderer lifetime needs.
D3D12 buffer, draw-resource, texture, depth, and texture SRV descriptor release
paths now share queue/fence-aware ownership where resources can be referenced by
submitted command lists. Swap-chain resize remains conservatively idle-synced.

Move common GPU lifetime rules into RHI contracts while keeping native release
implementation inside each backend.

Add or update:

- `engine/Runtime/RHI/Public/RHIResource.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Buffer.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12DeferredDeletionQueue.*`
- `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- `tests/RHI/RHITests.cpp`
- `tests/RHI/D3D12DeferredDeletionQueueTests.cpp`
- `tests/RHI/D3D12LifetimeSourceTests.cpp`

Core behavior:

- expose resource type and debug name through `IRHIResource`;
- define queue-side lifetime rules for resources referenced by a submitted
  command list;
- keep D3D12 COM-object deferred deletion private to D3D12RHI;
- make texture, buffer, render-target, depth, and descriptor release paths
  consistent within D3D12RHI;
- allow old editor viewport textures to be released by fence-aware deferred
  release instead of requiring an immediate idle wait where possible;
- keep shutdown and swap-chain resize conservative until fence ownership is
  proven by tests.

Current D3D12 already has deferred deletion, draw-resource keepalive, texture
render-pass state tracking, depth buffers, and descriptor release paths. This
workstream should lift the shared metadata/lifetime rules into the public RHI
contract instead of rebuilding those D3D12 internals from scratch.

## Workstream 4: ResourceAccess And Transitions

Status: landed.

Add the smallest backend-neutral access model needed by current renderer work.

Add or update:

- `engine/Runtime/RHI/Public/RHIResource.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Public/RHIFrame.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.*`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.*`
- `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- `tests/RHI/RHITests.cpp`
- `tests/RHI/D3D12RenderPassSourceTests.cpp`
- `tests/RHI/D3D12TextureSourceTests.cpp`

Initial `ResourceAccess` values:

- `Unknown`
- `Present`
- `RenderTarget`
- `DepthWrite`
- `ShaderResource`
- `VertexOrIndexBuffer`
- `CopySource`
- `CopyDest`

Core behavior:

- add `Transition(const ResourceTransitionDesc&)` or an equivalent command-list
  API;
- let D3D12 translate access values to `D3D12_RESOURCE_STATES`;
- let NullRHI record transitions and validate impossible transitions;
- move texture render-pass state changes toward the explicit transition API;
- keep swap-chain present transitions backend-owned until imported back-buffer
  graph resources are introduced.

This workstream should land before the render graph migration. The graph should
consume explicit access/transition contracts instead of reverse-engineering the
current D3D12 texture render-pass helper state.

## Workstream 5: Small Render Graph

Status: landed as a frame-local linear graph.

Add a minimal RenderCore graph that can express the current frame flow without
copying the full UE RDG system.

Add or update:

- `engine/Runtime/RenderCore/Public/RenderGraph.h`
- `engine/Runtime/RenderCore/Public/RenderGraphBuilder.h`
- `engine/Runtime/RenderCore/Public/RenderGraphResource.h`
- `engine/Runtime/RenderCore/Public/RenderGraphPass.h`
- `engine/Runtime/RenderCore/Private/RenderGraph*.cpp`
- `engine/Runtime/Renderer/Public/SceneRenderer.h`
- `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- `tests/RenderCore/RenderGraphTests.cpp`
- `tests/Renderer/FirstLightRendererLifetimeTests.cpp`

First version behavior:

- graph builder is frame-local and stack-owned;
- graph resources use typed handles, not raw backend handles;
- external swap-chain and texture resources can be imported;
- raster passes declare color target, optional depth target, reads, writes,
  name, flags, and execute lambda;
- graph compile is linear and deterministic;
- graph execution inserts transitions before pass execution;
- pass execution calls the existing RHI render-pass and draw APIs;
- validation catches missing targets, duplicate invalid handles, nested graph
  execution, unused required resources, and invalid pass ordering.
- the first graph migration covers the base scene pass, the offscreen editor
  viewport texture pass, and the swap-chain UI/debug pass.

The graph may support dead-pass culling later, but the first version should
execute declared passes in order unless a pass is explicitly disabled.

## Workstream 6: Renderer And DebugUI Integration

Status: landed.

Move the editor viewport and swap-chain composition path onto the new graph.

Add or update:

- `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- `engine/Runtime/Renderer/Public/SceneRenderer.h`
- `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- `engine/Runtime/DebugUI/Public/DebugUIFrame.h`
- `engine/Runtime/DebugUI/Public/DebugUISystem.h`
- `engine/Runtime/DebugUI/Private/D3D12DebugUIBackend.cpp`
- `programs/Sandbox/src/Main.cpp`
- `programs/AntEditor/src/AntEditorRunMode.h`

Target frame flow:

```text
Begin command list
  Create RenderGraphBuilder
  Import swap-chain back buffer
  Import or create editor viewport texture
  Add editor scene base pass when a viewport texture is active
  Add swap-chain scene base pass when drawing directly to the window
  Add DebugUI pass when DebugUI is initialized
  Execute graph
End command list
Submit
Present
```

Required behavior:

- `SceneRenderer` gains an `AddBasePass` or equivalent graph-building entry
  while the direct `Draw(IRHICommandList&)` path can remain temporarily as an
  adapter during migration;
- DebugUI rendering becomes an explicit graph pass or a clearly isolated final
  RHI pass with equivalent ordering guarantees;
- DebugUI texture/image IDs remain backend-neutral at public boundaries;
- NullRHI can run renderer smoke paths without requiring Dear ImGui or a real
  swap-chain image, and AntEditor disables DebugUI for its NullRHI smoke;
- D3D12 still renders the same Sandbox and AntEditor smoke paths.

## Workstream 7: Documentation And Module Map

Status: landed with the M6 code changes.

Update architecture docs when the code lands.

Add or update:

- `docs/architecture/module-map.md`
- `docs/architecture/milestone-6-rhi-renderer-growth.md`
- `docs/build.md` if new CMake options or smoke modes are added
- `README.md` if the default backend or smoke commands change

Required updates:

- add NullRHI to the module map;
- update Renderer responsibilities after it no longer links concrete backends;
- document backend selection options;
- document NullRHI test and smoke usage;
- keep verification gates current with CTest target names.

Current documentation distinguishes the historical WS1 focused gate from the
full M6 merge gate. `AntNullRHITests`, `AntSandboxNullRHISmoke`, and
`AntEditorNullRHISmoke` are now part of the normal focused validation set.

## Verification Gates

Focused validation for this milestone should use the Visual Studio 2026 preset
and the explicit CMake path on this machine:

Post-WS1 focused gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntNullRHITests AntD3D12RHITests AntRendererTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntNullRHITests|AntD3D12RHITests|AntRendererTests|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Full milestone gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntDebugUITests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntApplicationTests|AntAssetTests|AntSceneTests|AntRHITests|AntNullRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntDebugUITests|AntEditorTests|AntSandboxModeTests|AntSandboxSmoke|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntSandboxDebugUISmoke|AntSandboxRenderStress|AntEditorSmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Editor/AntEditor/Public
```

Renderer concrete-backend check:

```powershell
rg -n "D3D12RHI|NullRHI|CreateD3D12Device|CreateNullDevice|GetFirstLightD3D12Device|Ant::D3D12RHI|Ant::NullRHI|ID3D|IDXGI|Vk[A-Z]" engine/Runtime/Renderer/CMakeLists.txt engine/Runtime/Renderer/Public engine/Runtime/Renderer/Private
```

Expected: no matches, except historical notes in tests if a test intentionally
verifies that the dependency was removed.

Full merge gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

## Definition Of Done

Milestone 6 is complete when:

- `AntRenderer` does not link `Ant::D3D12RHI`, `Ant::NullRHI`, or another
  concrete backend; (done in WS1)
- Renderer implementation files do not include backend public headers; (done
  in WS1)
- D3D12 device creation goes through backend-neutral RHI creation; (done in
  WS1)
- NullRHI builds on the normal project path and has focused tests; (done in
  WS1)
- NullRHI validates command-list, render-pass, queue, fence, swap-chain,
  buffer, texture, and draw contract behavior; (initial coverage done in WS1)
- `StaticMeshRenderResource` and future render resources use an explicit
  RenderCore resource lifecycle;
- render resource tests cover double init, double release, failed init, and
  deterministic replacement/release behavior;
- RHI resources expose backend-neutral metadata needed for validation and debug
  names;
- D3D12 buffer, texture, descriptor, and referenced draw-resource release paths
  follow queue/fence-aware release rules;
- a backend-neutral resource access and transition API exists and is tested;
- D3D12 transitions are driven by the new access model for texture render
  passes at minimum;
- a small RenderCore graph owns the editor scene texture and swap-chain frame
  pass order;
- DebugUI is ordered through the graph as the swap-chain final pass;
- Sandbox and AntEditor smoke tests still pass through D3D12;
- `AntSandboxNullRHISmoke` and `AntEditorNullRHISmoke` prove the same renderer
  frame flow can be recorded without D3D12;
- public boundary checks and full verification gates pass.

## Non-Goals

Milestone 6 does not include:

- VulkanRHI implementation;
- a full UE Render Dependency Graph clone;
- RHI thread, render thread, or parallel command-list translation;
- async compute;
- multi-GPU masks or cross-GPU transfers;
- split barriers;
- transient aliasing allocator;
- bindless descriptor systems;
- pipeline state object precaching;
- GPUScene, Nanite, Lumen, virtual shadow maps, ray tracing, or path tracing;
- full material system;
- shader parameter macro reflection;
- reference-counted lifetime-extension system equivalent to UE's production
  RHI resource lifetime machinery.

## Follow-Up Roadmap

After this milestone:

- VulkanRHI becomes a viable future backend because Renderer and RenderCore no
  longer depend on D3D12 details.
- Milestone 7 grows material, texture, shader binding, and the first lighting
  path on top of graph resources and explicit access states.
- A later renderer milestone can add resource pooling, graph pass culling,
  graph trace dumps, copy passes, compute passes, and transient resource
  allocation after the small graph is proven by tests.
- Reflection, serialization, and scripting move to Milestone 8, after the
  renderer can carry real material and texture data.
