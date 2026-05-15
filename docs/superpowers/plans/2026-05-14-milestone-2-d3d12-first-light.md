# Milestone 2 D3D12 First Light Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the first visible D3D12 rendering path for AntEngine: create a window-backed swap chain, clear the back buffer, draw one triangle, and render a small Dear ImGui overlay from Sandbox.

**Architecture:** Add the missing Runtime rendering layers in the order promised by the design spec: `RHI` defines API-neutral contracts, `D3D12RHI` implements the first backend, `RenderCore` owns frame-level render helpers, and `Renderer` owns the first drawing policy. `Application` remains responsible only for windows and messages; rendering consumes `IWindow::GetNativeHandle()` and must not move platform window ownership into renderer code.

**Tech Stack:** C++20, CMake, CTest, Catch2, Windows, Direct3D 12, DXGI, D3DCompiler, Dear ImGui official Win32/DX12 backends, Visual Studio 2026 via `G:\cmake-4.3.2-windows-x86_64`.

---

## Source Material

Use these AntEngine documents as the source of truth:

- `docs/superpowers/specs/2026-05-13-antengine-architecture-design.md`
- `docs/superpowers/plans/2026-05-13-milestone-0-repository-build-skeleton.md`
- `docs/superpowers/plans/2026-05-14-milestone-1-app-log-tests.md`
- `docs/architecture/module-map.md`
- `docs/architecture/coding-style.md`
- `docs/build.md`

Use these UE 5.7 files only as architectural references. Do not copy source:

- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\RHI\Public\DynamicRHI.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\RHI\Public\RHIResources.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\RHI\Public\RHICommandList.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\D3D12RHI\Private\D3D12Device.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\D3D12RHI\Private\D3D12Viewport.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\D3D12RHI\Private\D3D12CommandList.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\RenderCore\Public\RenderResource.h`

## Norms From The Design

- Keep module direction strict: `Core` and `Math` do not depend on rendering; `Application` does not own rendering; `Renderer` depends on `RenderCore`, `RHI`, `Math`, and `Core`; `Renderer` must not include D3D12 headers.
- Keep D3D12-specific includes and COM types inside `D3D12RHI` public or private files. The `RHI` public API must compile without Windows or D3D12 headers.
- Use `Ant` root namespace and module namespaces: `Ant::RHI`, `Ant::D3D12`, `Ant::Render`.
- Types use `PascalCase`, methods use `PascalCase`, members use `m_`, booleans may use `b`, and engine macros use `ANT_`.
- Prefer RAII and explicit ownership. GPU objects release through backend-owned lifetime rules; Milestone 2 waits for idle during shutdown instead of adding a full deferred deletion queue.
- Every task must build and test. GPU behavior is verified by Sandbox smoke commands because CTest should not require complex visual inspection.
- Borrow UE module shapes and naming intent, not UE implementation weight. Do not add UObject, Slate, RDG, RenderThread, RHIThread, PSO cache, shader library cooking, multi-GPU, ray tracing, PIX integration, or editor systems.

## File Structure

Create or modify these files:

```text
G:\AntEngine
  CMakeLists.txt
  README.md
  docs/
    architecture/
      module-map.md
    build.md
    superpowers/
      plans/
        2026-05-14-milestone-2-d3d12-first-light.md
  engine/
    Runtime/
      RHI/
        CMakeLists.txt
        include/
          Ant/
            RHI/
              RHI.h
              RHIDevice.h
              RHIFrame.h
              RHIResource.h
              RHISwapChain.h
        src/
          RHI.cpp
        Backends/
          D3D12RHI/
            CMakeLists.txt
            include/
              Ant/
                D3D12RHI/
                  D3D12RHI.h
            src/
              D3D12CommandQueue.cpp
              D3D12CommandQueue.h
              D3D12Device.cpp
              D3D12Device.h
              D3D12Fence.cpp
              D3D12Fence.h
              D3D12Helpers.cpp
              D3D12Helpers.h
              D3D12Pipeline.cpp
              D3D12Pipeline.h
              D3D12SwapChain.cpp
              D3D12SwapChain.h
              D3D12RHI.cpp
      RenderCore/
        CMakeLists.txt
        include/
          Ant/
            RenderCore/
              FrameRenderContext.h
              RenderFrame.h
        src/
          RenderFrame.cpp
      Renderer/
        CMakeLists.txt
        include/
          Ant/
            Renderer/
              FirstLightRenderer.h
        src/
          FirstLightRenderer.cpp
  programs/
    Sandbox/
      CMakeLists.txt
      src/
        Main.cpp
  tests/
    CMakeLists.txt
    RHI/
      RHITests.cpp
    RenderCore/
      RenderFrameTests.cpp
  third_party/
    ImGui/
      v1.92.8/
        CMakeLists.txt
        LICENSE.txt
        imgui.cpp
        imgui.h
        imgui_demo.cpp
        imgui_draw.cpp
        imgui_internal.h
        imgui_tables.cpp
        imgui_widgets.cpp
        imconfig.h
        imstb_rectpack.h
        imstb_textedit.h
        imstb_truetype.h
        backends/
          imgui_impl_dx12.cpp
          imgui_impl_dx12.h
          imgui_impl_win32.cpp
          imgui_impl_win32.h
