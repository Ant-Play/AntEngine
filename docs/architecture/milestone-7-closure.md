# Milestone 7 Closure

Status: closed on `master` after `4157d62 Implement milestone 7 landing
renderer slice`. M7.1 hardening has also landed the deterministic D3D12 pixel
gate and D3D12 static-buffer heap fix described in
`docs/architecture/milestone-7-hardening-plan.md`.

Date: 2026-07-07.

## Runtime Path

The closed M7 path is:

```text
MaterialAsset / TextureAsset
  -> StaticMeshComponent material reference
  -> SceneRenderer material sync
  -> MaterialRenderResource texture upload and sampler binding
  -> MeshBatch material binding
  -> BasePassProcessor uniform and binding submission
  -> IRHIShaderResourceView / IRHISampler / MaterialBinding
  -> D3D12RHI textured base pass and NullRHI validation
```

This keeps the UE-inspired boundaries that matter: component-side material
references, renderer-owned material resources, mesh-pass material payloads,
backend-neutral RHI views, and private D3D12 descriptor lowering. It does not
adopt UE's material graph, shader map cache, broad permutation system, bindless
stack, deferred lighting, shadows, or renderer-wide feature matrix.

## Landed Scope

- CPU-side `TextureAsset` and `MaterialAsset` contracts.
- Static mesh UV and normal vertex data.
- `StaticMeshComponent` material references and material revision tracking.
- RHI texture initial data, shader-resource views, samplers, and material
  binding.
- NullRHI validation for texture, sampler, backend ownership, and draw order.
- `BasePass.ash` as the first explicit base-pass shader source boundary.
- D3D12 initial texture upload, SRV creation, textured pipeline selection, and
  sampled texture lifetime tracking.
- Separate private D3D12 descriptor allocators for renderer SRVs and ImGui SRVs.
- DebugUI viewport image presentation through RHI views, without public
  `ImTextureID`, `m_TextureId`, or raw descriptor handles.
- Renderer-owned `MaterialRenderResource` and base-pass material submission.
- Sandbox and AntEditor textured demo materials.
- Minimal `DirectionalLightComponent` path into base-pass lighting.
- D3D12 static vertex/index buffers use default heap resources with one-shot
  upload staging. Uniform buffers and transient mesh uniforms remain upload
  heap resources.
- A D3D12-private deterministic pixel readback test renders the textured
  material plus direct-light path into an offscreen texture and checks the
  center pixel.

## Verification Snapshot

The closure audit used the explicit CMake path for this workstation:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntAssetTests|AntSceneTests|AntRHITests|AntNullRHITests|AntD3D12RHITests|AntRenderCoreTests|AntRendererTests|AntSandboxRenderSmoke|AntSandboxNullRHISmoke|AntEditorRenderSmoke|AntEditorNullRHISmoke"
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Results from the closure audit:

- Focused build passed after rerunning outside the restricted sandbox because
  the sandbox could not restore `out/build/windows-vs2026/CMakeFiles/generate.stamp`.
- Focused CTest passed: 11/11 tests.
- Full build passed after the same `generate.stamp` sandbox rerun.
- Full CTest passed: 21/21 tests.
- `git diff --check` reported no whitespace errors.

M7.1 hardening reran the same focused and full gates after adding the D3D12
default-heap buffer upload path and deterministic pixel readback gate:

- `AntD3D12RHITests` passed after first failing on the old upload-heap-only
  buffer path and missing readback helper.
- Focused build passed after the same `generate.stamp` sandbox rerun.
- Focused CTest passed: 11/11 tests.
- Full build passed after the same `generate.stamp` sandbox rerun.
- Full CTest passed: 21/21 tests.

## Boundary Checks

Public boundary scan:

```powershell
rg -n "#include <(windows|d3d12|dxgi|wrl|vulkan|imgui)|ID3D|IDXGI|Microsoft::WRL|HWND|Vk[A-Z]|ImGui|ImVec|ImTextureID|D3D12RHI|NullRHI|ShaderResourceViewHandle|m_TextureId|uintptr_t|Readback|readback" engine/Runtime/RHI/Public engine/Runtime/RenderCore/Public engine/Runtime/Renderer/Public engine/Runtime/DebugUI/Public engine/Runtime/Scene/Public engine/Runtime/Application/Public engine/Runtime/Asset/Public engine/Editor/AntEditor/Public
```

Closure result: no M7 material, texture, descriptor, or ImGui texture-handle
leaks remain in public boundaries, and the D3D12 readback helper remains
private to D3D12RHI. The only matches were pre-existing `std::uintptr_t`
window-message parameters in public application, renderer, and DebugUI message
forwarding APIs.

Renderer concrete-backend scan:

```powershell
rg -n "D3D12RHI|NullRHI|CreateD3D12Device|CreateNullDevice|GetFirstLightD3D12Device|Ant::D3D12RHI|Ant::NullRHI|ID3D|IDXGI|Vk[A-Z]|Readback|readback" engine/Runtime/Renderer/CMakeLists.txt engine/Runtime/Renderer/Public engine/Runtime/Renderer/Private
```

Closure result: no matches.

## Resolved Hardening Items

- `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Buffer.cpp` no longer uses
  upload heap resources for static vertex/index buffers. Those buffers now use
  default heap resources with synchronous one-shot upload staging.
- D3D12 now has a checked-in deterministic pixel readback gate for the M7
  textured material and direct-light path. The helper is private to D3D12RHI and
  does not create a public cross-RHI readback contract.

## Remaining Scope Boundaries

- The material path intentionally supports one albedo texture and one simple
  direct light. PBR, shadows, material graphs, asset databases, hot reload,
  mip streaming, and richer light systems remain out of M7 scope.
