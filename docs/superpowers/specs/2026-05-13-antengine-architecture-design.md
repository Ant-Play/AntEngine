# AntEngine Architecture Design

Date: 2026-05-13
Status: Initial approved direction
Reference engine: `D:\Epic\ue5\UE_5.7`
Workspace: `G:\AntEngine`

## 1. Purpose

AntEngine is a personal C++ game engine that learns from Unreal Engine's module
boundaries while staying small enough to build iteratively. The first usable
goal is not to clone UE. The first goal is a fast-moving engine that can run a
small game prototype, show pixels through a D3D12 renderer, expose useful ImGui
tools, and leave clean upgrade paths for RHI, reflection, scripting, editor
workflows, and advanced rendering.

The long-term direction is:

1. B: Build a small usable game engine first.
2. A: Grow into a modern rendering engine with a proper RHI and renderer.
3. C: Add UE-style architecture where it provides long-term value.

The current project is in phase B. Dear ImGui is useful now as a debug and
development UI tool, but a UE-style retained editor UI should wait until late
phase A or phase C, when editor requirements are concrete enough to justify it.

## 2. Non-Goals For The First Version

The first version will not implement a full UE clone. These systems are deferred:

- Full UObject/UHT-style reflection and generated code.
- Blueprint-like visual scripting.
- Full editor ecosystem with content browser, material editor, level editor,
  cooking, and marketplace-style tooling.
- Nanite, Lumen, virtual shadow maps, path tracing, or similar advanced renderers.
- Multi-platform RHI backend matrix.
- Full package/cook/asset registry system.
- Build-system replacement similar to UnrealBuildTool.

The design should keep routes open for these systems, but not pay their full
complexity cost at the beginning.

## 3. Guiding Principles

- Build visible software early: window, loop, input, D3D12 clear, triangle,
  mesh, camera, and ImGui overlay.
- Keep Runtime, Editor, Programs, and third-party code separated.
- Treat module boundaries as architecture, not just folders.
- Prefer C++20 features where they simplify ownership, APIs, or correctness.
- Prefer explicit ownership and handles over informal raw pointer ownership.
- Keep text assets and docs friendly to Git diffs and AI tools.
- Make every milestone buildable and testable.
- Borrow ideas from UE, not unnecessary weight.

## 4. Technology Choices

- Language: C++20.
- Build system: CMake.
- Primary IDE/toolchain: Visual Studio installed under `D:\VS2026`.
- First platform: Windows.
- First graphics API: Direct3D 12.
- Long-term graphics shape: RHI with multiple backends.
- Debug/development UI: Dear ImGui with docking, isolated behind a future
  DebugUI module.
- Long-term editor UI: evaluate an engine-owned retained UI layer in late phase
  A or phase C. Do not build a Slate-like system during the current phase B
  runtime work.
- Tests: doctest or Catch2; doctest is preferred for the earliest phase because
  it is lightweight.
- Dependencies: start minimal. Prefer CMake-friendly vendored or package-managed
  dependencies only when they remove real risk.

## 5. Repository Shape

Initial repository layout:

```text
AntEngine/
  CMakeLists.txt
  CMakePresets.json
  README.md
  cmake/
  docs/
    architecture/
    adr/
    superpowers/
      specs/
      plans/
  engine/
    Runtime/
      Core/
      Math/
      Application/
      RHI/
        Backends/
          D3D12RHI/
      RenderCore/
      Renderer/
      DebugUI/
      Asset/
      Scene/
      GameFramework/
    Editor/
      AntEditor/
  programs/
    Sandbox/
    AssetTool/
  tests/
  third_party/
  tools/
```

The project should begin with a smaller subset of this tree, then add modules as
they become useful. Empty architecture folders are allowed only when they carry a
short README or are created as part of a concrete milestone.

## 6. Module Boundaries

### Runtime/Core

`Core` contains the lowest-level engine services:

- compiler and platform detection
- basic types
- assertions
- logging
- file and path helpers
- time utilities
- low-level memory helpers
- result/error primitives
- module startup/shutdown hooks

`Core` must not depend on rendering, scene, asset, editor, or game framework
modules.

### Runtime/Math