```

## Task 1: RHI Contracts And Tests

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/RHI/CMakeLists.txt`
- Create: `engine/Runtime/RHI/include/Ant/RHI/RHI.h`
- Create: `engine/Runtime/RHI/include/Ant/RHI/RHIDevice.h`
- Create: `engine/Runtime/RHI/include/Ant/RHI/RHIFrame.h`
- Create: `engine/Runtime/RHI/include/Ant/RHI/RHIResource.h`
- Create: `engine/Runtime/RHI/include/Ant/RHI/RHISwapChain.h`
- Create: `engine/Runtime/RHI/src/RHI.cpp`
- Modify: `tests/CMakeLists.txt`
- Create: `tests/RHI/RHITests.cpp`

- [ ] **Step 1: Write the failing RHI tests**

Create `tests/RHI/RHITests.cpp`:

```cpp
#include <Ant/RHI/RHI.h>

#include <catch_amalgamated.hpp>

TEST_CASE("RHI format metadata describes back buffer formats", "[RHI]")
{
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::B8G8R8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::R8G8B8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::D24UnormS8Uint).m_bIsDepthStencil);
}

TEST_CASE("RHI viewport desc carries dimensions and depth range", "[RHI]")
{
    const Ant::RHI::ViewportDesc viewport(1280.0f, 720.0f);

    CHECK(viewport.m_Width == Catch::Approx(1280.0f));
    CHECK(viewport.m_Height == Catch::Approx(720.0f));
    CHECK(viewport.m_MinDepth == Catch::Approx(0.0f));
    CHECK(viewport.m_MaxDepth == Catch::Approx(1.0f));
}

TEST_CASE("RHI clear color stores normalized rgba values", "[RHI]")
{
    const Ant::RHI::ClearColor color(0.1f, 0.2f, 0.3f, 1.0f);

    CHECK(color.m_R == Catch::Approx(0.1f));
    CHECK(color.m_G == Catch::Approx(0.2f));
    CHECK(color.m_B == Catch::Approx(0.3f));
    CHECK(color.m_A == Catch::Approx(1.0f));
}
```

- [ ] **Step 2: Add a test target entry**

Append to `tests/CMakeLists.txt`:

```cmake
ant_add_test_executable(AntRHITests
  RHI/RHITests.cpp
)

target_link_libraries(AntRHITests PRIVATE
  Ant::RHI
)
```

- [ ] **Step 3: Run the failing test build**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: build fails because `Ant/RHI/RHI.h` and `Ant::RHI` do not exist.

- [ ] **Step 4: Add the RHI module to the root build**

Add after `add_subdirectory(engine/Runtime/Application)` in `CMakeLists.txt`:

```cmake
add_subdirectory(engine/Runtime/RHI)
```

- [ ] **Step 5: Create `engine/Runtime/RHI/CMakeLists.txt`**

```cmake
add_library(AntRHI STATIC
  include/Ant/RHI/RHI.h
  include/Ant/RHI/RHIDevice.h
  include/Ant/RHI/RHIFrame.h
  include/Ant/RHI/RHIResource.h
  include/Ant/RHI/RHISwapChain.h
  src/RHI.cpp
)

add_library(Ant::RHI ALIAS AntRHI)

target_include_directories(AntRHI PUBLIC
  include
)

target_link_libraries(AntRHI PUBLIC
  Ant::Core
)

ant_configure_target(AntRHI)
```

