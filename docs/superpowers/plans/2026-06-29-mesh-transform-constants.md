# Mesh Transform Constants Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add the first camera-driven mesh transform path so Sandbox static meshes are transformed by `LocalToWorld * ViewProjection` on the GPU instead of treating mesh positions as clip-space.

**Architecture:** Keep `DrawMeshDesc` as a mesh draw packet and add a small RHI mesh transform constants binding API. `SceneRenderer` owns scene extraction and binds per-draw constants; D3D12 implements the binding with VS-visible root constants, not a full CBV/uniform-buffer allocator yet.

**Tech Stack:** C++20, CMake, Catch2, Ant `Scene`, `RenderCore`, `Renderer`, `RHI`, Windows D3D12 root constants.

---

## File Structure

- Modify `engine/Runtime/RHI/Public/RHIFrame.h`
  - Add backend-neutral `MeshTransformConstants` storing two row-major 4x4 float matrices.
- Modify `engine/Runtime/RHI/Public/RHIDevice.h`
  - Add `IRHICommandList::SetMeshTransformConstants`.
- Modify `engine/Runtime/RenderCore/Public/RenderMesh.h`
  - Add local-to-world storage to `RenderMesh`.
  - Add a conversion helper that produces `MeshTransformConstants` from a `RenderCamera`.
- Modify `engine/Runtime/Renderer/Public/SceneRenderer.h`
  - Store per-static-mesh local-to-world matrices alongside render resources.
- Modify `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
  - Extract `StaticMeshComponent::GetWorldTransform()` into the render packet.
  - Bind mesh constants before each mesh draw.
- Modify `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
  - Bind identity mesh constants for the internal demo mesh fallback.
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.h`
  - Store current mesh transform state on the command list.
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
  - Implement `SetMeshTransformConstants` and require finite constants before `DrawMesh`.
- Create `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshTransformState.h`
  - Header-only private helper for missing/non-finite constants validation.
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.h`
  - Pass mesh transform constants into mesh pipeline draw.
- Modify `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.cpp`
  - Add mesh root constants and use `mul(mul(float4(Position, 1), LocalToWorld), ViewProjection)`.
- Modify `tests/RHI/RHITests.cpp`
  - Test command-list constant binding on the backend-neutral fake command list.
- Modify `tests/RenderCore/RenderFrameTests.cpp`
  - Test `RenderMesh` local-to-world and camera-to-RHI constants conversion.
- Modify `tests/Renderer/StaticMeshRenderResourceTests.cpp`
  - Test `SceneRenderer` binds camera-driven constants before drawing each static mesh.
- Create `tests/RHI/D3D12MeshTransformStateTests.cpp`
  - Test D3D12 private validation for missing and non-finite constants.
- Modify `tests/CMakeLists.txt`
  - Add the Windows-only D3D12 validation test target.
- Modify `docs/architecture/milestone-3-runtime.md`
  - Update the Milestone 3 limitation and verification notes.

---

### Task 1: RHI Mesh Constants Contract

**Files:**
- Modify: `engine/Runtime/RHI/Public/RHIFrame.h`
- Modify: `engine/Runtime/RHI/Public/RHIDevice.h`
- Modify: `tests/RHI/RHITests.cpp`
- Modify: `tests/RenderCore/RenderFrameTests.cpp`

- [ ] **Step 1: Write the failing RHI command-list test**

Append this behavior to `tests/RHI/RHITests.cpp`:

```cpp
TEST_CASE("RHI command list records mesh transform constants", "[RHI]")
{
    TestCommandList commandList;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[12] = 10.0f;
    constants.m_ViewProjection[0] = 2.0f;

    commandList.SetMeshTransformConstants(constants);

    REQUIRE(commandList.m_bHasMeshTransformConstants);
    CHECK(commandList.m_LastMeshTransformConstants.m_LocalToWorld[12] == Catch::Approx(10.0f));
    CHECK(commandList.m_LastMeshTransformConstants.m_ViewProjection[0] == Catch::Approx(2.0f));
}
```

Also extend `TestCommandList` in the same file with the wished-for members and override:

```cpp
void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
{
    m_LastMeshTransformConstants = constants;
    m_bHasMeshTransformConstants = true;
}

bool m_bHasMeshTransformConstants = false;
Ant::RHI::MeshTransformConstants m_LastMeshTransformConstants;
```

