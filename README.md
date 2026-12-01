# AntEngine

AntEngine is a personal C++20 game engine. The first direction is:

1. B: Build a small usable game engine.
2. A: Grow into a modern renderer with a proper RHI.
3. C: Add UE-style architecture where it provides long-term value.

The first milestones build the repository skeleton, CMake workspace, Core module
with foundational Math, GeometryCore, Application, RHI contracts, the first
D3D12 backend, RenderCore, Renderer, Sandbox executable, and Catch2/CTest entry
points.

The current phase is B: make a small usable game engine. Dear ImGui is kept as
a debug/development UI tool for overlays and inspection; a larger retained
editor UI is deferred until late phase A or phase C.

AntEditor opens the project's startup scene and supports persistent actor/component edits, undo, redo, recovery and atomic scene saves. The same commands run headlessly from a UTF-8 JSON file and report structured results. [Editor command line](docs/architecture/editor-command-line.md) · [Document architecture](docs/adr/0001-scene-document-transactions.md)

## Build

The [Phase 2 gallery](Samples/Phase2Gallery/README.md) opens in AntEditor and runs as a separately cooked game. Its two visible crates share a prefab and have distinct PBR materials. [Editor, render diagnostics and standalone stage workflow](docs/architecture/phase-2-workflows.md) · [Phase 2 verification results](docs/architecture/phase-2-closure.md)

Repair Station is a playable two-area project built from glTF and PNG, with project C# gameplay, animated maintenance robots, positional sound, Chinese HUD, checkpoint saves and a portable Windows build. [Open the sample](Samples/RepairStation/README.md) · [Phase 3 acceptance](docs/architecture/phase-3-closure.md) · [Production roadmap](docs/architecture/phase-3-production-roadmap.md) · [UE 5.8.3 source comparison](docs/architecture/phase-3-source-audit.md)

For Visual Studio 2026, double-click:

```text
GenerateVS2026Solution.cmd
```

This workflow requires CMake 4.2 or newer. The script uses
`G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` when it exists, then falls back to
`cmake.exe` from `PATH`.

This generates:

```text
out/build/windows-vs2026/AntEngine.slnx
```

The generated Visual Studio tree follows the repository's physical folder
layout, and `AntSandbox` is the startup project. Running `AntSandbox` without
arguments starts the D3D12 first-light view and keeps it alive until the window
is closed.

For command-line verification, use a Visual Studio developer shell from `D:\VS2026`,
then run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Run Sandbox smoke mode:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe --smoke
```

Expected output includes:

```text
[Display][LogSandbox] AntEngine 0.1.0
[Display][LogSandbox] Vector3 dot: 32
```

You can also generate and build the Visual Studio 2026 solution from a terminal:

```powershell
cmake --preset windows-vs2026
cmake --build --preset windows-vs2026-debug
ctest --preset windows-vs2026-debug
```

Run the bounded D3D12 first-light render smoke:

```powershell
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected output includes the RHI adapter and first-light frame logs. The same
renderer frame flow can be recorded without D3D12 by running:

```powershell
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render --rhi=null
.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe --smoke-render --rhi=null
```

Expected output includes `RHI adapter: NullRHI`.

For manual visual inspection, run the same executable without arguments, or
press Start on the `AntSandbox` startup project in Visual Studio.

## Layout

- `engine/Runtime`: runtime engine modules.
- runtime modules use UE-like `Public` and `Private` source boundaries; public
  folders avoid an extra module-name directory and use feature groups instead.
- `engine/Runtime/Core/Public/Math`: foundational math headers owned by Core.
- `engine/Runtime/GeometryCore`: advanced geometry, collision, and spatial math.
- `engine/Runtime/RHI/Backends`: graphics API backend implementations such as
  D3D12RHI and the validation-oriented NullRHI.
- `engine/Runtime/RenderCore`: scene-free render packets, explicit render
  resource lifetime, and the small frame-local render graph.
- `programs/Sandbox`: first executable testbed.
- `tests`: automated tests run by CTest.
- `docs`: architecture, build, and planning docs.