- [ ] **Step 6: Create the RHI public API**

Create `engine/Runtime/RHI/include/Ant/RHI/RHI.h`:

```cpp
#pragma once

#include <Ant/RHI/RHIDevice.h>
#include <Ant/RHI/RHIFrame.h>
#include <Ant/RHI/RHIResource.h>
#include <Ant/RHI/RHISwapChain.h>
```

Create `engine/Runtime/RHI/include/Ant/RHI/RHIFrame.h`:

```cpp
#pragma once

#include <cstdint>

namespace Ant::RHI
{
    enum class Format
    {
        Unknown,
        B8G8R8A8Unorm,
        R8G8B8A8Unorm,
        D24UnormS8Uint
    };

    struct FormatInfo
    {
        std::uint32_t m_BytesPerPixel = 0;
        bool m_bIsDepthStencil = false;
    };

    constexpr FormatInfo GetFormatInfo(Format format) noexcept
    {
        switch (format)
        {
        case Format::B8G8R8A8Unorm:
        case Format::R8G8B8A8Unorm:
            return FormatInfo{4, false};
        case Format::D24UnormS8Uint:
            return FormatInfo{4, true};
        default:
            return FormatInfo{};
        }
    }

    struct ClearColor
    {
        constexpr ClearColor() noexcept = default;
        constexpr ClearColor(float r, float g, float b, float a) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        float m_R = 0.0f;
        float m_G = 0.0f;
        float m_B = 0.0f;
        float m_A = 1.0f;
    };

    struct ViewportDesc
    {
        constexpr ViewportDesc() noexcept = default;
        constexpr ViewportDesc(float width, float height) noexcept
            : m_Width(width)
            , m_Height(height)
        {
        }

        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        float m_MinDepth = 0.0f;
        float m_MaxDepth = 1.0f;
    };

    struct FrameStatistics
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
    };
}
```

Create `engine/Runtime/RHI/include/Ant/RHI/RHIResource.h`:

```cpp
#pragma once

#include <cstdint>

namespace Ant::RHI
{
    class IRHIResource
    {
    public:
        virtual ~IRHIResource() = default;
    };

    class IRHIFence
    {
    public:
        virtual ~IRHIFence() = default;
        virtual std::uint64_t GetCompletedValue() const = 0;
        virtual void WaitForValue(std::uint64_t value) = 0;
    };
}
```

Create `engine/Runtime/RHI/include/Ant/RHI/RHISwapChain.h`:

```cpp
#pragma once

#include <Ant/RHI/RHIFrame.h>

#include <cstdint>

namespace Ant::RHI
{
    struct SwapChainDesc
    {
        void* m_NativeWindowHandle = nullptr;
        std::uint32_t m_Width = 1280;
        std::uint32_t m_Height = 720;
        std::uint32_t m_BackBufferCount = 2;
        Format m_Format = Format::B8G8R8A8Unorm;
        bool m_bEnableVSync = true;
    };

    class IRHISwapChain
    {
    public:
        virtual ~IRHISwapChain() = default;
        virtual std::uint32_t GetCurrentBackBufferIndex() const = 0;
        virtual void Resize(std::uint32_t width, std::uint32_t height) = 0;
        virtual void Present(bool bEnableVSync) = 0;
    };
}
```

Create `engine/Runtime/RHI/include/Ant/RHI/RHIDevice.h`:

```cpp
#pragma once

#include <Ant/RHI/RHIFrame.h>
#include <Ant/RHI/RHISwapChain.h>

#include <memory>
#include <string>

namespace Ant::RHI
{
    struct DeviceDesc
    {
        bool m_bEnableDebugLayer = true;
        bool m_bEnableGpuValidation = false;
    };

    class IRHICommandList
    {
    public:
        virtual ~IRHICommandList() = default;
        virtual void Begin() = 0;
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const ClearColor& clearColor) = 0;
        virtual void EndSwapChainRenderPass(IRHISwapChain& swapChain) = 0;
        virtual void End() = 0;
    };

    class IRHICommandQueue
    {
    public:
        virtual ~IRHICommandQueue() = default;
        virtual void Execute(IRHICommandList& commandList) = 0;
        virtual void WaitForIdle() = 0;
    };

    class IRHIDevice
    {
    public:
        virtual ~IRHIDevice() = default;
        virtual std::string GetAdapterName() const = 0;
        virtual std::unique_ptr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;
        virtual std::unique_ptr<IRHICommandList> CreateCommandList() = 0;
        virtual IRHICommandQueue& GetGraphicsQueue() = 0;
    };
}
```

