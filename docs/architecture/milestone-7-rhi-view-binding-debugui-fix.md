# Milestone 7 RHI View Binding And DebugUI Descriptor Fix Implementation Record

Status: completed. This document is retained as the implementation record for
the public RHI view, D3D12 descriptor, and DebugUI image-presenter fix that
closed M7.

**Goal:** Replace D3D12-shaped shader-resource handles at public boundaries
with backend-neutral RHI views, then fix D3D12 DebugUI plus textured base-pass
rendering so AntEditor can display the textured triangle path directly.

**Architecture:** Follow the UE-style split without importing UE's full RDG or
bindless stack. Public AntEngine code describes textures, views, samplers, and
shader/material bindings. D3D12RHI owns descriptor allocation, descriptor table
binding, and ImGui texture-id mapping privately.

**Tech Stack:** C++20, AntEngine RHI/Renderer/DebugUI modules, D3D12, ImGui,
NullRHI, Catch2, CMake presets `windows-vs2026-debug`.

## Global Constraints

- Do not expose D3D12 descriptor heap, GPU descriptor pointer, `ImTextureID`,
  `ID3D12*`, or `HWND` concepts from public Runtime RHI, Renderer, Scene,
  Asset, or DebugUI contracts.
- Keep the scope smaller than UE: no RDG rewrite, no material graph, no
  bindless system, no Vulkan/Metal implementation in this slice.
- Preserve the current M7 material/texture/light behavior while removing the
  AntEditor pure-color material workaround.
- Use TDD for implementation: write the focused boundary/source tests first,
  then implement the minimal code to pass them.
- Existing user or generated changes in the worktree must not be reverted.

---

## Background

Milestone 7 added material assets, texture assets, UV/normal mesh data,
`MaterialBinding`, D3D12 texture upload/SRV creation, NullRHI validation, and a
small lighting path. The final resolved blocker was that D3D12 textured scene
draws and DebugUI rendering were coupled through a public raw shader-resource
handle.

Resolved AntEngine leakage points:

- `engine/Runtime/RHI/Public/RHIResource.h` previously exposed
  `ShaderResourceViewHandle { std::uintptr_t m_Value }`.
- `D3D12Texture::GetShaderResourceView()` previously returned a GPU descriptor
  pointer.
- `DebugUIViewportImage` previously exposed `std::uintptr_t m_TextureId`.
- `EditorViewportPanel` previously cast that value to `ImTextureID`.
- `D3D12Device` previously named the shared CBV/SRV/UAV heap
  `m_ImGuiSrvDescriptorHeap`, even though material textures use the same heap.

UE 5.8 reference points that shaped this plan:

- Public RHI resource/view split:
  `D:\Epic\ue5\UE_5.8\UnrealEngine\Engine\Source\Runtime\RHI\Public\RHIResources.h`
  contains `FRHITexture`, `FRHIShaderResourceView`, and descriptor-handle
  abstractions.
- Public shader parameter batching:
  `D:\Epic\ue5\UE_5.8\UnrealEngine\Engine\Source\Runtime\RHI\Public\RHIShaderParameters.h`
  contains `FRHIShaderParameterResource` and `FRHIBatchedShaderParameters`.
- D3D12 descriptor implementation stays private:
  `D:\Epic\ue5\UE_5.8\UnrealEngine\Engine\Source\Runtime\D3D12RHI\Private\D3D12DescriptorCache.*`
  and `D3D12StateCache.*` own heap/table/root binding.
- Slate renders UI through RHI/Slate resources, not public D3D12 descriptor
  pointers.

The AntEngine version should borrow the layering, not the full feature set.

## File Map

Create:

- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12ShaderVisibleDescriptorAllocator.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12ShaderVisibleDescriptorAllocator.cpp`

Modify:

- `engine/Runtime/RHI/Public/RHIResource.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
- `engine/Runtime/RHI/Backends/D3D12RHI/Public/D3D12RHI.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.cpp`
- `engine/Runtime/Renderer/Public/MaterialRenderResource.h`
- `engine/Runtime/Renderer/Private/MaterialRenderResource.cpp`
- `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- `engine/Runtime/DebugUI/Public/DebugUIFrame.h`
- `engine/Runtime/DebugUI/Public/DebugUISystem.h`
- `engine/Runtime/DebugUI/Private/DebugUISystem.cpp`
- `engine/Runtime/DebugUI/Private/D3D12DebugUIBackend.cpp`
- `engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp`
- `programs/AntEditor/src/AntEditorDemoScene.h`
- `programs/Sandbox/src/Main.cpp`
- `programs/Sandbox/src/SandboxDemoScene.h`
- focused tests under `tests/RHI`, `tests/DebugUI`, `tests/Renderer`,
  `tests/Editor`, and `tests/Sandbox`

## Public Interface Target

The final public RHI shape should be close to:

```cpp
namespace Ant::RHI
{
    class IRHIShaderResourceView
    {
    public:
        virtual ~IRHIShaderResourceView() = default;
        virtual const IRHITexture& GetTexture() const noexcept = 0;
        virtual std::string_view GetDebugName() const noexcept = 0;
    };

    class IRHITexture : public IRHIResource
    {
    public:
        virtual const TextureDesc& GetDesc() const noexcept = 0;
        virtual const IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept = 0;
    };

    struct SampledTextureBinding
    {
        const IRHIShaderResourceView* m_View = nullptr;
        IRHISampler* m_Sampler = nullptr;
    };

    struct MaterialBinding
    {
        SampledTextureBinding m_BaseColor;
        MaterialBindingFlags m_Flags = MaterialBindingFlags::None;
    };
}
```

The final public DebugUI image shape should be close to:

```cpp
namespace Ant::DebugUI
{
    struct DebugUIViewportImage
    {
        const Ant::RHI::IRHIShaderResourceView* m_TextureView = nullptr;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
    };

    class IDebugUIImageRenderer
    {
    public:
        virtual ~IDebugUIImageRenderer() = default;
        virtual bool DrawImage(const DebugUIViewportImage& image, float width, float height) = 0;
    };

    struct DebugUIFrameContext
    {
        IDebugUIImageRenderer* m_ImageRenderer = nullptr;
    };
}
```

`DebugUIFrameContext` already contains frame, adapter, stats, viewport rect,
and viewport image fields; keep those existing fields and add the image
renderer pointer.

## Task 1: Public RHI View Contract

**Files:**

- Modify: `engine/Runtime/RHI/Public/RHIResource.h`
- Modify: `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- Modify: `tests/RHI/RHITests.cpp`
- Modify: `tests/RHI/NullRHITests.cpp`
- Modify: tests with fake `IRHITexture` implementations under
  `tests/Renderer`, `tests/RenderCore`, and `tests/DebugUI`

**Interfaces:**

- Produces: `Ant::RHI::IRHIShaderResourceView`
- Produces: `IRHITexture::GetDefaultShaderResourceView()`
- Removes: public `ShaderResourceViewHandle`

- [x] **Step 1: Write failing public RHI tests**

Add tests that assert shader-resource views are typed objects:

```cpp
CHECK(texture->GetDefaultShaderResourceView() != nullptr);
CHECK(&texture->GetDefaultShaderResourceView()->GetTexture() == texture.get());
CHECK(texture->GetDefaultShaderResourceView()->GetDebugName().find("Albedo") != std::string_view::npos);
```

Replace direct checks against `.m_Value` with typed view checks.