`Math` contains engine math types and functions. It starts small and uses full
type names:

- `Vector2`
- `Vector3`
- `Vector4`
- `Matrix3x3`
- `Matrix4x4`
- `Quaternion`
- `Transform`

The first implementation should be simple, tested, and readable. Later, the
module can absorb UE-style math behavior and API ideas. Direct source copying
from UE must be avoided unless licensing has been explicitly reviewed.

### Runtime/Application

`Application` owns platform-facing application behavior:

- window creation
- message pump
- input events
- main loop integration
- high-level application lifetime

It should not own renderer logic. The renderer consumes window/swapchain
integration through RHI-facing abstractions.

### Runtime/RHI

`RHI` defines the graphics API boundary. The first backend is D3D12, but renderer
code should be written against RHI concepts from the start.

Initial RHI concepts:

- `RHIDevice`
- `RHISwapChain`
- `RHICommandQueue`
- `RHICommandList`
- `RHIBuffer`
- `RHITexture`
- `RHIShader`
- `RHIPipelineState`
- `RHIDescriptor`
- `RHIFence`

The first RHI should stay deliberately small. It exists to prevent D3D12 details
from leaking into `Renderer`, not to model every graphics API feature.

### Runtime/RHI/Backends/D3D12RHI

`D3D12RHI` implements the first RHI backend. It lives physically under
`Runtime/RHI/Backends` because it is a graphics API implementation detail, not a
top-level runtime domain like `Core`, `Math`, or `Application`:

- device creation
- debug layer setup
- swapchain creation
- command queue/list/allocator management
- descriptor heap management
- resource creation
- fence synchronization
- deferred deletion of GPU resources

D3D12-specific types should use the `D3D12` prefix, for example `D3D12Device`
and `D3D12Texture`.

The build target and public include namespace remain `Ant::D3D12RHI` and
`<Ant/D3D12RHI/D3D12RHI.h>`. This keeps consumers independent from the physical
folder layout while preserving the backend's identity.

### Runtime/RenderCore

`RenderCore` contains render infrastructure above RHI:

- shader compilation/loading
- render resources
- frame context
- render pass helpers
- eventual frame graph/render graph foundation

It may depend on `RHI`, `Core`, and `Math`. It should not depend on gameplay
objects directly.

Shader source naming is owned by Ant rather than inherited from UE. Use `.ash`
for Ant Shader Header include/library files and `.asf` for Ant Shader File
entry/source files. `RenderCore` should treat both as source text assets: load
the string, resolve Ant virtual includes, assemble backend-specific HLSL, and
hand the final generated string to DXC or another shader compiler. This keeps
the persisted source layer ready for future material-system code generation
without pretending that Ant shader files are raw UE `.ush` / `.usf` files.

### Runtime/Renderer

`Renderer` contains scene drawing policy:

- clear screen
- triangle
- mesh pass
- camera constants
- material binding
- basic lighting later
- debug rendering later

`Renderer` should depend on `RenderCore`, `RHI`, `Scene`, `Math`, and `Core`, but
it should not use D3D12 objects directly.

### Runtime/Asset

`Asset` owns file-backed resource identity and loading:

- asset IDs
- asset handles
- resource cache
- texture/mesh/shader loading path
- metadata files
- hot reload later

The first version can load simple files directly. A full UE-like package system
is deferred.

### Runtime/Scene

`Scene` owns runtime world state:

- `World`
- `Entity`
- `Component`
- `TransformComponent`
- scene lifetime
- ticking

The first version should prefer a simple entity/component model with handles.
This leaves room for a stronger ECS or UE-style object model later.

### Runtime/GameFramework

`GameFramework` provides gameplay convenience types above `Scene`:

- game instance
- game mode
- pawn-like object
- controller-like object
- camera controller

This layer is useful, but it should not be allowed to pollute `Core`, `Math`,
`RHI`, or `Application`.

### Runtime/DebugUI

`DebugUI` is a future runtime-facing debug interface, not the final editor UI.
Its job is to own Dear ImGui lifecycle and backend binding for overlays,
profiling panels, render stats, and temporary inspection tools.

Dear ImGui should stay confined to `DebugUI` and backend glue:

- shared debug panel and overlay content should live once;
- D3D12, Vulkan, or other graphics APIs get small DebugUI backend adapters;
- RHI backends expose native hooks only where needed;
- `Application` stays generic and only forwards raw native messages;
- `Renderer` does not become the owner of ImGui concepts.

Milestone 2 uses ImGui directly enough to prove first-light rendering. A later
cleanup may move that integration into `Runtime/DebugUI` before a second RHI
backend is added.

### Editor/AntEditor

The first editor may prototype panels with Dear ImGui, but the core editor
model must not be tied to ImGui widgets. Editor data such as selection,
commands, undo transactions, asset identities, and details inspection should be
engine-owned.

An engine-owned retained UI layer, tentatively `AntUI`, is deferred until late
phase A or phase C. It becomes worth designing when AntEngine has enough real
editor workflows to evaluate against:

- docking shell
- viewport
- log console
- entity hierarchy
- inspector
- asset browser prototype

Editor modules can depend on Runtime modules. Runtime modules must not depend on
Editor modules.

### Programs

Programs are standalone executables:

- `Sandbox`: first game/runtime testbed.
- `AssetTool`: later command-line importer/converter.

The first program is `Sandbox`.

## 7. Naming And Style

### Namespaces

The root namespace is `Ant`.

Module namespaces:

```cpp
namespace Ant::Core {}
namespace Ant::Math {}
namespace Ant::Application {}
namespace Ant::RHI {}
namespace Ant::D3D12 {}
namespace Ant::Render {}
namespace Ant::DebugUI {}
namespace Ant::Asset {}
namespace Ant::Scene {}
namespace Ant::Game {}
namespace Ant::Editor {}
```

### Types

Types use `PascalCase`.

```cpp
class Window;
class EngineLoop;
class RenderDevice;
class ShaderCompiler;
class TransformComponent;
```

Interfaces use an `I` prefix where the abstraction is intentionally polymorphic.

```cpp
class IWindow;
class IRHIDevice;
class IRHICommandList;
class IAssetLoader;
```

Descriptions/configuration structs use `Desc`.

```cpp
struct WindowDesc;
struct BufferDesc;
struct TextureDesc;
```

Handles use `Handle`.

```cpp
struct ObjectHandle;
template <typename T>
class AssetHandle;
```

### Functions

Functions and methods use `PascalCase`.

```cpp
CreateWindow();
BeginFrame();
EndFrame();
LoadTexture();
SetPosition();
GetWorld();
IsValid();
```

### Variables

Local variables use `camelCase`.

```cpp
auto frameIndex = swapChain.GetCurrentFrameIndex();
```

Member variables use `m_`.

```cpp
std::string m_Title;
uint32_t m_Width = 0;
```

Static variables use `s_`.

```cpp
static uint32_t s_WindowCount;
```

Global variables use `g_`.

```cpp
Logger* g_Logger = nullptr;
Engine* g_Engine = nullptr;
IRHIDevice* g_RHIDevice = nullptr;
```

Boolean variables may use a `b` marker before the meaningful name.

```cpp
bool bIsVisible = false;
bool m_bInitialized = false;
static bool s_bHasFocus = false;
bool g_bIsRunning = false;
```

Log categories are an intentional UE-style exception to static/global variable
prefixes. Category names use the `Log` prefix and are declared or defined
through logging macros:

```cpp
ANT_DECLARE_LOG_CATEGORY_EXTERN(LogCore, Log);
ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);
```

Constants do not use a prefix.

```cpp
static constexpr uint32_t MaxFramesInFlight = 3;
static constexpr uint32_t DefaultWindowWidth = 1280;
```

### Files

- Prefer one primary type per header/source pair.
- File names match primary type names: `Window.h`, `Window.cpp`.
- Public headers live in module public include locations.
- Implementation details live in private source locations.
- Avoid unclear abbreviations in public APIs.

## 8. Ownership, Resource Management, And Future GC

Resource management is a first-class design concern. The engine should prevent
leaks and dangling references early, while leaving room for a UE-style GC later.

The recommended progression:

1. RAII + explicit ownership.
2. Handles + generation checks for object safety.
3. Resource managers for assets and GPU resources.
4. Reflection-assisted reference tracking.
5. UE-style mark-sweep GC for complex object graphs.

### Normal C++ Ownership

Default ownership rules:

- Use stack values where possible.
- Use `std::unique_ptr` for exclusive ownership.
- Use references or non-owning raw pointers only when the lifetime is obvious.
- Avoid `std::shared_ptr` in core runtime paths unless shared ownership is truly
  needed.
- Avoid global ownership except for deliberate engine singletons with `g_` names.

### Engine Objects

Runtime objects should use stable IDs and generation-checked handles.

```cpp
struct ObjectId
{
    uint32_t Index = 0;
    uint32_t Generation = 0;
};

class Object
{
public:
    ObjectId GetId() const;
    bool IsPendingDestroy() const;

private:
    ObjectId m_Id;
    ObjectFlags m_Flags;
};
```

External systems should hold `ObjectHandle` instead of owning `Object*`.

Object destruction should be deferred to a safe point, usually end-of-frame or
world cleanup, so systems do not observe half-destroyed objects during a tick.

### Asset Resources

Assets should be owned by an asset/resource manager:

- Game code holds `AssetHandle<T>`.
- Managers own resource instances.
- Resources can be reference counted internally.
- Unused resources can be unloaded lazily.
- Metadata should use text formats suitable for Git diffs and AI inspection.

Examples:

```cpp
AssetHandle<Texture> albedo = assetManager.Load<Texture>("Textures/Wall.anttex");
AssetHandle<Mesh> mesh = assetManager.Load<Mesh>("Meshes/Crate.antmesh");
```

### GPU Resources

GPU resources must not be released like normal CPU memory. D3D12 resources can be
in use by the GPU after the CPU no longer references them.

The engine needs a deferred deletion queue:

```cpp
class DeferredDeletionQueue
{
public:
    void Enqueue(RHIResource* resource, uint64_t fenceValue);
    void ReleaseCompleted(uint64_t completedFenceValue);
};
```

RHI resources are released only after the relevant fence has completed.

### Future GC

UE's GC model is valuable because it handles complex object graphs, editor
references, weak references, delayed destruction, and cycles. AntEngine should
borrow this direction, but not implement the full system on day one.

The future GC shape:

- object registry
- root set
- mark-sweep collection
- weak object handles
- pending destroy state
- reference collector
- reflection-generated reference traversal
- editor-safe object references
- script-visible object lifetime

Early manual hook:

```cpp
class GcObject : public Object
{
public:
    virtual void AddReferencedObjects(ReferenceCollector& collector);
};
```

Later reflection-assisted hook:

```cpp
ANT_PROPERTY()
ObjectHandle<Texture> m_Texture;
```

The first implementation should not rely on reflection existing. It should use
clear ownership and explicit handles first.

## 9. Logging

The first logging system should be lightweight but shaped for growth:

- log categories
- verbosity levels
- console output
- file output later
- editor console sink later
- structured output later for AI/tool ingestion

Example direction:

```cpp
ANT_LOG(LogCore, Display, "AntEngine started");
ANT_LOG(LogRender, Warning, "Shader reload failed: {}", path);
```

Long term, this can absorb UE-style category and verbosity concepts without
copying UE's exact implementation.

## 10. Scripting Strategy

The recommended scripting route is hybrid:

- Runtime foundation remains C++.
- Early gameplay is written in C++ through `Sandbox`.
- Reflection is introduced before a full scripting language.
- C# scripting is the preferred long-term gameplay scripting route.
- Visual scripting is deferred until the engine has stable reflection, editor,
  serialization, and command systems.

Rationale:

- UE-style C++ reflection and Blueprint are powerful but expensive to reproduce.
- Unity-style C# gameplay is faster to iterate, friendly to tooling, and friendly
  to AI code generation.
- A hybrid route keeps native engine performance while giving gameplay code a
  productive future path.

Suggested phases:

1. No scripting: C++ Sandbox drives early gameplay.
2. Reflection metadata for inspector and serialization.
3. C# components attached to scene objects.
4. Optional node/visual scripting if the editor later needs it.

## 11. AI-Friendly Engine Requirements