Create `engine/Runtime/RHI/src/RHI.cpp`:

```cpp
#include <Ant/RHI/RHI.h>
```

- [ ] **Step 7: Build and run RHI tests**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: `AntRHITests` is listed by CTest and all tests pass.

- [ ] **Step 8: Commit RHI contracts**

```powershell
git add CMakeLists.txt engine/Runtime/RHI tests/CMakeLists.txt tests/RHI/RHITests.cpp docs/superpowers/plans/2026-05-14-milestone-2-d3d12-first-light.md
git commit -m "feat: add RHI contracts"
```

## Task 2: D3D12 Backend Device And Swap Chain

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/include/Ant/D3D12RHI/D3D12RHI.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Helpers.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Helpers.cpp`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Fence.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Fence.cpp`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12CommandQueue.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12CommandQueue.cpp`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12SwapChain.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12SwapChain.cpp`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Device.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Device.cpp`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12RHI.cpp`

- [ ] **Step 1: Add the D3D12 module to the root build**

Add after `add_subdirectory(engine/Runtime/RHI)`:

```cmake
if(WIN32)
  add_subdirectory(engine/Runtime/RHI/Backends/D3D12RHI)
endif()
```

- [ ] **Step 2: Create the D3D12 CMake module**

Create `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`:

```cmake
add_library(AntD3D12RHI STATIC
  include/Ant/D3D12RHI/D3D12RHI.h
  src/D3D12CommandQueue.cpp
  src/D3D12CommandQueue.h
  src/D3D12Device.cpp
  src/D3D12Device.h
  src/D3D12Fence.cpp
  src/D3D12Fence.h
  src/D3D12Helpers.cpp
  src/D3D12Helpers.h
  src/D3D12SwapChain.cpp
  src/D3D12SwapChain.h
  src/D3D12RHI.cpp
)

add_library(Ant::D3D12RHI ALIAS AntD3D12RHI)

target_include_directories(AntD3D12RHI PUBLIC
  include
)

target_link_libraries(AntD3D12RHI PUBLIC
  Ant::Core
  Ant::RHI
)

target_link_libraries(AntD3D12RHI PRIVATE
  d3d12
  dxgi
  dxguid
)

target_compile_definitions(AntD3D12RHI PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

ant_configure_target(AntD3D12RHI)
```

- [ ] **Step 3: Implement factory and backend classes**

Implement `Ant::D3D12::CreateD3D12Device(const Ant::RHI::DeviceDesc&)` in `D3D12RHI.h/.cpp`. Implement private classes in namespace `Ant::D3D12`:

- `D3D12Device final : public Ant::RHI::IRHIDevice`
- `D3D12SwapChain final : public Ant::RHI::IRHISwapChain`
- `D3D12CommandQueue final : public Ant::RHI::IRHICommandQueue`
- `D3D12CommandList final : public Ant::RHI::IRHICommandList`
- `D3D12Fence final : public Ant::RHI::IRHIFence`

Minimum behavior:

- enable the D3D12 debug layer when requested and available;
- create a DXGI factory;
- select the first hardware adapter that can create an `ID3D12Device`;
- create one direct command queue;
- create a flip-discard swap chain for the HWND in `SwapChainDesc`;
- create one RTV descriptor per back buffer;
- support `Begin`, `BeginSwapChainRenderPass`, `EndSwapChainRenderPass`, `End`, `Execute`,
  `Present`, and `WaitForIdle`;
- wait for idle in destructors before releasing swap-chain resources.

- [ ] **Step 4: Build the backend**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: `AntD3D12RHI.lib` builds with no D3D12 types leaking into `AntRHI` public headers.

- [ ] **Step 5: Commit D3D12 device and swap chain**

```powershell
git add CMakeLists.txt engine/Runtime/RHI/Backends/D3D12RHI
git commit -m "feat: add D3D12 RHI backend"
```