- [x] **Step 2: Run focused RHI tests and verify failure**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntRHITests|AntNullRHITests|AntD3D12RHITests"
```

Expected before implementation: compile or test failure because
`IRHIShaderResourceView` and `GetDefaultShaderResourceView()` do not exist.

- [x] **Step 3: Implement minimal public contract**

Update `RHIResource.h` with the interface shown in "Public Interface Target".
Make `IRHITexture::GetDefaultShaderResourceView()` return `nullptr` by default
only if the texture lacks `TextureUsage::ShaderResource`.

- [x] **Step 4: Update fake and NullRHI textures**

Add a small NullRHI view object owned by each shader-resource texture. NullRHI
must reject material bindings that request a texture when the view is null or
belongs to a foreign backend object.

- [x] **Step 5: Verify Task 1**

Run the same focused RHI CTest command. Expected: RHI and NullRHI tests pass;
D3D12 may still fail until Task 2.

## Task 2: D3D12 Private Descriptor Allocator

**Files:**

- Create:
  `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12ShaderVisibleDescriptorAllocator.h`
- Create:
  `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12ShaderVisibleDescriptorAllocator.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`

**Interfaces:**

- Produces: reusable D3D12-private shader-visible descriptor allocator
- Consumes: `ID3D12Device`, `D3D12_CPU_DESCRIPTOR_HANDLE`,
  `D3D12_GPU_DESCRIPTOR_HANDLE`, queue fence values

- [x] **Step 1: Write source tests**

In `tests/RHI/D3D12TextureSourceTests.cpp`, assert that:

```cpp
CHECK(deviceSource.find("D3D12ShaderVisibleDescriptorAllocator") != std::string::npos);
CHECK(deviceSource.find("m_RendererSrvAllocator") != std::string::npos);
CHECK(deviceSource.find("m_ImGuiSrvAllocator") != std::string::npos);
CHECK(deviceSource.find("m_ImGuiSrvDescriptorHeap") == std::string::npos);
```

This test intentionally prevents the old "ImGui heap owns material SRVs"
shape from returning.

- [x] **Step 2: Implement allocator type**

Use this private shape:

```cpp
namespace Ant::D3D12
{
    struct D3D12ShaderVisibleDescriptor
    {
        D3D12_CPU_DESCRIPTOR_HANDLE m_Cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE m_Gpu{};
        std::uint32_t m_Index = 0;
    };

    class D3D12ShaderVisibleDescriptorAllocator final
    {
    public:
        void Initialize(ID3D12Device* device, std::uint32_t descriptorCount, const char* debugName);
        D3D12ShaderVisibleDescriptor Allocate();
        void Free(D3D12ShaderVisibleDescriptor descriptor);
        void DeferredFree(D3D12ShaderVisibleDescriptor descriptor, std::uint64_t fenceValue);
        void Retire(std::uint64_t completedFenceValue);
        ID3D12DescriptorHeap* GetHeap() const noexcept;
        bool Owns(D3D12_GPU_DESCRIPTOR_HANDLE handle) const noexcept;
    };
}
```

Keep implementation private to D3D12RHI. Do not add this to public RHI.

- [x] **Step 3: Replace device heap fields**

In `D3D12Device`, replace the old ImGui-named descriptor fields with:

```cpp
static constexpr std::uint32_t RendererSrvDescriptorCount = 256;
static constexpr std::uint32_t ImGuiSrvDescriptorCount = 64;
D3D12ShaderVisibleDescriptorAllocator m_RendererSrvAllocator;
D3D12ShaderVisibleDescriptorAllocator m_ImGuiSrvAllocator;
```

Renderer material textures allocate from `m_RendererSrvAllocator`. ImGui font
and DebugUI-presentable image descriptors allocate from `m_ImGuiSrvAllocator`.

- [x] **Step 4: Verify Task 2**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntD3D12RHITests"
```

Expected: source tests pass once D3D12 compile is restored in Task 3.

## Task 3: D3D12 Texture Views And Material Binding

**Files:**

- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.cpp`
- Modify: `engine/Runtime/Renderer/Private/MaterialRenderResource.cpp`
- Modify: `tests/Renderer/StaticMeshRenderResourceTests.cpp`
- Modify: `tests/Renderer/BasePassProcessorTests.cpp`

**Interfaces:**

- Consumes: `IRHIShaderResourceView`
- Produces: `D3D12ShaderResourceView` private implementation
- Produces: material binding path with no raw descriptor value in Renderer

- [x] **Step 1: Write failing material-binding tests**

Update renderer tests to expect:

```cpp
REQUIRE(commandList.m_MaterialBindings[0].m_BaseColor.m_View != nullptr);
CHECK(commandList.m_MaterialBindings[0].m_BaseColor.m_Sampler != nullptr);
CHECK(commandList.m_MaterialBindings[0].m_BaseColor.m_View->GetTexture().GetDesc().m_Width == 2u);
```

No renderer test should read `ShaderResourceViewHandle::m_Value`.

- [x] **Step 2: Implement `D3D12ShaderResourceView`**

`D3D12Texture` should own a default view when
`TextureUsage::ShaderResource` is present. The view object stores:

```cpp
class D3D12ShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
{
public:
    const Ant::RHI::IRHITexture& GetTexture() const noexcept override;
    std::string_view GetDebugName() const noexcept override;
    D3D12_GPU_DESCRIPTOR_HANDLE GetGpuDescriptor() const noexcept;
    D3D12_CPU_DESCRIPTOR_HANDLE GetCpuDescriptor() const noexcept;
};
```

The GPU descriptor accessor remains D3D12-private.

- [x] **Step 3: Bind material views in DrawMesh**

`D3D12CommandList::SetMaterialBinding()` validates that
`m_BaseColor.m_View` and `m_BaseColor.m_Sampler` are D3D12-owned objects.
`D3D12MeshPipeline::DrawMesh()` gets the GPU descriptor through the D3D12
private view type and calls `SetGraphicsRootDescriptorTable`.

- [x] **Step 4: Verify Task 3**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests AntRendererTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntD3D12RHITests|AntRendererTests"
```

Expected: D3D12 material texture tests and renderer binding tests pass.

## Task 4: DebugUI Image Presenter

**Files:**

- Modify: `engine/Runtime/DebugUI/Public/DebugUIFrame.h`
- Modify: `engine/Runtime/DebugUI/Public/DebugUISystem.h`
- Modify: `engine/Runtime/DebugUI/Private/DebugUISystem.cpp`
- Modify: `engine/Runtime/DebugUI/Private/D3D12DebugUIBackend.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Public/D3D12RHI.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorViewportPanel.cpp`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `tests/DebugUI/DebugUISystemTests.cpp`
- Modify: `tests/Editor/EditorCoreTests.cpp`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`

**Interfaces:**

- Consumes: `DebugUIViewportImage::m_TextureView`
- Produces: `IDebugUIImageRenderer::DrawImage`
- Removes: public `DebugUIViewportImage::m_TextureId`

- [x] **Step 1: Write failing boundary tests**

Update tests to assert:

```cpp
CHECK(debugUIFrameHeader.find("m_TextureView") != std::string::npos);
CHECK(debugUIFrameHeader.find("m_TextureId") == std::string::npos);
CHECK(editorViewportSource.find("ImTextureID") == std::string::npos);
CHECK(editorViewportSource.find("m_ImageRenderer->DrawImage") != std::string::npos);
```

- [x] **Step 2: Add image renderer interface**

Add `IDebugUIImageRenderer` to `DebugUIFrame.h`. In
`DebugUISystem::DrawPanels`, copy the incoming frame context, set
`m_ImageRenderer` to the backend if it implements the interface, and pass the
local context to panels.

- [x] **Step 3: Implement D3D12 image draw bridge**

Extend `IImGuiD3D12Bridge` with a method that draws a RHI view through ImGui
without exposing `ImTextureID` publicly:

```cpp
virtual bool DrawImGuiImage(
    const Ant::RHI::IRHIShaderResourceView& view,
    float width,
    float height) = 0;