- [ ] **Step 2: Run the focused tests and verify RED**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests
```

Expected: build fails because `MeshTransformConstants` and `SetMeshTransformConstants` do not exist.

- [ ] **Step 3: Add the minimal RHI contract**

Add to `engine/Runtime/RHI/Public/RHIFrame.h`:

```cpp
struct MeshTransformConstants
{
    float m_LocalToWorld[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
    float m_ViewProjection[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
};
```

Add to `IRHICommandList` in `engine/Runtime/RHI/Public/RHIDevice.h` before `DrawMesh`:

```cpp
virtual void SetMeshTransformConstants(const MeshTransformConstants& constants) = 0;
```

Update every existing test fake command list with a trivial override that records or ignores the constants.

- [ ] **Step 4: Verify GREEN for RHI**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R AntRHITests
```

Expected: `AntRHITests` passes.

---

### Task 2: RenderCore Mesh-To-Constants Conversion

**Files:**
- Modify: `engine/Runtime/RenderCore/Public/RenderMesh.h`
- Modify: `tests/RenderCore/RenderFrameTests.cpp`

- [ ] **Step 1: Write the failing RenderCore test**

Extend `RenderMesh converts plain render packet data to an RHI draw` in `tests/RenderCore/RenderFrameTests.cpp`:

```cpp
Ant::Render::RenderCamera camera;
camera.m_ViewProjectionMatrix = Ant::Math::Matrix4x4(
    2.0, 0.0, 0.0, 0.0,
    0.0, 3.0, 0.0, 0.0,
    0.0, 0.0, 4.0, 0.0,
    5.0, 6.0, 7.0, 1.0);

Ant::Render::RenderMesh mesh{
    .m_VertexBuffer = &vertices,
    .m_IndexBuffer = &indices,
    .m_VertexStrideInBytes = 12,
    .m_VertexCount = 3,
    .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
    .m_IndexCount = 3,
};
mesh.m_LocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(10.0, 20.0, 30.0));

const Ant::RHI::MeshTransformConstants constants = mesh.ToMeshTransformConstants(camera);

CHECK(constants.m_LocalToWorld[12] == Catch::Approx(10.0f));
CHECK(constants.m_LocalToWorld[13] == Catch::Approx(20.0f));
CHECK(constants.m_LocalToWorld[14] == Catch::Approx(30.0f));
CHECK(constants.m_ViewProjection[0] == Catch::Approx(2.0f));
CHECK(constants.m_ViewProjection[5] == Catch::Approx(3.0f));
```

- [ ] **Step 2: Run the focused test and verify RED**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRenderCoreTests
```

Expected: build fails because `RenderMesh::m_LocalToWorld` and `ToMeshTransformConstants` do not exist.

- [ ] **Step 3: Implement the conversion helper**

In `engine/Runtime/RenderCore/Public/RenderMesh.h`:

```cpp
Ant::Math::Matrix4x4 m_LocalToWorld = Ant::Math::Matrix4x4::Identity();

static void CopyMatrixToFloatArray(const Ant::Math::Matrix4x4& matrix, float* outValues) noexcept
{
    for (int row = 0; row < 4; ++row)
    {
        for (int column = 0; column < 4; ++column)
        {
            outValues[(row * 4) + column] = static_cast<float>(matrix.At(row, column));
        }
    }
}

Ant::RHI::MeshTransformConstants ToMeshTransformConstants(const RenderCamera& camera) const noexcept
{
    Ant::RHI::MeshTransformConstants constants;
    CopyMatrixToFloatArray(m_LocalToWorld, constants.m_LocalToWorld);
    CopyMatrixToFloatArray(camera.m_ViewProjectionMatrix, constants.m_ViewProjection);
    return constants;
}
```

Keep `ToDrawMeshDesc()` unchanged except for continuing to copy only vertex/index draw metadata.

- [ ] **Step 4: Verify GREEN for RenderCore**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRenderCoreTests
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R AntRenderCoreTests
```

Expected: `AntRenderCoreTests` passes.

---

### Task 3: SceneRenderer Binds Camera-Driven Constants

**Files:**
- Modify: `engine/Runtime/Renderer/Public/SceneRenderer.h`
- Modify: `engine/Runtime/Renderer/Private/SceneRenderer.cpp`
- Modify: `engine/Runtime/Renderer/Private/FirstLightRenderer.cpp`
- Modify: `tests/Renderer/StaticMeshRenderResourceTests.cpp`

- [ ] **Step 1: Write the failing Renderer test**

Update `TestCommandList` in `tests/Renderer/StaticMeshRenderResourceTests.cpp`:

```cpp
void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
{
    m_MeshTransformConstants.push_back(constants);
}

std::vector<Ant::RHI::MeshTransformConstants> m_MeshTransformConstants;
```

In `SceneRenderer extracts camera and static mesh components into drawable render resources`, give the mesh component a non-identity transform and assert the bound constants:

```cpp
staticMesh.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0));

sceneRenderer.Draw(commandList);

REQUIRE(commandList.m_MeshTransformConstants.size() == 1);
CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[12] == Catch::Approx(4.0f));
CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[13] == Catch::Approx(5.0f));
CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[14] == Catch::Approx(6.0f));
CHECK(commandList.m_MeshTransformConstants[0].m_ViewProjection[0] ==
    Catch::Approx(static_cast<float>(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.At(0, 0))));
```

- [ ] **Step 2: Run the focused test and verify RED**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests
```

Expected: build or test fails because `SceneRenderer` does not bind mesh constants and `RenderMesh` does not carry local-to-world yet.

- [ ] **Step 3: Extract and bind per-mesh local-to-world**

In `engine/Runtime/Renderer/Public/SceneRenderer.h`, add:

```cpp
std::vector<Ant::Math::Matrix4x4> m_StaticMeshLocalToWorld;
```

Include `Math/Matrix.h`.

In `SceneRenderer::Build`, when a valid static mesh component is accepted, push:

```cpp
staticMeshLocalToWorld.push_back(staticMeshComponent->GetWorldTransform().ToMatrixWithScale());
```

Assign `m_StaticMeshLocalToWorld` only after the full build succeeds, matching the resource vector local-build pattern.

In `SceneRenderer::Draw`, before each draw:

```cpp
Ant::Render::RenderMesh mesh = resource->GetRenderMesh();
mesh.m_LocalToWorld = m_StaticMeshLocalToWorld[index];
commandList.SetMeshTransformConstants(mesh.ToMeshTransformConstants(m_Camera));
commandList.DrawMesh(mesh.ToDrawMeshDesc());
```

If there is no camera, use the default identity `RenderCamera` so the path remains deterministic.

In `FirstLightRenderer.cpp`, bind identity constants before drawing `m_DemoMeshResource` in the no-world fallback:

```cpp
Ant::Render::RenderMesh mesh = m_DemoMeshResource->GetRenderMesh();
Ant::Render::RenderCamera camera;
commandList->SetMeshTransformConstants(mesh.ToMeshTransformConstants(camera));
commandList->DrawMesh(mesh.ToDrawMeshDesc());
```

- [ ] **Step 4: Verify GREEN for Renderer**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRendererTests AntSandbox
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R AntRendererTests
```

Expected: `AntRendererTests` passes and `AntSandbox` builds.

---

### Task 4: D3D12 Root Constants And Validation

**Files:**
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshTransformState.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Pipeline.cpp`
- Create: `tests/RHI/D3D12MeshTransformStateTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing D3D12 private validation tests**

Create `tests/RHI/D3D12MeshTransformStateTests.cpp`:

```cpp
#include "D3D12MeshTransformState.h"

#include <catch_amalgamated.hpp>
#include <limits>

TEST_CASE("D3D12 mesh transform state rejects missing constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state rejects non-finite constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[0] = std::numeric_limits<float>::quiet_NaN();

    state.Set(constants);

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state accepts finite constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[12] = 1.0f;

    state.Set(constants);

    CHECK(state.GetForDraw().m_LocalToWorld[12] == Catch::Approx(1.0f));
}
```

Add a Windows-only test target in `tests/CMakeLists.txt`:

```cmake
if(WIN32)
  ant_add_test_executable(AntD3D12RHITests
    RHI/D3D12MeshTransformStateTests.cpp
  )

  target_include_directories(AntD3D12RHITests PRIVATE
    ${PROJECT_SOURCE_DIR}/engine/Runtime/RHI/Backends/D3D12RHI/Private
  )

  target_link_libraries(AntD3D12RHITests PRIVATE
    Ant::D3D12RHI
  )
endif()
```

- [ ] **Step 2: Run the D3D12 test target and verify RED**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests
```

Expected: configure/build fails because `D3D12MeshTransformState.h` does not exist.

- [ ] **Step 3: Implement private D3D12 mesh transform state**

Create `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12MeshTransformState.h`:

```cpp
#pragma once

#include "RHIFrame.h"

#include <cmath>
#include <stdexcept>

namespace Ant::D3D12
{
    inline bool IsFiniteMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) noexcept
    {
        for (float value : constants.m_LocalToWorld)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        for (float value : constants.m_ViewProjection)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }
        return true;
    }