## Task 3: RenderCore Frame Types

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/RenderCore/CMakeLists.txt`
- Create: `engine/Runtime/RenderCore/include/Ant/RenderCore/FrameRenderContext.h`
- Create: `engine/Runtime/RenderCore/include/Ant/RenderCore/RenderFrame.h`
- Create: `engine/Runtime/RenderCore/src/RenderFrame.cpp`
- Modify: `tests/CMakeLists.txt`
- Create: `tests/RenderCore/RenderFrameTests.cpp`

- [ ] **Step 1: Write failing RenderCore tests**

Create `tests/RenderCore/RenderFrameTests.cpp`:

```cpp
#include <Ant/RenderCore/RenderFrame.h>

#include <catch_amalgamated.hpp>

TEST_CASE("RenderFrame advances frame statistics", "[RenderCore]")
{
    Ant::Render::RenderFrame frame;

    CHECK(frame.GetFrameIndex() == 0);
    frame.Advance(1);

    CHECK(frame.GetFrameIndex() == 1);
    CHECK(frame.GetBackBufferIndex() == 1);
}
```

- [ ] **Step 2: Add RenderCore to CMake and tests**

Add to root `CMakeLists.txt` after D3D12RHI:

```cmake
add_subdirectory(engine/Runtime/RenderCore)
```

Append to `tests/CMakeLists.txt`:

```cmake
ant_add_test_executable(AntRenderCoreTests
  RenderCore/RenderFrameTests.cpp
)

target_link_libraries(AntRenderCoreTests PRIVATE
  Ant::RenderCore
)
```

- [ ] **Step 3: Run the failing build**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: build fails because `Ant::RenderCore` and `RenderFrame.h` do not exist.

- [ ] **Step 4: Implement RenderCore**

Create `engine/Runtime/RenderCore/CMakeLists.txt`:

```cmake
add_library(AntRenderCore STATIC
  include/Ant/RenderCore/FrameRenderContext.h
  include/Ant/RenderCore/RenderFrame.h
  src/RenderFrame.cpp
)

add_library(Ant::RenderCore ALIAS AntRenderCore)

target_include_directories(AntRenderCore PUBLIC
  include
)

target_link_libraries(AntRenderCore PUBLIC
  Ant::Core
  Ant::RHI
)

ant_configure_target(AntRenderCore)
```

Create `FrameRenderContext.h` with pointers or references to one RHI command list and one swap chain for the current frame. Create `RenderFrame.h/.cpp` with a small `RenderFrame` class that tracks `m_FrameIndex` and `m_BackBufferIndex`, and an `Advance(std::uint32_t backBufferIndex)` method.

- [ ] **Step 5: Build and test RenderCore**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: `AntRenderCoreTests` passes with existing tests.

- [ ] **Step 6: Commit RenderCore**

```powershell
git add CMakeLists.txt engine/Runtime/RenderCore tests/CMakeLists.txt tests/RenderCore/RenderFrameTests.cpp
git commit -m "feat: add RenderCore frame types"
```

## Task 4: Renderer Clear-Screen Path

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/Renderer/CMakeLists.txt`
- Create: `engine/Runtime/Renderer/include/Ant/Renderer/FirstLightRenderer.h`
- Create: `engine/Runtime/Renderer/src/FirstLightRenderer.cpp`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `engine/Runtime/Application/include/Ant/Application/EngineLoop.h`
- Modify: `engine/Runtime/Application/src/EngineLoop.cpp`
- Modify: `tests/Application/EngineLoopTests.cpp`

- [ ] **Step 1: Add Renderer module**

Add to root `CMakeLists.txt` after `RenderCore`:

```cmake
add_subdirectory(engine/Runtime/Renderer)
```

Create `engine/Runtime/Renderer/CMakeLists.txt`:

```cmake
add_library(AntRenderer STATIC
  include/Ant/Renderer/FirstLightRenderer.h
  src/FirstLightRenderer.cpp
)

add_library(Ant::Renderer ALIAS AntRenderer)

target_include_directories(AntRenderer PUBLIC
  include
)

target_link_libraries(AntRenderer PUBLIC
  Ant::Application
  Ant::Core
  Ant::RHI
  Ant::RenderCore
)

if(WIN32)
  target_link_libraries(AntRenderer PRIVATE
    Ant::D3D12RHI
  )
endif()

ant_configure_target(AntRenderer)
```

- [ ] **Step 2: Implement `FirstLightRenderer`**