```

`D3D12Device` maps the D3D12 view into the ImGui descriptor allocator. If the
view's descriptor is not in the ImGui heap, create or refresh an ImGui-visible
copy before calling `ImGui::Image`.

- [x] **Step 4: Update AntEditor viewport panel**

`EditorViewportPanel` keeps ImGui layout calls, but image submission becomes:

```cpp
if (bImageReady && context.m_ImageRenderer != nullptr)
{
    context.m_ImageRenderer->DrawImage(context.m_RenderViewportImage, viewportSize.x, viewportSize.y);
}
else
{
    ImGui::InvisibleButton("SceneViewportCanvas", viewportSize);
}
```

The panel no longer casts texture handles.

- [x] **Step 5: Verify Task 4**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntDebugUITests AntEditorTests AntRendererTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntDebugUITests|AntEditorTests|AntRendererTests"
```

Expected: DebugUI and editor boundary tests pass with no public texture-id
dependency.

## Task 5: Restore Textured AntEditor Demo

**Files:**

- Modify: `programs/AntEditor/src/AntEditorDemoScene.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/Sandbox/src/SandboxDemoScene.h`
- Modify: `tests/Editor/AntEditorRunModeTests.cpp`
- Modify: `tests/Sandbox/SandboxModeTests.cpp`

**Interfaces:**

- Consumes: fixed material texture path
- Produces: AntEditor demo scene with textured front material

- [x] **Step 1: Write failing source tests**

Update source tests to require:

```cpp
CHECK(demoScene.find("#include \"TextureAsset.h\"") != std::string::npos);
CHECK(demoScene.find("BuildAntEditorCheckerTexture") != std::string::npos);
CHECK(demoScene.find("AntEditorTexturedTriangleMaterial") != std::string::npos);
CHECK(sandboxMain.find("!m_bEnableDebugUI") == std::string::npos);
```

- [x] **Step 2: Restore textured demo data**

Restore AntEditor front material to use the same small checker-style texture
pattern as Sandbox. Sandbox should not disable textured material when DebugUI
is enabled.

- [x] **Step 3: Verify Task 5**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntEditorTests|AntSandboxModeTests|AntSandboxDebugUISmoke|AntEditorRenderSmoke"
```

Expected: AntEditor render smoke and Sandbox DebugUI smoke pass without the
pure-color workaround.

## Task 6: Final Verification Gates

**Files:**

- No new implementation files beyond Tasks 1-5
- Review all touched files

- [x] **Step 1: Focused build**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests AntNullRHITests AntD3D12RHITests AntDebugUITests AntRendererTests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
```

Expected: all targets build.

- [x] **Step 2: Focused tests**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntRHITests|AntNullRHITests|AntD3D12RHITests|AntDebugUITests|AntRendererTests|AntEditorTests|AntSandboxModeTests|AntSandboxRenderSmoke|AntSandboxDebugUISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Expected: all focused tests pass.

- [x] **Step 3: Public boundary scan**

Run:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI|ShaderResourceViewHandle|m_TextureId|uintptr_t" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

Expected: no matches for backend/UI handle leaks in public boundaries.

- [x] **Step 4: Full build and full tests**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Expected: full build passes, full test suite passes, and diff whitespace check
has no errors. If sandbox restrictions produce `generate.stamp` or
`remove_all: Access is denied` noise, rerun the same explicit CMake/CTest
command in an unrestricted context before classifying it as a source
regression.

## Expected User-Visible Result

After implementation:

- Running AntEditor should show the textured front triangle in the editor
  viewport instead of the pure-color workaround.
- Running Sandbox with DebugUI enabled should keep the textured scene path.
- Renderer, DebugUI, and public RHI headers should no longer expose D3D12 or
  ImGui texture-handle details.
- Future Vulkan/Metal backends can implement their own view/binding lowering
  without changing Renderer or DebugUI panel code.

## Self-Review

- No placeholders remain in this plan.
- The plan covers the public RHI leak, D3D12 descriptor ownership, DebugUI
  image presentation, AntEditor workaround removal, and verification.
- The implementation intentionally avoids UE-scale RDG, bindless, multi-GPU,
  and material graph systems.
