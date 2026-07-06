# AntEditor Interactive Resize Offset Investigation

## Status

This note records the investigation that led from a verified workaround to the
active root-cause fix.

## Symptom

After resizing AntEditor by dragging the window border, the rendered client
area can appear shifted upward. The bottom of the window may show stale pixels:
part of the viewport triangle, part of the log panel, solid black, or gray.
Clicking maximize or moving the window causes the image to return to the
correct position.

## Evidence Collected

- Win32 `GetClientRect` reports the expected client size after the drag resize.
- ImGui `IO.DisplaySize`, main viewport position, and dock work rect match the
  client area.
- The D3D12 render pass uses a full swap-chain clear and a viewport matching the
  swap-chain dimensions.
- `SWP_FRAMECHANGED` at the same position does not repair the shifted image.
- A same-rect `SetWindowPos` does not repair the shifted image.
- A real window move repairs the shifted image.
- A one-pixel move followed immediately by moving back repairs the shifted image
  while leaving the final window rectangle unchanged.
- The same stale-edge symptom is visible in Sandbox with DebugUI disabled: after
  dragging from `1320x820` to `1560x916`, the bottom 45 rows and left 11 columns
  contain non-clear pixels until a real window move occurs.
- Those 45 and 11 pixel offsets match the non-client offset from `WindowRect` to
  `ClientOrigin`, which means the presented flip-model surface can be composed
  from the top-level window origin after interactive resize even though the
  swap-chain buffers and render viewport match the client size.

The live bug is below the editor layout level. ImGui coordinates, dockspace
state, swap-chain dimensions, and D3D12 viewport state remain correct; the stale
pixels are caused by binding the flip-model swap chain directly to a decorated
top-level HWND whose window origin differs from its client origin.

## Active Fix

Windows windows now expose two native handles:

- `GetNativeHandle()` remains the top-level HWND used for input and DebugUI
  Win32 message processing.
- `GetRenderNativeHandle()` returns a disabled child HWND sized exactly to the
  parent client area. `FirstLightRenderer` binds the D3D12 swap chain to that
  child render surface.

The child render surface removes the top-level non-client offset from the
swap-chain target, so DWM/DXGI compose the flip-model surface at the client
origin directly instead of relying on the decorated frame origin.

## Deferred Workaround

The verified workaround was:

1. In `WM_EXITSIZEMOVE`, only if the size-move interaction actually delivered a
   resize, call a helper after clearing the size-move flags.
2. Skip minimized and maximized windows.
3. Read the current window rect.
4. Move the top-level HWND by one physical pixel within the monitor work area.
5. Immediately move it back to the original rect with `SWP_NOSIZE`,
   `SWP_NOZORDER`, `SWP_NOOWNERZORDER`, and `SWP_NOACTIVATE`.

That workaround is useful as a fallback, but it is intentionally not kept in the
active runtime path because it relies on an external window-position side effect.
The render child HWND fix addresses the actual swap-chain target geometry.

## Closed Investigation Targets

- Compare AntEditor window creation, DPI awareness, and swap-chain creation
  against a minimal Win32 + D3D12 + ImGui sample.
- Trace `WM_WINDOWPOSCHANGED`, `WM_NCCALCSIZE`, `WM_SIZE`, `WM_EXITSIZEMOVE`,
  client origin, window rect, extended frame bounds, and swap-chain dimensions
  during the bad frame.
- Check whether the bad frame depends on `WS_OVERLAPPEDWINDOW`,
  `CS_HREDRAW | CS_VREDRAW`, DPI manifest/runtime DPI setup, or swap-chain
  flags/scaling.
- Test whether recreating the HWND swap-chain after the bad resize repairs the
  image without moving the window.