Create a public `Ant::Render::FirstLightRenderer` with:

```cpp
struct FirstLightRendererDesc
{
    bool m_bEnableDebugLayer = true;
    bool m_bEnableVSync = true;
    Ant::RHI::ClearColor m_ClearColor = Ant::RHI::ClearColor(0.02f, 0.04f, 0.08f, 1.0f);
};
```

Methods:

- `bool Init(Ant::Application::IWindow& window, const FirstLightRendererDesc& desc);`
- `void RenderFrame();`
- `void Shutdown();`
- `const std::string& GetAdapterName() const noexcept;`

Implementation requirements:

- include D3D12 factory header only in `.cpp`;
- create `Ant::D3D12::CreateD3D12Device`;
- create swap chain from `window.GetNativeHandle()`, `window.GetWidth()`, and `window.GetHeight()`;
- clear the back buffer each frame and present;
- log adapter name and first-light frame progress through `ANT_LOG`;
- call `Shutdown()` safely from destructor.

- [ ] **Step 3: Wire Sandbox clear-screen smoke mode**

Modify `programs/Sandbox/CMakeLists.txt` to link `Ant::Renderer`.

Modify `programs/Sandbox/src/Main.cpp`:

- add `--smoke-render`;
- set `m_MaxFrames` to 3 for either `--smoke` or `--smoke-render`;
- create a `FirstLightRenderer` in `SandboxListener` when render mode is requested;
- call `RenderFrame()` from `Tick`;
- call `Shutdown()` from `OnExit`;
- keep the existing `--smoke` log-only behavior intact.
- expose the main window from `EngineLoop` through a non-owning accessor so Sandbox can initialize the renderer without making `Application` own rendering.

- [ ] **Step 4: Build and run clear-screen smoke**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected output includes:

```text
[Display][LogFirstLightRenderer] D3D12 adapter:
[Display][LogFirstLightRenderer] Rendered first-light frame
```

- [ ] **Step 5: Commit clear-screen renderer**

```powershell
git add CMakeLists.txt engine/Runtime/Renderer programs/Sandbox
git commit -m "feat: render D3D12 clear screen"
```

## Task 5: Triangle Pipeline

**Files:**

- Modify: `engine/Runtime/RHI/include/Ant/RHI/RHIDevice.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/CMakeLists.txt`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Pipeline.h`
- Create: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Pipeline.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Device.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12Device.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12CommandQueue.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/src/D3D12CommandQueue.cpp`
- Modify: `engine/Runtime/Renderer/src/FirstLightRenderer.cpp`

- [ ] **Step 1: Keep RHI command list sample-agnostic**

Do not add `DrawTriangle` or any sample-specific command to `IRHICommandList`.
Triangle rendering belongs to the D3D12 backend implementation and the
`Renderer` first-light policy. Keep D3D12 root signatures, PSOs, buffers, shader
blobs, and draw implementation details out of public `Renderer` headers and out
of the `RHI` contract.

- [ ] **Step 2: Implement D3D12 triangle state**

Create `D3D12Pipeline` to own:

- root signature with no parameters;
- graphics pipeline state;
- upload vertex buffer with three vertices;
- vertex buffer view.

Use embedded HLSL strings compiled with `D3DCompile` from `d3dcompiler_47`. Add `d3dcompiler` to `AntD3D12RHI` private link libraries.

- [ ] **Step 3: Record triangle commands**

Add a D3D12-internal triangle draw helper that is called by `FirstLightRenderer`
through the D3D12 backend implementation path, without adding a triangle method
to `IRHICommandList`. The command recording should:

- transition current back buffer to render target if needed;
- set viewport and scissor from swap-chain size;
- bind root signature and pipeline state;
- bind vertex buffer;
- issue `DrawInstanced(3, 1, 0, 0)`;
- transition back buffer to present before `End`.

- [ ] **Step 4: Build and run render smoke**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected: the command exits with code 0 and logs the first-light frame. Visual result is a cleared window with a triangle during the short smoke run.

- [ ] **Step 5: Commit triangle rendering**

```powershell
git add engine/Runtime/RHI engine/Runtime/RHI/Backends/D3D12RHI engine/Runtime/Renderer
git commit -m "feat: draw first D3D12 triangle"
```

## Task 6: Dear ImGui Overlay

**Files:**

