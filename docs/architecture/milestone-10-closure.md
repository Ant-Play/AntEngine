# Milestone 10 and the preceding runtime foundation

Reviewed on 2026-11-30 against the M9 foundation at `20f07e7`. The reference workflow is to open a project scene, change authored objects and dependencies, undo or redo, save and render the reopened scene in a new process. AntEditor performs this workflow through its desktop UI and version 1 JSON command runner. [Document design](../adr/0001-scene-document-transactions.md) · [Command protocol](editor-command-line.md)

## Findings and corrections

| Area | Observable failure | Correction and regression coverage |
| --- | --- | --- |
| Project paths and individual assets | Opening a descriptor by basename could bypass the project root check. One malformed scene could prevent a healthy sibling scene from opening. | ProjectContext derives the root from the normalized descriptor. Registry discovery records per-file source errors, while a failed load preserves the live scene and assets. Tests cover relative and absolute entry points, corrupt and repaired files, and cached handles. |
| Scene import and asset ownership | Editor and Sandbox disagreed about legacy versus v2 records. Reacquiring a loaded scene could return obsolete data. Repeated browser previews accumulated acquisitions. | The programs share import, migration and dependency extraction. Registry, immutable scene payload and loaded handles publish together. The browser owns one replaceable preview. Tests cover pathless edits, Save As, rename by persistent ID, and failure rollback. |
| Transform and spatial math | Rotating a reopened mirrored object lost the reflection. Changing the mesh without rebuilding its BVH left stale triangle indices. Absolute-coordinate area accumulation lost small polygons far from the origin. | Signed scale and recoverable axes survive decomposition. Mesh replacement invalidates old spatial nodes. Oriented polygon area uses origin-relative world-precision products. Tests include a full mirrored scene round trip and a 3 by 4 polygon translated by one trillion world units. |
| Scene and scripts | A failed component reattachment could lose the old parent. Replacing a live script backend could tick its successor before creation or skip teardown of its predecessor. | Attachment reserves space before changing the hierarchy. Script lifecycle transitions pair create, play, end and destruction with the correct backend. Allocation-failure and reentrant callback tests exercise both boundaries. |
| Renderer | A stationary object retained a stale previous transform after moving. Changing an albedo texture could leave its old GPU binding on a live material. | The frame update advances stationary history and tracks albedo identity separately from material identity. Renderer tests exercise successive frames and changes to an existing material. |
| RenderGraph and RHI | A sampled render target could finish in an access state different from the graph declaration. Failed D3D12 attachment creation could block retry. NullRHI accepted command-list sequences rejected by D3D12. | Pass construction checks declared usage and read/write aliasing. The graph reconciles backend-reported final access. D3D12 prepares resources before activating the pass. NullRHI verifies command-list lifecycle, including repeated submits. |
| Application and DebugUI | Restarting a Windows loop could consume a stale quit request. Adding or removing a panel during drawing invalidated iteration. Partial initialization and shutdown could retain client callbacks. | Restart and quit handling are explicit. Panel dispatch tolerates registry changes. Renderer and DebugUI unwind initialization and release their borrowed callbacks. |
| Build and tooling | The Ninja editor link failed to embed its manifest. On a Chinese MSVC installation, a converted include prefix left compiled objects with zero discovered header dependencies. A workaround attached every engine and test header to every target. | CMake owns the manifest as a target source. Ninja uses the compiler's actual include prefix bytes. The broad fallback activates only if include-prefix detection fails. Tests read the manifest from the executable. A separate incremental build changed only a header and observed the rebuilt executable change its result from 17 to 29. |

## Verification

| Configuration | Result |
| --- | --- |
| Windows x64, VS 2026, Debug, full memory tracking | 56 CTest entries passed. |
| Windows x64, Ninja/MSVC, RelWithDebInfo, counters-only tracking | 55 entries passed. The full-tracker-only allocation probe reported its configured skip. |
| Windows x64, Ninja/MSVC, Release with memory tracking off | The complete Core and Scene test executables passed. |
| Authored scene in a fresh process | A command batch wrote a three-mesh scene and selected it as the project startup scene. D3D12 on an RTX 5070 presented three frames with nine draws and six passes. NullRHI recorded three presents, nine draws and three passes. |
| Storage and editor behavior | Tests covered two concurrent editor sessions, external modification, failed asset resolution, transaction cancellation, stable selection, reopening, recovery and Save/Discard/Cancel. |

The physical cross-volume file test reported a skip because both its workspace and temporary directory were deliberately on G:. The file fault-injection and same-volume recovery tests ran. Testing covers a Windows authoring environment and small scenes. Large-scene editing costs and non-Windows storage backends were outside this validation.
