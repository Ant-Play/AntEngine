# Milestone 5 Mini Editor And Debug Tooling

Milestone 5 introduces a minimal editor executable and a reusable DebugUI layer
without turning the engine into a full editor framework. The milestone closes
once AntEditor can host docked development panels, show a live scene viewport,
persist layout state, and survive resize/dock/tab interactions without visual
corruption.

## Implemented Scope

- `engine/Runtime/DebugUI` owns the Dear ImGui frame lifecycle and backend
  bridge used by tools and smoke tests.
- `engine/Editor/AntEditor` owns editor models and private ImGui panel
  adapters. Its public headers stay model-oriented and do not expose ImGui,
  Win32, D3D12, or DXGI types.
- `programs/AntEditor` is the standalone editor program for M5 validation.
- `FirstLightRenderer` can render the editor scene into an offscreen RHI
  texture, then present that texture through `EditorViewportPanel` as a normal
  ImGui image during the swap-chain UI pass.
- Windows windows expose a top-level native handle for input and a child render
  handle for D3D12 swap-chain presentation so decorated-window non-client
  offsets do not leak into the flip-model swap-chain target.

## Target Boundaries

The current `AntEditorCore` target intentionally includes both public editor
models and private ImGui panel implementations. The public boundary is still
clean: consumers use `Ant::EditorCore`, while ImGui is a private implementation
detail linked only inside the target. Splitting a separate `AntEditorImGui`
target is deferred until the editor surface grows enough to need that boundary.

`AntDebugUI` remains a runtime development-tooling module, not the future
retained editor UI. It is allowed to depend on Application, RHI, and private
backend adapters, but public DebugUI headers must stay backend-neutral.

## Viewport Flow

AntEditor frames use this order:

1. Begin the DebugUI frame.
2. Publish the currently available viewport texture image, if any.
3. Draw editor panels once so `EditorViewportPanel` can report its current
   content size.
4. Create or recreate the viewport texture after the panel size is known.
5. Render the scene into the offscreen texture using local texture coordinates.
6. Render ImGui draw data into a full-window swap-chain pass.
7. Present.

If the currently published texture does not match the panel content size,
`EditorViewportPanel` reserves the canvas with `InvisibleButton` for that frame
instead of submitting a stretched stale image. The newly sized texture becomes
available to ImGui on the next frame.

The detailed offscreen viewport design lives in
`docs/architecture/milestone-5-editor-offscreen-viewport.md`.

## Resize Investigation

The interactive resize offset bug was below the editor layout layer. The root
issue was binding a flip-model swap chain directly to a decorated top-level
HWND whose window origin differs from its client origin. The active fix is the
child render HWND described above. The investigation record lives in
`docs/diagnostics/anteditor-interactive-resize-offset.md`.

## Verification Gates

Focused validation for this milestone:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntRHITests AntD3D12RHITests AntDebugUITests AntRendererTests AntEditorTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntApplicationTests|AntRHITests|AntD3D12RHITests|AntDebugUITests|AntRendererTests|AntEditorTests|AntEditorSmoke|AntEditorRenderSmoke|AntSandboxRenderSmoke|AntSandboxDebugUISmoke"
rg -n "#include <(windows|d3d12|dxgi|wrl|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|ImGui|ImVec|ImTextureID" engine/Runtime/RHI/Public engine/Runtime/DebugUI/Public engine/Runtime/Renderer/Public engine/Editor/AntEditor/Public
git diff --check
```

Manual AntEditor validation should cover hover, tab switching, docking layout
persistence, OS-window resize, and restart persistence. When a visual issue
only appears transiently, run with `ANT_DEBUGUI_TRACE=1` and compare the
resulting `AntEditorDebugUITrace.log` against the frame where the issue was
observed.

## Deferred Work

- Split `AntEditorCore` into a public core model target plus a private ImGui
  target only when the editor panel surface grows.
- Replace conservative viewport-texture recreation waits with fence-aware
  descriptor recycling.
- Add non-D3D12 DebugUI backends.
- Build a retained editor UI layer after real editor workflows justify it.