- Modify: `CMakeLists.txt`
- Modify: `third_party/README.md`
- Create: `third_party/ImGui/v1.92.8/CMakeLists.txt`
- Copy official Dear ImGui files listed in File Structure
- Modify: `engine/Runtime/Application/include/Ant/Application/ApplicationMessageHandler.h`
- Modify: `engine/Runtime/Application/include/Ant/Application/EngineLoop.h`
- Modify: `engine/Runtime/Application/src/EngineLoop.cpp`
- Modify: `engine/Runtime/Application/src/Windows/WindowsApplication.cpp`
- Modify: `engine/Runtime/Renderer/CMakeLists.txt`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI` files needed to expose descriptor/device hooks internally
- Modify: `engine/Runtime/Renderer/include/Ant/Renderer/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/src/FirstLightRenderer.cpp`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `tests/Application/EngineLoopTests.cpp`

- [ ] **Step 1: Vendor Dear ImGui official sources**

Use official Dear ImGui v1.92.8 docking source files under `third_party/ImGui/v1.92.8`. Record the dependency in `third_party/README.md`:

```markdown
## Dear ImGui

- dependency name: Dear ImGui
- version: 1.92.8-docking
- license: MIT License
- source URL: https://github.com/ocornut/imgui/tree/v1.92.8-docking
- integration method: vendored source with Win32 and DX12 backends
- modules that depend on it: Renderer
```

- [ ] **Step 2: Add ImGui CMake target**

Create `third_party/ImGui/v1.92.8/CMakeLists.txt`:

```cmake
add_library(AntImGui STATIC
  imgui.cpp
  imgui_demo.cpp
  imgui_draw.cpp
  imgui_tables.cpp
  imgui_widgets.cpp
  backends/imgui_impl_dx12.cpp
  backends/imgui_impl_win32.cpp
)

add_library(Ant::ImGui ALIAS AntImGui)

target_include_directories(AntImGui PUBLIC
  .
  backends
)

