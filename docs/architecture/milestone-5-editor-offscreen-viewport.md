# Milestone 5 Editor Offscreen Viewport

This document defines the follow-up slice for the AntEditor viewport after the
initial Mini Editor and DebugUI milestone.

The original Milestone 5 viewport intentionally rendered the scene directly into
the main swap-chain from inside the ImGui viewport panel. That was acceptable
for a first editor proof, but the user testing exposed the limit of that
architecture:

- docking, tab hover, and tab switching can invalidate or reorder ImGui draw
  commands around the scene callback;
- resizing or dragging the OS window changes the relationship between the
  swap-chain, the dock node, the menu bar, and the viewport panel content;
- the scene is clipped by a screen-space ImGui rect, while the renderer and
  camera still treat the output as the main window;
- the viewport image can stretch or shift because it is not a stable render
  target presented as a normal ImGui item.

The fix is to move the editor viewport to an offscreen render target and present
that texture through ImGui. This matches the useful shape of a UE-style editor
viewport without adding a full render graph or material/texture system.

## Target Runtime Flow

```text
AntEditor frame
  |
  | DebugUI::BeginFrame
  v
ImGui panels
  EditorViewportPanel
    records desired content size
    displays previous/current viewport texture as ImGui::Image
  |
  | renderer ensures offscreen viewport texture matches desired size
  v
RHI texture render pass
  color: editor viewport color target
  depth: editor viewport depth target
  viewport: 0,0,width,height
  scene renderer draws world
  |
  | texture transitions to shader resource
  v
Swap-chain render pass
  clear editor background
  DebugUI renders all ImGui draw data
  ImGui samples viewport texture inside the panel
  |
  v
Present
```

The swap-chain remains the presentation surface. The editor viewport no longer
sets a swap-chain sub-rectangle render pass and no longer injects scene drawing
with `ImDrawList::AddCallback`.

## Public Boundary

Public engine/editor headers must stay backend-neutral and ImGui-free:

- `engine/Runtime/RHI/Public` may define `IRHITexture`, texture descriptions,
  render-pass descriptions, and an opaque shader-resource handle.
- `engine/Runtime/DebugUI/Public` may carry an opaque viewport image handle and
  desired viewport size.
- `engine/Editor/AntEditor/Public` must not include `imgui.h`, `ImVec2`, or
  `ImTextureID`.
- D3D12 descriptor handles and ImGui casts stay in D3D12 private code or
  `engine/Editor/AntEditor/Private/ImGui`.

## RHI Additions

Add a minimal texture abstraction:

```cpp
namespace Ant::RHI
{
    enum class TextureUsage : std::uint32_t
    {
        None = 0,
        RenderTarget = 1u << 0,
        ShaderResource = 1u << 1,
        DepthStencil = 1u << 2,
    };

    struct TextureDesc
    {
        std::uint32_t m_Width = 1;
        std::uint32_t m_Height = 1;
        Format m_Format = Format::B8G8R8A8Unorm;
        TextureUsage m_Usage = TextureUsage::None;
        ClearColor m_ClearColor;
        std::string m_DebugName;
    };

    struct ShaderResourceViewHandle
    {
        std::uintptr_t m_Value = 0;
    };

    class IRHITexture : public IRHIResource
    {
    public:
        ~IRHITexture() override = default;
        virtual const TextureDesc& GetDesc() const noexcept = 0;
        virtual ShaderResourceViewHandle GetShaderResourceView() const noexcept = 0;
    };
}
```

Add a texture render pass:

```cpp
namespace Ant::RHI
{
    struct TextureRenderPassDesc
    {
        IRHITexture* m_ColorTarget = nullptr;
        ClearColor m_ColorClear;
        DepthAttachmentDesc m_DepthAttachment;
        ViewportDesc m_Viewport;
    };
}
```

Additive command-list/device API:

```cpp
class IRHICommandList
{
public:
    virtual void BeginTextureRenderPass(const TextureRenderPassDesc& desc) = 0;
    virtual void EndTextureRenderPass() = 0;
};

class IRHIDevice
{
public:
    virtual std::unique_ptr<IRHITexture> CreateTexture(const TextureDesc& desc) = 0;
};
```

This is deliberately small. It is enough for one editor viewport color target
with a shader-resource view and a lazy depth attachment.

## D3D12 Backend

Add `D3D12Texture` as the D3D12 implementation of `IRHITexture`.

Responsibilities:

- validate size, format, and usage flags;
- create an `ID3D12Resource` with `D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET`
  when `TextureUsage::RenderTarget` is present;
- create an RTV descriptor for color render targets;
- allocate one shader-visible SRV descriptor from the same heap used by ImGui
  when `TextureUsage::ShaderResource` is present;
- expose the SRV GPU descriptor pointer through `ShaderResourceViewHandle`;
- own a lazy `D3D12DepthBuffer` for render-pass depth when the texture pass
  enables depth;
- free descriptors on destruction.

Initial resource state should be `D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE`
for render-target plus shader-resource textures. A texture pass transitions:

```text
PIXEL_SHADER_RESOURCE -> RENDER_TARGET -> PIXEL_SHADER_RESOURCE
```