    class D3D12MeshTransformState final
    {
    public:
        void Reset() noexcept { m_bHasConstants = false; }
        void Set(const Ant::RHI::MeshTransformConstants& constants) noexcept
        {
            m_Constants = constants;
            m_bHasConstants = true;
        }
        const Ant::RHI::MeshTransformConstants& GetForDraw() const
        {
            if (!m_bHasConstants)
            {
                throw std::runtime_error("D3D12 DrawMesh requires mesh transform constants");
            }
            if (!IsFiniteMeshTransformConstants(m_Constants))
            {
                throw std::runtime_error("D3D12 DrawMesh received non-finite mesh transform constants");
            }
            return m_Constants;
        }

    private:
        Ant::RHI::MeshTransformConstants m_Constants;
        bool m_bHasConstants = false;
    };
}
```

- [ ] **Step 4: Wire D3D12 command-list state**

In `D3D12CommandQueue.h`, include `D3D12MeshTransformState.h`, add override:

```cpp
void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override;
```

and add member:

```cpp
D3D12MeshTransformState m_MeshTransformState;
```

In `D3D12CommandQueue.cpp`:

```cpp
void D3D12CommandList::Begin()
{
    ...
    m_MeshTransformState.Reset();
}

void D3D12CommandList::SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants)
{
    if (!m_bOpen)
    {
        throw std::runtime_error("SetMeshTransformConstants called before command list Begin");
    }
    m_MeshTransformState.Set(constants);
}
```

In `DrawMesh`, get the constants before calling the mesh pipeline:

```cpp
const Ant::RHI::MeshTransformConstants& constants = m_MeshTransformState.GetForDraw();
```

- [ ] **Step 5: Add D3D12 root constants and shader transform**

In `D3D12Pipeline.cpp`, create a mesh root signature with one root constants parameter:

```cpp
D3D12_ROOT_PARAMETER rootParameter{};
rootParameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
rootParameter.Constants.ShaderRegister = 0;
rootParameter.Constants.RegisterSpace = 0;
rootParameter.Constants.Num32BitValues = 32;
rootParameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
```

Use it only for `D3D12MeshPipeline`. Keep the legacy triangle pipeline on an empty root signature.

Change the mesh shader VS:

```hlsl
cbuffer MeshTransformConstants : register(b0)
{
    row_major float4x4 LocalToWorld;
    row_major float4x4 ViewProjection;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.Position = mul(mul(float4(input.Position, 1.0f), LocalToWorld), ViewProjection);
    return output;
}
```

In `D3D12MeshPipeline::DrawMesh`, set the constants before the indexed draw:

```cpp
commandList->SetGraphicsRoot32BitConstants(0, 32, constants.m_LocalToWorld, 0);
```

Pass `constants` through `D3D12CommandList::DrawMesh` into the mesh pipeline.

- [ ] **Step 6: Verify GREEN for D3D12**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntD3D12RHITests AntSandbox
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntD3D12RHITests|AntSandboxRenderSmoke"
```

