# Milestone 7 Landing Plan And Closure

This document records the Milestone 7 renderer landing route and the final
shape that landed on `master`. Milestone 7 learned from Unreal Engine 5.8's
renderer boundaries without importing UE's material-system scale or historical
renderer debt.

Status: closed. Runtime closure evidence is captured in
`docs/architecture/milestone-7-closure.md`.

The target flow is:

```text
StaticMeshComponent material reference
  -> renderer-owned material and texture resources
  -> MeshBatch material binding
  -> BasePassProcessor shader contract
  -> RHI texture, sampler, and uniform binding
  -> D3D12RHI / NullRHI backend behavior
```

## Decision

Milestone 7 landed in the planned order: material and texture data plus binding
contracts first, lighting last after texture sampling was real in D3D12 and
validated in NullRHI.

The current draft in
`docs/architecture/milestone-7-material-texture-shader-lighting.md` has the
right scope, but the landing order should be:

1. Asset material and texture contracts.
2. Mesh UV/normal data and demo mesh format support.
3. Scene material references.
4. RHI texture upload, sampler, and material binding.
5. Base-pass shader boundary plus D3D12 texture sampling.
6. Renderer material and texture resources.
7. Sandbox and AntEditor demo material migration.
8. Minimal directional light and base-pass lighting.

## UE Reference Shape

Useful UE 5.8 anchors:

- `UMeshComponent::OverrideMaterials` stores component-side material
  references.
- `FStaticMeshSceneProxy` flattens mesh sections and material slots into
  render-thread data.
- `FMeshBatch::MaterialRenderProxy` carries the render-side material proxy with
  the mesh batch.
- `FBasePassMeshProcessor::AddMeshBatch`, `TryAddMeshBatch`, and `Process`
  resolve material features, select base-pass shaders, and build draw commands.
- `FMeshMaterialShader` separates mesh, material, view, primitive, and pass
  bindings.
- `FRHITexture`, `FRHIShaderResourceView`, and `FRHISamplerState` keep texture,
  view, and sampler concepts backend-neutral.
- `FForwardLightUniformParameters` keeps direct-light data as base-pass uniform
  input.

AntEngine should copy those boundaries, not these UE systems:

- material graph;
- dynamic material instances;
- shader parameter macro reflection;
- shader maps and derived-data cache;
- large permutation matrix;
- PSO precache;
- Substrate, DBuffer, translucency routing, and lightmap policies;
- virtual textures, mip streaming, bindless, UAVs, and texture view caches;
- deferred lighting, shadows, clustered lights, GPUScene, Nanite, Lumen, ray
  tracing, or path tracing.

## Landed AntEngine Shape

The closed M7 shape is:

- `TextureAsset` and `MaterialAsset` provide immutable CPU-side material data.
- `StaticMeshVertex` carries position, UV, and normal data.
- `StaticMeshComponent` references `MaterialAsset` and preserves the base-color
  compatibility adapter.
- `IRHIShaderResourceView`, `TextureInitialData`, `SamplerDesc`,
  `IRHISampler`, and `MaterialBinding` keep material sampling backend-neutral.
- `BasePass.ash` owns the first explicit base-pass shader source boundary.
- D3D12RHI uploads initial texture pixels, creates typed SRVs, binds textured
  and untextured base-pass pipelines, and tracks sampled texture lifetime.
- D3D12 material SRVs and ImGui image SRVs use separate private descriptor
  allocators.
- DebugUI presents viewport images through RHI views instead of public
  `ImTextureID` or raw descriptor handles.
- NullRHI validates the same material texture, sampler, and draw ordering path
  without native GPU objects.
- `MaterialRenderResource`, `MeshMaterialData`, `MeshBatch`, and
  `BasePassProcessor` carry material data through the renderer-owned scene.
- Sandbox and AntEditor demo scenes use material assets, checker textures, and
  a minimal directional light.

## Rules

- Asset CPU data must not depend on RHI, RenderCore, Renderer, or Scene.
- Scene remains renderer-free and RHI-free.
- Treat `MaterialAsset` and `TextureAsset` as immutable for this milestone.
- Component material revision changes when the material pointer changes.
- Migration priority is explicit:
  `MaterialAsset` > component base-color adapter > default material.
- `MeshBatch` must not upload textures, choose shaders, or allocate descriptors.
- Renderer must not include or link concrete backend targets.
- Do not introduce a global asset manager yet.
- Do not expand RenderGraph into a full UE RDG clone.

## Workstream 1: Asset Contracts

Files:

- Create `engine/Runtime/Asset/Public/TextureAsset.h`
- Create `engine/Runtime/Asset/Private/TextureAsset.cpp`
- Create `engine/Runtime/Asset/Public/MaterialAsset.h`
- Create `engine/Runtime/Asset/Private/MaterialAsset.cpp`
- Modify `engine/Runtime/Asset/CMakeLists.txt`
- Modify `tests/Asset`