Texture resize is implemented by recreating the offscreen texture. For this
milestone, the renderer must call `IRHICommandQueue::WaitForIdle()` before
destroying and recreating viewport textures so descriptor reuse cannot race the
GPU. Fence-aware descriptor recycling can come later.

## DebugUI And Editor Panel

Replace the callback seam:

```cpp
using DebugUIDrawCallback = void (*)(void* userData);
DebugUIDrawCallback m_RenderViewportDrawCallback;
void* m_RenderViewportDrawUserData;
```

with a passive request/presentation seam:

```cpp
struct DebugUIViewportImage
{
    std::uintptr_t m_TextureId = 0;
    float m_Width = 0.0f;
    float m_Height = 0.0f;
};

struct DebugUIFrameContext
{
    DebugUIViewportRect* m_RenderViewport = nullptr;
    DebugUIViewportImage m_RenderViewportImage;
};
```

`EditorViewportPanel` should:

- reset and fill `m_RenderViewport` from `GetContentRegionAvail()`;
- call `ImGui::Image()` when `m_RenderViewportImage.m_TextureId != 0`;
- reserve exactly the image/canvas size as a normal ImGui item;
- draw stats as an overlay with the window draw list instead of moving the
  layout cursor back over an `InvisibleButton`;
- never call `ImDrawList::AddCallback` for scene rendering.

## Renderer

`FirstLightRenderer` owns the editor viewport texture because it owns the RHI
device, swap-chain, command list, and scene draw sequencing.

Frame order with DebugUI enabled:

1. Begin ImGui frame.
2. Build panels once to discover the viewport desired size and display the
   current viewport texture handle.
3. Sync the scene world and camera data using the measured viewport size.
4. Ensure the viewport texture exists and matches the desired size.
5. Render scene content into the texture render pass using local viewport
   coordinates.
6. Render the ImGui draw data into a full-window swap-chain render pass.
7. Present.

The viewport texture dimensions should come from the docked viewport panel
content region, not from the OS window size. The scene pass viewport should be
`0,0,width,height`; only ImGui decides where the resulting image appears.

### Viewport Image Timing Contract

The renderer cannot know the current docked viewport content size until
`EditorViewportPanel` has run for the frame. For that reason the panel is drawn
once with the previously available viewport image, then the renderer creates or
recreates the texture after panel measurement.

`EditorViewportPanel` must only submit `ImGui::Image` when the published image
dimensions match the current panel content size. If the texture is missing or
one frame behind after a resize/dock change, the panel reserves the same canvas
area with `InvisibleButton` and waits for the newly sized texture to become the
published image on the next frame. This avoids stretching stale viewport pixels
inside the panel and keeps the scene render target ownership on the renderer
side.

## Camera Aspect

The AntEditor demo scene currently sets the camera projection once with a fixed
`16:9` aspect ratio. The offscreen viewport makes the real render size explicit,
so `SceneRenderer` needs a viewport-size override:

- store the active render viewport width and height;
- use that aspect ratio when deriving the render camera projection for the
  frame;
- write the same viewport dimensions into view uniform data.

This keeps the rendered content from stretching when the viewport panel is
resized or docked.

## Dockspace Layout

The offscreen texture removes scene drawing from the ImGui callback stream, but
the dockspace still needs stable sizing:

- the top menu should be submitted as an independent main menu bar;
- the dockspace host should begin below that menu bar in the same frame;
- the dockspace host should not persist its own window settings;
- the viewport panel should use its content area, not the whole main viewport;
- the Win32 platform layer should resynchronize the final client size after an
  interactive resize completes;
- moving or resizing the OS window must not make dock tabs or panel contents
  jump under the title bar.

## Verification Gates

Focused build:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests AntD3D12RHITests AntDebugUITests AntRendererTests AntEditorTests AntEditor
```

Focused tests:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntRHITests|AntD3D12RHITests|AntDebugUITests|AntRendererTests|AntEditorTests|AntEditorRenderSmoke"
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|ImGui|ImVec|ImTextureID" engine/Runtime/RHI/Public engine/Runtime/DebugUI/Public engine/Runtime/Renderer/Public engine/Editor/AntEditor/Public
```

Expected: no matches.

Manual AntEditor validation:

- hover `Scene Hierarchy` rows and switch `Asset Browser` / `Inspector` tabs:
  no panel flash;
- drag-resize the OS window wider and taller: dock tabs and panel contents stay
  below the title/menu area;
- dock and undock panels: the viewport image remains a normal ImGui item;
- resize the viewport panel: scene pixels are re-rendered to the new texture
  size and do not stretch stale swap-chain pixels.

## Definition Of Done

This slice is done when:

- AntEditor renders scene content into an RHI texture before the swap-chain UI
  pass;
- `EditorViewportPanel` displays the scene via `ImGui::Image`;
- no scene draw callback is inserted into ImGui draw lists;
- viewport texture size is driven by panel content size;
- scene pass viewport is local to the texture;
- camera aspect follows the viewport texture dimensions;
- layout persists through dock/resize without the viewport or tabs jumping
  upward;
- focused tests and boundary checks pass.

## Non-Goals

This slice does not include:

- a general material/texture asset system;
- render graph or frame graph;
- multi-viewport editor windows;
- fence-aware descriptor recycling beyond the conservative `WaitForIdle`
  resize path;
- non-D3D12 backend work.