Expected: D3D12 validation tests and Sandbox render smoke pass.

---

### Task 5: Documentation And Final Verification

**Files:**
- Modify: `docs/architecture/milestone-3-runtime.md`

- [ ] **Step 1: Update Milestone 3 runtime notes**

Change the current limitation:

```markdown
- `CameraComponent` and `StaticMeshComponent` transforms are extracted and
  tested, but they do not yet drive GPU object/world/view/projection constants.
```

to:

```markdown
- Mesh rendering now binds a minimal per-draw `LocalToWorld` plus
  `ViewProjection` constant path. It is intentionally implemented as D3D12 root
  constants through the RHI command list, not as the final uniform-buffer or
  descriptor-heap allocator.
```

Add `AntD3D12RHITests` to the verification list.

- [ ] **Step 2: Run final verification**

Run:

```powershell
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'D:\VS2026\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
rg -n "#include <(windows|d3d12|dxgi|wrl)|ID3D|IDXGI|Microsoft::WRL|HWND" engine/Runtime/RHI/Public engine/Runtime/Renderer/Public engine/Runtime/RenderCore/Public
```

Expected:

- build exits 0;
- all CTest tests pass;
- `--smoke-render` exits 0 and logs `Scene renderer built 1 static mesh draws`;
- public-header boundary grep has no matches.

---

## Self-Review Notes

- Spec coverage: this closes the Milestone 3 gap documented in `docs/architecture/milestone-3-runtime.md`: camera/static mesh transforms now drive GPU constants.
- Scope control: this does not add materials, depth, descriptor heaps, a render graph, per-frame uniform allocators, dynamic world re-extraction, or resource caching.
- Type consistency: RHI uses raw float arrays; RenderCore converts from `Ant::Math::Matrix4x4` into those arrays; D3D12 consumes exactly 32 root constants.
- Boundary check: `RHI/Public`, `RenderCore/Public`, and `Renderer/Public` stay D3D12-free.