Behavior:

- `TextureAsset` stores 2D pixels, width, height, format, row pitch, and debug
  name.
- First texture format should map cleanly to RGBA8 unorm without exposing RHI
  types from Asset.
- `MaterialAsset` stores base color plus optional
  `std::shared_ptr<const TextureAsset>` albedo texture.
- Constructors validate dimensions, format, row pitch, and pixel byte count.
- No asset database or hot reload.

Verification:

- asset tests cover valid texture creation, invalid dimensions, invalid byte
  count, row pitch, debug name, base color, and optional texture reference.
- public Asset headers stay free of RHI, Renderer, RenderCore, D3D12, and
  platform headers.

## Workstream 2: Mesh UV And Normal Data

Files:

- Modify `engine/Runtime/Asset/Public/StaticMeshAsset.h`
- Modify `engine/Runtime/Asset/Private/StaticMeshAsset.cpp`
- Modify `engine/Runtime/Asset/Private/AntMeshLoader.cpp`
- Modify `engine/Runtime/Renderer/Private/StaticMeshRenderResource.cpp`
- Modify `tests/Asset`
- Modify `tests/Renderer`

Behavior:

- `StaticMeshVertex` gains UVs.
- Normals should be added before the lighting slice. Adding them here is
  preferred so textured and lit paths use the same vertex layout.
- Preserve existing `.antmesh` version 1 fixtures.
- Add either `ANTMESH 2` or optional `texcoords` / `normals` sections.
- `StaticMeshRenderResource` packs the expanded vertex layout.

Verification:

- v1 loader tests still pass.
- new loader tests validate UV and normal counts.
- renderer tests prove the new stride and draw validation are intentional.

## Workstream 3: Scene Material Reference

Files:

- Modify `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- Modify `engine/Runtime/Scene/Private/StaticMeshComponent.cpp`
- Modify `tests/Scene/SceneLifecycleTests.cpp`

Behavior:

- `StaticMeshComponent` stores `std::shared_ptr<const MaterialAsset>`.
- `SetMaterial` advances material revision only when the pointer changes.
- clearing material advances material revision.
- `SetMaterialBaseColor` remains as a compatibility adapter.
- Scene does not include Renderer, RenderCore, RHI, D3D12, or platform headers.

Verification:

- same-material no-op revision test;
- changed material revision test;
- cleared material revision test;
- base-color fallback test.

## Workstream 4: RHI Binding Contract

Files:

- Modify `engine/Runtime/RHI/Public/RHIResource.h`
- Modify `engine/Runtime/RHI/Public/RHIFrame.h`
- Modify `engine/Runtime/RHI/Public/RHIDevice.h`
- Modify `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- Modify `tests/RHI`

Behavior:

- add `TextureInitialData` or equivalent CPU pixel upload contract;
- add minimal `SamplerDesc` and `IRHISampler` or a small sampler handle;
- add a base-pass material binding struct with:
  - optional texture or SRV handle;
  - sampler;
  - flags such as `HasAlbedoTexture`;
  - base color still in uniform data for the first version;
- command lists can bind material data before `DrawMesh`;
- NullRHI validates active render pass, backend ownership, shader-resource
  texture usage, sampler validity, and draw ordering.

Verification:

- `AntRHITests` cover public structs and fake command-list record path.
- `AntNullRHITests` cover valid binding and failure paths.

## Workstream 5: Shader Boundary And D3D12 Sampling

Files:

- Create `engine/Shaders/Private/BasePass.ash` or equivalent
- Create `engine/Runtime/RenderCore/Public/BasePassShaderTypes.h` or equivalent
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.*`
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Texture.*`
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.*`
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.*`
- Modify `tests/RHI`

Behavior:

- base-pass shader source lives outside a large C++ string literal;
- first shader modes are `BaseColorOnly` and `TexturedBaseColor`;
- D3D12 root signature adds one SRV and one sampler binding;
- D3D12 can upload initial texture data to a texture resource;
- sampled textures are tracked for command-list lifetime like vertex/index
  buffers;
- material descriptor ownership must be named as renderer/material ownership,
  even if the first implementation temporarily reuses existing descriptor
  plumbing.

Verification:

- source tests confirm shader source is no longer a monolithic pipeline string;
- D3D12 tests cover initial texture data, row pitch, SRV creation, sampler
  binding, root-signature binding, and sampled texture lifetime tracking;
- shader source tests cover material color, UV input, texture sampling, and
  fallback behavior.

## Workstream 6: Renderer Material Resources

Files:

- Create `engine/Runtime/Renderer/Public/MaterialRenderResource.h`
- Create `engine/Runtime/Renderer/Private/MaterialRenderResource.cpp`
- Modify `engine/Runtime/Renderer/Public/RenderScene.h`
- Modify `engine/Runtime/Renderer/Private/RenderScene.cpp`
- Modify `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify `engine/Runtime/Renderer/Private/BasePassProcessor.cpp`
- Modify `engine/Runtime/RenderCore/Public/MeshBatch.h`
- Modify `tests/Renderer`
- Modify `tests/RenderCore`

Behavior:

- renderer-owned material state stores base color, optional texture resource,
  sampler choice, and material revision;
- texture upload uses `RenderResource` lifecycle rules;
- material changes do not rebuild mesh vertex/index buffers;
- texture changes rebuild only material or texture resources;
- `MeshBatch` carries material binding data consumed by `BasePassProcessor`;
- sampled material textures stay in shader-resource state, are owned by
  `MaterialRenderResource`, and are tracked by D3D12 command-list lifetime
  rules. RenderGraph read textures remain for graph-owned frame resources such
  as the editor viewport texture.

Verification:

- material update without mesh rebuild;
- texture update without mesh rebuild;
- missing material fallback;
- binding order before draw;
- sampled texture binding and D3D12 lifetime tracking for material texture use.

## Workstream 7: Demo Migration

Files:

- Modify `programs/Sandbox/src/SandboxDemoScene.h`
- Modify `programs/AntEditor/src/AntEditorDemoScene.h`
- Modify `tests/Sandbox`
- Modify `tests/Editor` if needed

Behavior:

- demo meshes use `MaterialAsset`;
- at least one demo material uses a small procedural checker or color-stripe
  `TextureAsset`;
- the compatibility base-color adapter remains, but normal demo code uses
  material assets.

Verification:

- Sandbox and AntEditor render smoke tests run through D3D12.
- NullRHI smoke tests validate the same command flow.
- demo tests inspect material references or material-backed scene data instead
  of only component base colors.

## Workstream 8: Directional Light

Files:

- Create `engine/Runtime/Scene/Public/DirectionalLightComponent.h`
- Create `engine/Runtime/Scene/Private/DirectionalLightComponent.cpp`
- Modify `engine/Runtime/Scene/CMakeLists.txt`
- Create `engine/Runtime/RenderCore/Public/ForwardLightUniformData.h`
- Modify `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify `engine/Runtime/Renderer/Private/BasePassProcessor.cpp`
- Modify base-pass shader source
- Modify `tests/Scene`
- Modify `tests/Renderer`

Behavior:

- add a minimal directional light component with color, intensity, enabled flag,
  transform-derived direction, and revision;
- renderer sync gathers the first active directional light into a small forward
  light uniform payload;
- shader applies:
  `baseColor * lightColor * saturate(dot(normal, lightDirection))`;
- no shadows, attenuation, local light grid, sky light, fog, atmosphere, or
  light priority system.

Verification:

- Scene tests cover property revisions and direction derivation.
- Renderer tests cover light sync and uniform conversion.
- shader tests cover light direction/color fields.
- D3D12 and NullRHI smoke tests still pass.

## Focused Gate

Use the explicit CMake path on this machine:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntAssetTests|AntSceneTests|AntRHITests|AntNullRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
```

Public boundary check:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

Renderer concrete-backend check:

```powershell
rg -n "D3D12RHI|NullRHI|CreateD3D12Device|CreateNullDevice|GetFirstLightD3D12Device|Ant::D3D12RHI|Ant::NullRHI|ID3D|IDXGI|Vk[A-Z]" engine/Runtime/Renderer/CMakeLists.txt engine/Runtime/Renderer/Public engine/Runtime/Renderer/Private
```

Full merge gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

## Definition Of Done

Milestone 7 is complete when:

- material and texture asset data exist and have focused tests;
- static mesh data can carry UVs and normals;
- `StaticMeshComponent` can reference material data and advances material
  revisions on material changes;
- RHI exposes CPU texture upload, sampler, and material binding contracts;
- NullRHI validates texture/sampler/material binding on the same command path
  as D3D12;
- base-pass shader source and binding contract are no longer buried entirely in
  one D3D12 pipeline string;
- D3D12RHI can bind and sample one material texture in the base pass;
- renderer scene sync updates material and texture bindings without rebuilding
  unrelated mesh buffers;
- material textures have explicit graph read dependencies or an equivalently
  explicit resource access path;
- Sandbox and AntEditor demo scenes use material assets, with at least one
  visible textured material;
- a minimal directional light component path reaches base-pass shading;
- D3D12 render smoke tests prove the material, texture, and light path;
- NullRHI smokes validate command flow without native GPU objects;
- public boundary checks and full verification gates pass.

See `docs/architecture/milestone-7-closure.md` for the closure checklist,
verification commands, and remaining non-blocking debt.