AntEngine should be built so AI agents can read, change, test, and explain it.

Requirements:

- Maintain clear module boundaries and dependency direction.
- Keep one primary concept per file where practical.
- Generate `compile_commands.json`.
- Document architecture in `docs/architecture/`.
- Record major decisions in `docs/adr/`.
- Keep scene, asset, and project metadata text-based when practical.
- Provide command-line entry points for build, tests, asset tools, and later
  editor automation.
- Keep logging structured enough to be parsed by tools.
- Add tests for Core, Math, Asset, Scene, and non-GPU logic.
- Add rendering verification later through screenshots or frame captures.
- Prefer explicit names over clever abbreviations.

## 12. Milestones

Milestone 4 was updated after the Milestone 3 runtime slice landed. The Mini
Editor remains part of the roadmap, but it now follows the live renderer
foundation so editor panels can drive and inspect a scene that updates every
frame.

### Milestone 0: Repository And Build Skeleton

- Initialize Git.
- Add CMake workspace.
- Add CMake presets.
- Add `Core`, `Math`, and `Sandbox` skeletons.
- Add first tests.
- Add build documentation.

### Milestone 1: App, Log, And Tests

- Add assertions.
- Add logging categories.
- Add time utilities.
- Add window creation.
- Add input events.
- Add main loop.
- Add doctest or Catch2 and CTest integration.

### Milestone 2: D3D12 First Light

- Add minimal RHI interfaces.
- Add D3D12 device and swapchain.
- Add command queue/list.
- Add fence handling.
- Add clear-screen path.
- Add triangle path.
- Add ImGui overlay.

### Milestone 3: Minimal Game Runtime

- Add `World`.
- Add entity/component handles.
- Add `TransformComponent`.
- Add camera.
- Add mesh rendering.
- Add basic asset loading.

### Milestone 4: Dynamic Scene Rendering And Frame Resources

- Add scene-side revision counters for transform and static mesh changes.
- Add a renderer-owned `RenderScene` with stable `RenderPrimitive` records.
- Add per-frame `SceneRenderer::SyncWorld` for add, update, and removal.
- Add explicit `ViewUniformData` and `PrimitiveUniformData`.
- Add a minimal `MeshBatch` and base pass processor boundary.
- Add a conservative transient uniform upload/binding path.
- Prove dynamic camera or mesh changes in Sandbox.

See `docs/architecture/milestone-4-dynamic-scene-rendering.md`.

### Milestone 5: Mini Editor

- Add a first editor shell; Dear ImGui may be used as scaffolding, not as the
  final retained UI architecture.
- Add viewport panel.
- Add log console.
- Add scene hierarchy.
- Add inspector.
- Add asset browser prototype.

### Milestone 6: RHI And Renderer Growth

- Remove D3D12 leaks from renderer APIs.
- Add render resource lifetime tracking.
- Add basic render graph or frame graph.
- Prepare for a second backend such as Vulkan or NullRHI.

### Milestone 7: Materials, Textures, Shader Binding, And Basic Lighting

- Add material and texture asset data that can be referenced by mesh
  components.
- Add texture upload, shader-resource binding, and sampler binding through the
  backend-neutral RHI path.
- Add a small shader compiler and shader-parameter layout boundary so renderer
  code stops growing ad hoc embedded shader contracts.
- Add a minimal lighting path with light components, light uniform data, and a
  first direct-light shading model.
- Keep the scope focused on renderer/content binding foundations, not a full
  UE material graph, deferred renderer, shadow system, or asset database.

See `docs/architecture/milestone-7-material-texture-shader-lighting.md`.

### Milestone 8: Reflection, Serialization, And Script Prototype

- Add reflection metadata.
- Add serialization for scene/components/assets.
- Add inspector generation from metadata.
- Prototype C# scripting for components.

## 13. First Implementation Scope

The first implementation plan should focus only on Milestone 0 and the smallest
slice of Milestone 1:

- repository metadata
- CMake workspace
- C++20 configuration
- `Core` module with basic definitions
- `Math` module with full-name vector types
- `Sandbox` executable
- first test executable
- initial docs

This creates a stable base before D3D12 work begins.