target_compile_definitions(AntImGui PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

target_link_libraries(AntImGui PRIVATE
  d3d12
  d3dcompiler
  dwmapi
  dxgi
  gdi32
  imm32
  user32
)

ant_configure_target(AntImGui)
```

Add before `add_subdirectory(engine/Runtime/Renderer)` in root `CMakeLists.txt`:

```cmake
if(WIN32)
  add_subdirectory(third_party/ImGui/v1.92.8)
endif()
```

- [ ] **Step 3: Add overlay rendering**

Keep Dear ImGui integration inside `Renderer` and `D3D12RHI`; do not move it into `Application`. The renderer should:

- initialize ImGui context with docking enabled;
- initialize `ImGui_ImplWin32_Init(window.GetNativeHandle())`;
- initialize `ImGui_ImplDX12_Init` with the D3D12 device, frame count, back-buffer format, and a shader-visible SRV descriptor heap;
- call `ImGui_ImplWin32_NewFrame`, `ImGui_ImplDX12_NewFrame`, `ImGui::NewFrame`, draw a small "AntEngine First Light" overlay with frame index and adapter name, then call `ImGui::Render`;
- submit `ImGui_ImplDX12_RenderDrawData` into the same command list before present;
- call backend shutdown and destroy context in `Shutdown()`.

- [ ] **Step 4: Forward Win32 messages to ImGui**

Add an optional message hook in `Application` only if needed by the official Win32 backend. Keep it generic: `Application` can expose raw message observation to listeners, but it must not include ImGui headers or know about renderer objects.

- [ ] **Step 5: Build and run ImGui smoke**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected output includes:

```text
[Display][LogFirstLightRenderer] ImGui overlay initialized
```

- [ ] **Step 6: Commit ImGui overlay**

```powershell
git add CMakeLists.txt third_party/README.md third_party/ImGui engine/Runtime/Application engine/Runtime/RHI/Backends/D3D12RHI engine/Runtime/Renderer programs/Sandbox tests/Application/EngineLoopTests.cpp
git commit -m "feat: add ImGui first-light overlay"
```

## Task 7: Documentation And Final Verification

**Files:**

- Modify: `README.md`
- Modify: `docs/build.md`
- Modify: `docs/architecture/module-map.md`
- Modify: `docs/superpowers/specs/2026-05-13-antengine-architecture-design.md`
- Modify: `docs/superpowers/plans/2026-05-14-milestone-2-d3d12-first-light.md`
- Modify: `CMakeLists.txt`
- Move: `engine/Runtime/D3D12RHI` to `engine/Runtime/RHI/Backends/D3D12RHI`

- [ ] **Step 1: Update module map**

Add `RHI`, `D3D12RHI`, `RenderCore`, and `Renderer` sections to `docs/architecture/module-map.md` with their responsibilities and dependency rules. Document that D3D12RHI is physically under `engine/Runtime/RHI/Backends/D3D12RHI`.

- [ ] **Step 1A: Record UI direction**

Update `docs/superpowers/specs/2026-05-13-antengine-architecture-design.md` with:

- current phase is B: build a small usable game engine;
- Dear ImGui is DebugUI/development tooling for overlays and temporary inspection;
- a retained engine-owned editor UI is deferred until late phase A or phase C.

- [ ] **Step 2: Update build docs**

Document:

```powershell
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected output must mention D3D12 adapter initialization, first-light frame rendering, and ImGui overlay initialization.

- [ ] **Step 3: Configure, build, and test VS2026 Debug**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --fresh --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: configure succeeds, build succeeds, and CTest reports 100% passing.

- [ ] **Step 4: Run Sandbox render smoke**

Run:

```powershell
.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe --smoke-render
```

Expected: the executable exits with code 0 after three frames and logs D3D12 adapter, first-light frame, and ImGui overlay initialization.

- [ ] **Step 5: Inspect layering**

Run:

```powershell
rg "#include <d3d12|#include <dxgi|#include <wrl" engine/Runtime/RHI/include engine/Runtime/RHI/src engine/Runtime/Renderer
```

Expected: no matches in `engine/Runtime/RHI/include` or `engine/Runtime/RHI/src`; no D3D12 matches in public `Renderer` headers. `engine/Runtime/RHI/Backends/D3D12RHI` is the allowed D3D12-specific backend area.

- [ ] **Step 6: Check Git status**

Run:

```powershell
git status --short
```

Expected: no unstaged source changes remain.

- [ ] **Step 7: Commit docs**

```powershell
git add README.md CMakeLists.txt docs/build.md docs/architecture/module-map.md docs/superpowers/specs/2026-05-13-antengine-architecture-design.md docs/superpowers/plans/2026-05-14-milestone-2-d3d12-first-light.md engine/Runtime/RHI/Backends/D3D12RHI
git commit -m "docs: add Milestone 2 first-light notes"
```

## Completion Criteria

Milestone 2 is complete when:

- `Ant::RHI` exists and exposes API-neutral device, swap-chain, command-list, frame, and resource concepts.
- `Ant::D3D12RHI` creates a D3D12 device, command queue/list, fence, RTV heap, and HWND-backed swap chain.
- `Renderer` can clear the back buffer and draw one triangle without exposing D3D12 types in public renderer APIs.
- Dear ImGui official Win32/DX12 backend renders a small overlay in the Sandbox window.
- `Application` remains renderer-agnostic and does not include RHI, D3D12, Renderer, or ImGui headers.
- `cmake --fresh --preset windows-vs2026` succeeds.
- `cmake --build --preset windows-vs2026-debug` succeeds.
- `ctest --preset windows-vs2026-debug --output-on-failure` reports all tests passing.
- `AntSandbox.exe --smoke` still passes the existing log-only smoke test.
- `AntSandbox.exe --smoke-render` exits successfully after a bounded number of frames.
- Documentation describes the new modules and the render smoke workflow.

## Self-Review Notes

- Spec coverage: every Milestone 2 bullet from the architecture spec maps to a task: RHI interfaces in Task 1, D3D12 device/swapchain/queue/fence in Task 2, clear path in Task 4, triangle path in Task 5, ImGui overlay in Task 6.
- Scope control: deferred systems are explicitly excluded: UObject, Slate, editor, RDG, render thread, shader cooking, multi-backend RHI, asset loading, scene rendering, and advanced UE renderer features.
- Type consistency: public module namespaces and names match the approved style: `Ant::RHI`, `Ant::D3D12`, `Ant::Render`, `IRHI*` interfaces, `Desc` structs, `m_` members, and `b` boolean markers.
- Testing: unit tests cover non-GPU contracts; GPU behavior uses bounded Sandbox smoke commands.
