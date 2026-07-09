# Milestone 9.0 Core Foundation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**Goal:** Build the Core foundation required before Phase 2 grows project, asset, editor, scene, renderer, and runtime systems on top of unstable ownership and diagnostic vocabulary.

**Architecture:** M9.0 adds engine-owned primitives in `AntCore` first, proves them with focused tests, then migrates public Runtime and Editor ownership boundaries away from casual STL smart-pointer contracts. The plan copies UE 5.8's separation between allocator facade, pointer ownership, log sinks, identity, soft references, and handle/reference enumeration, while avoiding UE's full binned allocator, UObject global array, garbage collector, macro-heavy logging, and FName-scale complexity.

**Tech Stack:** C++20, MSVC, CMake `windows-vs2026-debug`, Catch2 tests, AntEngine `AntCore` plus Runtime/Editor modules, UE 5.8 source as reference only.

---

## Scope And Success Line

M9.0 is complete only when these outcomes are true in live code, tests, and smoke executables:

- `AntMemory` exposes allocation APIs, tags, debug metadata, stats, scoped tags, leak reports, and misuse diagnostics.
- `AntPtr` exposes unique, shared, weak, shared-ref, intrusive, observer, construction, and cast vocabulary backed by `AntMemory`.
- `AntLog 2.0` records rich log events, supports category registry overrides, sink fan-out, console/debugger/file/ring-buffer sinks, boot backlog, and fatal flush.
- `SourceLocation`, `Result` or `Status`, `Guid`, and `Name` exist in Core and are used by new Core facilities.
- Core handles and reference enumeration exist without claiming garbage collection.
- Public Runtime and `AntEditor` headers stop exposing `std::unique_ptr`, `std::shared_ptr`, `std::weak_ptr`, `std::make_unique`, and `std::make_shared` except in documented exceptions.
- `AntSandbox` and `AntEditor` smoke paths both emit memory/log diagnostics in development builds.

M9.0 does not implement a full asset registry, project system, custom binned allocator, full garbage collector, UObject-compatible object model, editor transaction system, RenderGraph rewrite, or broad STL container replacement.

## UE Reference Boundaries

Use these UE 5.8 paths as source-level reference anchors:

- Memory facade and allocator separation:
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/HAL/UnrealMemory.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/HAL/MemoryBase.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/HAL/MallocAnsi.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Private/HAL/MallocLeakDetectionProxy.h`
- Pointer ownership:
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Templates/UniquePtr.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Templates/SharedPointer.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Templates/RefCounting.h`
- Logging:
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Logging/LogMacros.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Logging/LogCategory.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Misc/OutputDevice.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Misc/OutputDeviceRedirector.h`
- Identity and results:
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Misc/Guid.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/UObject/NameTypes.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/Templates/ValueOrError.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/Core/Public/IO/IoStatus.h`
- References and handles:
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/CoreUObject/Public/UObject/WeakObjectPtr.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/CoreUObject/Public/UObject/SoftObjectPath.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/CoreUObject/Public/UObject/ObjectHandle.h`
  - `D:/Epic/ue5/UE_5.8/UnrealEngine/Engine/Source/Runtime/CoreUObject/Public/UObject/GCObject.h`

Copy the boundaries: facade over allocator, proxyable diagnostics, explicit pointer roles, category plus sink logging, GUID/result primitives, weak handle validation, soft asset reference shape, and reference enumeration. Do not copy UE's allocator zoo, global object array, GC clusters, `TObjectPtr` access tracking, remote handles, full `FName` machinery, or structured logging scale.

## Planned File Structure

Create these Core public files:

- `engine/Runtime/Core/Public/Misc/SourceLocation.h`: lightweight call-site metadata for asserts, logs, and memory diagnostics.
- `engine/Runtime/Core/Public/Misc/Result.h`: explicit success/error return vocabulary.
- `engine/Runtime/Core/Public/Misc/Guid.h`: stable 128-bit identity with parse, format, compare, and generation.
- `engine/Runtime/Core/Public/Misc/Name.h`: small interned name or name-id primitive for category/property/resource keys.
- `engine/Runtime/Core/Public/Memory/Memory.h`: public allocation facade.
- `engine/Runtime/Core/Public/Memory/MemoryTag.h`: tag enum and tag-name helpers.
- `engine/Runtime/Core/Public/Memory/MemoryScope.h`: scoped tag RAII and `ANT_MEMORY_SCOPE`.
- `engine/Runtime/Core/Public/Memory/MemoryStats.h`: stats and allocation info structs.
- `engine/Runtime/Core/Public/Memory/MemoryTracker.h`: isolated tracker API for tests and diagnostics.
- `engine/Runtime/Core/Public/Templates/UniquePtr.h`: move-only ownership and array ownership.
- `engine/Runtime/Core/Public/Templates/SharedPtr.h`: nullable shared ownership.
- `engine/Runtime/Core/Public/Templates/SharedRef.h`: non-null shared ownership.
- `engine/Runtime/Core/Public/Templates/WeakPtr.h`: weak shared ownership.
- `engine/Runtime/Core/Public/Templates/IntrusivePtr.h`: intrusive reference-counted ownership.
- `engine/Runtime/Core/Public/Templates/ObserverPtr.h`: explicit non-owning pointer wrapper.
- `engine/Runtime/Core/Public/Templates/RefCounting.h`: intrusive and atomic/non-atomic count primitives.
- `engine/Runtime/Core/Public/Templates/PointerCasts.h`: static, const, and dynamic casts where supported.
- `engine/Runtime/Core/Public/Logging/LogRecord.h`: rich log event data.
- `engine/Runtime/Core/Public/Logging/LogRegistry.h`: category registration and runtime overrides.
- `engine/Runtime/Core/Public/Logging/LogFormatter.h`: formatting facade for logging.
- `engine/Runtime/Core/Public/Handles/Handle.h`: typed index/generation handle.
- `engine/Runtime/Core/Public/Handles/HandleTable.h`: generation-validating table.
- `engine/Runtime/Core/Public/Handles/ReferenceCollector.h`: reference enumeration interface.

Create or modify these Core private files:

- `engine/Runtime/Core/Private/Memory/Memory.cpp`
- `engine/Runtime/Core/Private/Memory/MemoryTracker.cpp`
- `engine/Runtime/Core/Private/Misc/Guid.cpp`
- `engine/Runtime/Core/Private/Misc/Name.cpp`
- `engine/Runtime/Core/Private/Logging/ConsoleLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/FileLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/DebuggerLogSink.cpp`
- `engine/Runtime/Core/Private/Logging/RingBufferLogSink.cpp`
- `engine/Runtime/Core/Private/Log.cpp`
- `engine/Runtime/Core/CMakeLists.txt`

Create or modify these tests:

- `tests/Core/SourceLocationTests.cpp`
- `tests/Core/ResultTests.cpp`
- `tests/Core/GuidTests.cpp`
- `tests/Core/NameTests.cpp`
- `tests/Core/MemoryTests.cpp`
- `tests/Core/PointerTests.cpp`
- `tests/Core/HandleTests.cpp`
- `tests/Core/LogTests.cpp`
- `tests/Core/PublicOwnershipBoundaryTests.cpp`
- `tests/CMakeLists.txt`

Modify public ownership boundaries in these modules after Core tests are green:

- `engine/Runtime/Core/Public/Logging/Log.h`
- `engine/Runtime/Application/Public/Application.h`
- `engine/Runtime/Application/Public/EngineLoop.h`
- `engine/Runtime/DebugUI/Public/DebugUISystem.h`
- `engine/Runtime/GeometryCore/Public/Spatial/Octree.h`
- `engine/Runtime/RHI/Public/RHIDevice.h`
- `engine/Runtime/RHI/Public/RHIBackend.h`
- `engine/Runtime/RHI/Backends/D3D12RHI/Public/D3D12RHI.h`
- `engine/Runtime/Scene/Public/Actor.h`
- `engine/Runtime/Scene/Public/Level.h`
- `engine/Runtime/Scene/Public/World.h`
- `engine/Runtime/Scene/Public/SceneReflection.h`
- `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- `engine/Runtime/Asset/Public/MaterialAsset.h`
- `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- `engine/Runtime/Renderer/Public/MaterialRenderResource.h`
- `engine/Runtime/Renderer/Public/RenderScene.h`
- `engine/Runtime/Renderer/Public/StaticMeshRenderResource.h`
- `engine/Runtime/Script/Public/ScriptComponent.h`
- `engine/Editor/AntEditor/Public/EditorAssetBrowserModel.h`
- `engine/Editor/AntEditor/Public/EditorContext.h`
- `engine/Editor/AntEditor/Public/EditorPanelRegistry.h`

Document exceptions in:

- `docs/architecture/milestone-9-core-foundation-exceptions.md`

## Working Rules

- Keep `AntCore` below Asset, Scene, Renderer, RHI, Editor, Script, and DebugUI.
- Do not include Asset, Scene, RHI, Renderer, or Editor headers from new Core files.
- Use the roadmap's public vocabulary for new M9.0 APIs: `Ant::Memory` for allocation, `Ant::UniquePtr`, `Ant::SharedPtr`, `Ant::SharedRef`, `Ant::WeakPtr`, `Ant::IntrusivePtr`, `Ant::ObserverPtr`, `Ant::SourceLocation`, `Ant::Result`, `Ant::Guid`, and `Ant::Name`.
- Keep existing `Ant::Core` logging/assertion names compatible while the migration is in progress. Compatibility aliases are acceptable when they reduce churn, but new public examples in this plan use the roadmap vocabulary.
- Public owning pointers use Ant pointer types after migration.
- Non-owning access is a raw pointer, reference, `ObserverPtr`, or handle, chosen by lifetime semantics.
- D3D12 COM objects keep `Microsoft::WRL::ComPtr` because it is a platform/vendor boundary.
- Private STL smart-pointer use is allowed only when it is isolated and recorded in the exception document.
- Each task below should land in its own commit after its focused tests pass.

## Task 0: Baseline Ownership And Build Gates

**Files:**

- Create: `docs/architecture/milestone-9-core-foundation-exceptions.md`
- Modify: `tests/CMakeLists.txt`
- Create: `tests/Core/PublicOwnershipBoundaryTests.cpp`

- [x] **Step 0.1: Capture current public ownership hits**

Run:

```powershell
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" engine/Runtime engine/Editor/AntEditor -g "*.h" -g "*.cpp"
```

Expected: hits include `Core/Public/Logging/Log.h`, `Application/Public`, `DebugUI/Public`, `RHI/Public`, `Scene/Public`, `Asset/Public`, `Renderer/Public`, `Script/Public`, `Editor/AntEditor/Public`, plus private backend implementation hits.

- [x] **Step 0.2: Create the exception document**

Write `docs/architecture/milestone-9-core-foundation-exceptions.md` with this structure:

```markdown
# Milestone 9.0 Core Foundation Ownership Exceptions

This document records every remaining `std` smart-pointer ownership exception
after M9.0 public API migration.

## Public Exceptions

No public Runtime or AntEditor ownership exceptions are allowed unless they are
listed here with a reason, owner, and removal trigger.

| Path | Symbol | Reason | Removal Trigger |
| --- | --- | --- | --- |

## Private Exceptions

Private implementation details may keep STL smart pointers when the ownership
does not cross a module boundary and when converting it would not improve M9.0
diagnostics. Public Runtime and AntEditor headers should end with no STL
smart-pointer exceptions.

| Path | Symbol | Reason | Removal Trigger |
| --- | --- | --- | --- |
| `engine/Runtime/RHI/Backends/D3D12RHI/Private/*` | private queue, descriptor, frame-resource helpers | Backend-internal lifetime not exposed through public Runtime headers. | Revisit during RHI 2.0 descriptor and lifetime work. |
```

- [x] **Step 0.3: Add a public ownership boundary test**

In `tests/Core/PublicOwnershipBoundaryTests.cpp`, add a source scan that fails on public header hits not listed in the exception document:

```cpp
#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    bool IsHeader(const std::filesystem::path& path)
    {
        return path.extension() == ".h" || path.extension() == ".hpp";
    }

    bool IsPublicPath(const std::filesystem::path& path)
    {
        const std::string text = path.generic_string();
        return text.find("/Public/") != std::string::npos;
    }

    bool IsDocumentedException(const std::string& text)
    {
        (void)text;
        return false;
    }
}

TEST_CASE("Runtime public headers do not expose STL smart pointer ownership", "[Core][Ownership]")
{
    const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
    std::vector<std::string> hits;

    for (const std::filesystem::path base : {
             root / "engine/Runtime",
             root / "engine/Editor/AntEditor",
         })
    {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(base))
        {
            if (!entry.is_regular_file() || !IsHeader(entry.path()) || !IsPublicPath(entry.path()))
            {
                continue;
            }

            std::ifstream input(entry.path());
            std::ostringstream buffer;
            buffer << input.rdbuf();
            const std::string source = buffer.str();
            const std::string normalized = entry.path().generic_string();

            if (IsDocumentedException(normalized))
            {
                continue;
            }

            for (const std::string_view token :
                 {"std::unique_ptr", "std::shared_ptr", "std::weak_ptr", "std::make_unique", "std::make_shared"})
            {
                if (source.find(token) != std::string::npos)
                {
                    hits.push_back(normalized + " contains " + std::string(token));
                }
            }
        }
    }

    CHECK(hits.empty());
}
```

Expected before migration: FAIL with the current public ownership hits.

- [x] **Step 0.4: Wire the boundary test**

In `tests/CMakeLists.txt`, add `Core/PublicOwnershipBoundaryTests.cpp` to `AntCoreTests` and add:

```cmake
target_compile_definitions(AntCoreTests PRIVATE
  ANT_ENGINE_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
)
```

If `AntCoreTests` already receives compile definitions from another task, merge this definition into the existing block instead of creating a duplicate block.

- [ ] **Step 0.5: Commit the baseline gate**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
```

Expected: compile succeeds; `AntCoreTests` fails on the ownership boundary test until migration tasks are complete.

Commit:

```powershell
git add docs/architecture/milestone-9-core-foundation-exceptions.md tests/CMakeLists.txt tests/Core/PublicOwnershipBoundaryTests.cpp
git commit -m "test: add m9 core ownership boundary gate"
```

## Task 1: SourceLocation, Result, Guid, And Name

**Files:**

- Create: `engine/Runtime/Core/Public/Misc/SourceLocation.h`
- Create: `engine/Runtime/Core/Public/Misc/Result.h`
- Create: `engine/Runtime/Core/Public/Misc/Guid.h`
- Create: `engine/Runtime/Core/Public/Misc/Name.h`
- Create: `engine/Runtime/Core/Private/Misc/Guid.cpp`
- Create: `engine/Runtime/Core/Private/Misc/Name.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `tests/Core/SourceLocationTests.cpp`
- Create: `tests/Core/ResultTests.cpp`
- Create: `tests/Core/GuidTests.cpp`
- Create: `tests/Core/NameTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1.1: Write SourceLocation tests**

Add tests that prove file, line, function, and explicit construction:

```cpp
#include "Misc/SourceLocation.h"

#include <catch_amalgamated.hpp>

TEST_CASE("SourceLocation captures current call site", "[Core][SourceLocation]")
{
    const Ant::SourceLocation location = Ant::SourceLocation::Current();

    CHECK(std::string_view(location.GetFile()).find("SourceLocationTests.cpp") != std::string_view::npos);
    CHECK(location.GetLine() > 0);
    CHECK(std::string_view(location.GetFunction()).find("SourceLocation") != std::string_view::npos);
}

TEST_CASE("SourceLocation supports explicit values", "[Core][SourceLocation]")
{
    constexpr Ant::SourceLocation location("File.cpp", 17, "Func");

    CHECK(location.GetFile() == std::string_view("File.cpp"));
    CHECK(location.GetLine() == 17);
    CHECK(location.GetFunction() == std::string_view("Func"));
}
```

- [x] **Step 1.2: Implement SourceLocation**

Implement this public shape:

```cpp
#pragma once

#include <cstdint>
#include <source_location>
#include <string_view>

namespace Ant
{
    class SourceLocation final
    {
    public:
        constexpr SourceLocation() noexcept = default;
        constexpr SourceLocation(const char* file, std::uint_least32_t line, const char* function) noexcept;

        static consteval SourceLocation Current(
            const std::source_location location = std::source_location::current()) noexcept
        {
            return SourceLocation(location.file_name(), location.line(), location.function_name());
        }

        [[nodiscard]] constexpr const char* GetFile() const noexcept;
        [[nodiscard]] constexpr std::uint_least32_t GetLine() const noexcept;
        [[nodiscard]] constexpr const char* GetFunction() const noexcept;

    private:
        const char* m_File = "";
        std::uint_least32_t m_Line = 0;
        const char* m_Function = "";
    };
}
```

- [x] **Step 1.3: Write Result tests**

Cover value success, void success, error access, move-only values, and boolean checks:

```cpp
#include "Misc/Result.h"

#include <catch_amalgamated.hpp>
#include <memory>
#include <string>

TEST_CASE("Result carries a value or an error", "[Core][Result]")
{
    Ant::Result<int, std::string> ok = Ant::Success<int, std::string>(42);
    REQUIRE(ok.HasValue());
    CHECK(ok.GetValue() == 42);

    Ant::Result<int, std::string> error = Ant::Failure<int, std::string>("broken");
    REQUIRE(!error.HasValue());
    CHECK(error.GetError() == "broken");
}

TEST_CASE("Result supports move-only values", "[Core][Result]")
{
    Ant::Result<std::unique_ptr<int>, std::string> result =
        Ant::Success<std::unique_ptr<int>, std::string>(std::make_unique<int>(7));

    REQUIRE(result.HasValue());
    CHECK(*result.GetValue() == 7);
}
```

- [x] **Step 1.4: Implement Result**

Implement a small `std::variant`-backed type:

```cpp
namespace Ant
{
    template <typename TValue, typename TError>
    class Result final
    {
    public:
        static Result Success(TValue value);
        static Result Failure(TError error);
        [[nodiscard]] bool HasValue() const noexcept;
        [[nodiscard]] explicit operator bool() const noexcept;
        [[nodiscard]] TValue& GetValue();
        [[nodiscard]] const TValue& GetValue() const;
        [[nodiscard]] TError& GetError();
        [[nodiscard]] const TError& GetError() const;
    };

    class Status final
    {
    public:
        static Status Success();
        static Status Failure(std::string message);
        [[nodiscard]] bool HasValue() const noexcept;
        [[nodiscard]] const std::string& GetError() const noexcept;
    };
}
```

Use `ANT_CHECKF` for invalid accessor use.

- [x] **Step 1.5: Write Guid tests**

Tests must cover zero, generated non-zero, parse, format, comparison, and invalid text:

```cpp
#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Guid parses and formats canonical text", "[Core][Guid]")
{
    const auto parsed = Ant::Guid::Parse("00112233-4455-6677-8899-aabbccddeeff");

    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().ToString() == "00112233-4455-6677-8899-aabbccddeeff");
}

TEST_CASE("Guid rejects malformed text", "[Core][Guid]")
{
    const auto parsed = Ant::Guid::Parse("not-a-guid");

    REQUIRE(!parsed.HasValue());
    CHECK(parsed.GetError().find("guid") != std::string::npos);
}
```

- [x] **Step 1.6: Implement Guid**

Use four `std::uint32_t` fields or sixteen `std::uint8_t` bytes. Public API:

```cpp
struct Guid final
{
    std::uint32_t m_A = 0;
    std::uint32_t m_B = 0;
    std::uint32_t m_C = 0;
    std::uint32_t m_D = 0;

    [[nodiscard]] static Guid NewGuid();
    [[nodiscard]] static Result<Guid, std::string> Parse(std::string_view text);
    [[nodiscard]] static constexpr Guid Zero() noexcept;
    [[nodiscard]] constexpr bool IsZero() const noexcept;
    [[nodiscard]] std::string ToString() const;
    friend constexpr bool operator==(const Guid&, const Guid&) noexcept = default;
    friend constexpr auto operator<=>(const Guid&, const Guid&) noexcept = default;
};
```

On Windows, implement `NewGuid` with `CoCreateGuid` or `UuidCreate` behind `NOMINMAX` and `WIN32_LEAN_AND_MEAN`. If those headers are not available in the Core target, use `std::random_device` plus `std::mt19937_64` and document that cryptographic uniqueness is not required for M9.0.

- [x] **Step 1.7: Write Name tests**

Cover stable interning, equality by id, original text retrieval, empty name, and thread-safe repeated lookup:

```cpp
#include "Misc/Name.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Name interns stable ids", "[Core][Name]")
{
    const Ant::Name first("LogCore");
    const Ant::Name second("LogCore");
    const Ant::Name third("LogRenderer");

    CHECK(first == second);
    CHECK(first != third);
    CHECK(first.ToString() == "LogCore");
}
```

- [x] **Step 1.8: Implement Name**

Implement a small process-local intern table:

```cpp
namespace Ant
{
    class Name final
    {
    public:
        Name() = default;
        explicit Name(std::string_view text);
        [[nodiscard]] bool IsNone() const noexcept;
        [[nodiscard]] std::uint32_t GetId() const noexcept;
        [[nodiscard]] std::string_view ToString() const noexcept;
        friend bool operator==(const Name&, const Name&) noexcept = default;

    private:
        std::uint32_t m_Id = 0;
    };
}
```

Use a mutex-protected vector and unordered map. Reserve id `0` for none.

- [x] **Step 1.9: Wire CMake and run focused tests**

Add the new files to `engine/Runtime/Core/CMakeLists.txt` and the new tests to `AntCoreTests`.

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][SourceLocation],[Core][Result],[Core][Guid],[Core][Name]"
```

Expected: focused tests pass; ownership boundary test still fails until Task 14.

- [ ] **Step 1.10: Commit**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core
git commit -m "feat: add core identity and result primitives"
```

## Task 2: AntMemory Facade And Basic Stats

**Files:**

- Create: `engine/Runtime/Core/Public/Memory/Memory.h`
- Create: `engine/Runtime/Core/Public/Memory/MemoryTag.h`
- Create: `engine/Runtime/Core/Public/Memory/MemoryStats.h`
- Create: `engine/Runtime/Core/Private/Memory/Memory.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `tests/Core/MemoryTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 2.1: Write allocation facade tests**

Add tests for malloc/free, zero-size behavior, realloc growth/shrink, aligned allocation, and counters:

```cpp
#include "Memory/Memory.h"

#include <catch_amalgamated.hpp>
#include <cstring>

TEST_CASE("AntMemory allocates, reallocates, and frees", "[Core][Memory]")
{
    void* memory = Ant::Memory::Malloc(16, Ant::Memory::Tag::Core);
    REQUIRE(memory != nullptr);
    std::memset(memory, 0x7f, 16);

    void* grown = Ant::Memory::Realloc(memory, 32, Ant::Memory::Tag::Core);
    REQUIRE(grown != nullptr);
    Ant::Memory::Free(grown);
}

TEST_CASE("AntMemory aligned allocation respects alignment", "[Core][Memory]")
{
    void* memory = Ant::Memory::AlignedMalloc(64, 64, Ant::Memory::Tag::Core);
    REQUIRE(memory != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(memory) % 64u == 0u);
    Ant::Memory::AlignedFree(memory);
}
```

- [x] **Step 2.2: Implement memory tags and stats**

Use this initial tag list:

```cpp
enum class Tag : std::uint16_t
{
    Unknown,
    Core,
    Logging,
    Asset,
    Scene,
    RHI,
    Renderer,
    Editor,
    Script,
    Test,
};

struct TagStats
{
    std::size_t m_LiveBytes = 0;
    std::size_t m_PeakBytes = 0;
    std::uint64_t m_AllocationCount = 0;
    std::uint64_t m_FreeCount = 0;
    std::uint64_t m_LeakCount = 0;
};

struct MemoryStats
{
    std::size_t m_LiveBytes = 0;
    std::size_t m_PeakBytes = 0;
    std::uint64_t m_AllocationCount = 0;
    std::uint64_t m_FreeCount = 0;
    std::uint64_t m_LeakCount = 0;
};
```

- [x] **Step 2.3: Implement Memory facade**

Public API:

```cpp
namespace Ant::Memory
{
    [[nodiscard]] void* Malloc(std::size_t size, Tag tag = Tag::Core, Ant::SourceLocation location = Ant::SourceLocation::Current());
    [[nodiscard]] void* Realloc(void* pointer, std::size_t size, Tag tag = Tag::Core, Ant::SourceLocation location = Ant::SourceLocation::Current());
    void Free(void* pointer);
    [[nodiscard]] void* AlignedMalloc(std::size_t size, std::size_t alignment, Tag tag = Tag::Core, Ant::SourceLocation location = Ant::SourceLocation::Current());
    void AlignedFree(void* pointer);
    [[nodiscard]] MemoryStats GetStats();
    void ResetStatsForTesting();
}
```

First implementation delegates to `_aligned_malloc`, `_aligned_realloc`, and `_aligned_free` on MSVC. For non-MSVC builds, use `std::malloc`, `std::realloc`, and `std::free` for unaligned allocations and `std::aligned_alloc` for aligned allocations when available.

- [x] **Step 2.4: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Memory]"
```

Expected: allocation facade tests pass.

- [ ] **Step 2.5: Commit**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/MemoryTests.cpp
git commit -m "feat: add ant memory allocation facade"
```

## Task 3: MemoryTracker, Scope Tags, And Leak Diagnostics

**Files:**

- Create: `engine/Runtime/Core/Public/Memory/MemoryScope.h`
- Create: `engine/Runtime/Core/Public/Memory/MemoryTracker.h`
- Create: `engine/Runtime/Core/Private/Memory/MemoryTracker.cpp`
- Modify: `engine/Runtime/Core/Private/Memory/Memory.cpp`
- Modify: `tests/Core/MemoryTests.cpp`

- [x] **Step 3.1: Add tracker tests**

Add isolated tracker tests that do not rely on process shutdown:

```cpp
TEST_CASE("MemoryTracker reports leaks by tag", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    void* leaked = Ant::Memory::Malloc(24, Ant::Memory::Tag::Test);

    const Ant::Memory::LeakReport report = Ant::Memory::CaptureLeakReportForTesting();

    CHECK(report.m_TotalLeaks == 1);
    CHECK(report.m_TotalLeakedBytes == 24);
    CHECK(report.m_TagLeaks[Ant::Memory::Tag::Test].m_LeakCount == 1);

    Ant::Memory::Free(leaked);
}

TEST_CASE("MemoryTracker diagnoses unknown and double free", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    int stackValue = 0;

    const Ant::Memory::FreeResult unknown =
        Ant::Memory::FreeForTesting(&stackValue);

    CHECK(unknown.m_Result == Ant::Memory::FreeResultCode::UnknownPointer);

    void* pointer = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
    Ant::Memory::Free(pointer);
    const Ant::Memory::FreeResult doubleFree =
        Ant::Memory::FreeForTesting(pointer);

    CHECK(doubleFree.m_Result == Ant::Memory::FreeResultCode::DoubleFree);
}
```

- [x] **Step 3.2: Implement allocation metadata**

Track:

```cpp
struct AllocationInfo
{
    void* m_Pointer = nullptr;
    std::size_t m_Size = 0;
    std::size_t m_Alignment = 0;
    Ant::Memory::Tag m_Tag = Ant::Memory::Tag::Unknown;
    SourceLocation m_Location;
    std::thread::id m_ThreadId;
    std::uint64_t m_Sequence = 0;
    bool m_bFreed = false;
};
```

Store metadata in a mutex-protected map. Use a thread-local recursion guard:

```cpp
thread_local bool g_bInsideMemoryTracker = false;
```

When the guard is active, update only cheap global counters and avoid allocation-heavy diagnostics.

- [x] **Step 3.3: Implement MemoryScope**

Public API:

```cpp
namespace Ant::Memory
{
    class ScopedMemoryTag final
    {
    public:
        explicit ScopedMemoryTag(Tag tag) noexcept;
        ~ScopedMemoryTag();
        ScopedMemoryTag(const ScopedMemoryTag&) = delete;
        ScopedMemoryTag& operator=(const ScopedMemoryTag&) = delete;
    };

    [[nodiscard]] Tag GetCurrentMemoryTag() noexcept;
}

#define ANT_MEMORY_SCOPE(TagName) \
    ::Ant::Memory::ScopedMemoryTag ANT_JOIN_MEMORY_SCOPE_##__LINE__(::Ant::Memory::Tag::TagName)
```

If this macro needs token concatenation helpers, add private `ANT_MEMORY_JOIN_IMPL` and `ANT_MEMORY_JOIN` macros in the same header.

- [x] **Step 3.4: Implement leak report capture and shutdown summary**

Expose:

```cpp
struct LeakReport
{
    std::uint64_t m_TotalLeaks = 0;
    std::size_t m_TotalLeakedBytes = 0;
    std::map<Tag, TagStats> m_TagLeaks;
    std::vector<AllocationInfo> m_LeakedAllocations;
};

LeakReport CaptureLeakReportForTesting();
void DumpMemorySummaryToLog();
```

`DumpMemorySummaryToLog` may use logging only if logger initialization is safe. When logging is not available or recursion guard is active, write a compact line to `std::cerr`.

- [x] **Step 3.5: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Memory]"
```

Expected: allocation, stats, scope, leak, unknown-free, and double-free tests pass.

- [ ] **Step 3.6: Commit**

```powershell
git add engine/Runtime/Core tests/Core/MemoryTests.cpp
git commit -m "feat: add ant memory tracking diagnostics"
```

## Task 4: UniquePtr And ObserverPtr

**Files:**

- Create: `engine/Runtime/Core/Public/Templates/UniquePtr.h`
- Create: `engine/Runtime/Core/Public/Templates/ObserverPtr.h`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `tests/Core/PointerTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 4.1: Write UniquePtr and ObserverPtr tests**

Cover construction, move, reset, release, custom deleter, arrays, and non-owning access:

```cpp
#include "Templates/ObserverPtr.h"
#include "Templates/UniquePtr.h"

#include <catch_amalgamated.hpp>

namespace
{
    struct CountedDelete
    {
        int* m_Count = nullptr;
        void operator()(int* pointer) const noexcept
        {
            ++(*m_Count);
            delete pointer;
        }
    };
}

TEST_CASE("UniquePtr owns and resets an object", "[Core][Ptr]")
{
    auto pointer = Ant::MakeUnique<int>(42);
    REQUIRE(pointer);
    CHECK(*pointer == 42);

    Ant::UniquePtr<int> moved = std::move(pointer);
    CHECK(pointer.Get() == nullptr);
    CHECK(*moved == 42);

    int* raw = moved.Release();
    REQUIRE(raw != nullptr);
    delete raw;
}

TEST_CASE("ObserverPtr is explicit non-owning access", "[Core][Ptr]")
{
    int value = 9;
    Ant::ObserverPtr<int> pointer(&value);

    REQUIRE(pointer);
    CHECK(*pointer == 9);
}
```

- [x] **Step 4.2: Implement UniquePtr**

Public shape:

```cpp
namespace Ant
{
    template <typename T>
    struct DefaultDelete
    {
        void operator()(T* pointer) const noexcept;
    };

    template <typename T, typename TDeleter = DefaultDelete<T>>
    class UniquePtr final
    {
    public:
        constexpr UniquePtr() noexcept = default;
        explicit UniquePtr(T* pointer) noexcept;
        UniquePtr(UniquePtr&& other) noexcept;
        UniquePtr& operator=(UniquePtr&& other) noexcept;
        ~UniquePtr();
        [[nodiscard]] T* Get() const noexcept;
        [[nodiscard]] T* Release() noexcept;
        void Reset(T* pointer = nullptr) noexcept;
        [[nodiscard]] explicit operator bool() const noexcept;
        [[nodiscard]] T& operator*() const noexcept;
        [[nodiscard]] T* operator->() const noexcept;
    };

    template <typename T, typename... TArgs>
    [[nodiscard]] UniquePtr<T> MakeUnique(TArgs&&... args);
}
```

Use `Memory::Malloc` plus placement new for `MakeUnique`; deleter calls destructor and `Memory::Free`.

- [x] **Step 4.3: Implement array specialization**

Implement `UniquePtr<T[]>`, `DefaultDelete<T[]>`, and:

```cpp
template <typename T>
[[nodiscard]] UniquePtr<T[]> MakeUniqueArray(std::size_t count);
```

Store no array count in `UniquePtr<T[]>`; `MakeUniqueArray` value-initializes elements and uses a deleter that receives count through a small stateful deleter type.

- [x] **Step 4.4: Implement ObserverPtr**

Public shape:

```cpp
template <typename T>
class ObserverPtr final
{
public:
    constexpr ObserverPtr() noexcept = default;
    constexpr ObserverPtr(std::nullptr_t) noexcept;
    explicit constexpr ObserverPtr(T* pointer) noexcept;
    [[nodiscard]] constexpr T* Get() const noexcept;
    [[nodiscard]] constexpr explicit operator bool() const noexcept;
    [[nodiscard]] constexpr T& operator*() const noexcept;
    [[nodiscard]] constexpr T* operator->() const noexcept;
};
```

- [x] **Step 4.5: Run focused tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Ptr]"
```

Expected: UniquePtr and ObserverPtr tests pass.

- [ ] **Step 4.6: Commit**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/PointerTests.cpp
git commit -m "feat: add ant unique and observer pointers"
```

## Task 5: SharedPtr, SharedRef, WeakPtr, And SharedFromThis

**Files:**

- Create: `engine/Runtime/Core/Public/Templates/SharedPtr.h`
- Create: `engine/Runtime/Core/Public/Templates/SharedRef.h`
- Create: `engine/Runtime/Core/Public/Templates/WeakPtr.h`
- Modify: `tests/Core/PointerTests.cpp`

- [x] **Step 5.1: Write shared ownership tests**

Cover strong count, weak lock, stale weak pointer, non-null shared ref, and shared-from-this:

```cpp
TEST_CASE("SharedPtr and WeakPtr track lifetime", "[Core][Ptr]")
{
    Ant::WeakPtr<int> weak;

    {
        Ant::SharedPtr<int> strong = Ant::MakeShared<int>(11);
        weak = strong;
        REQUIRE(weak.Lock());
        CHECK(*weak.Lock() == 11);
        CHECK(strong.GetStrongCountForTesting() == 1);
    }

    CHECK(!weak.Lock());
}

TEST_CASE("SharedRef rejects null construction", "[Core][Ptr]")
{
    Ant::SharedRef<int> ref = Ant::MakeRef<int>(5);
    CHECK(*ref == 5);
}
```

- [x] **Step 5.2: Implement control blocks**

Use `AntMemory` for every control block. Public mode:

```cpp
enum class PtrThreadSafety
{
    NotThreadSafe,
    ThreadSafe,
};
```

Control block requirements:

- Strong count starts at `1`.
- Weak count accounts for weak references plus the implicit weak reference held while strong count is non-zero.
- Object destruction happens when strong count reaches `0`.
- Control block destruction happens when weak count reaches `0`.
- `PtrThreadSafety::ThreadSafe` uses `std::atomic<std::uint32_t>`.
- `PtrThreadSafety::NotThreadSafe` uses `std::uint32_t`.

- [x] **Step 5.3: Implement SharedPtr and WeakPtr**

Public API:

```cpp
template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe>
class SharedPtr;

template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe>
class WeakPtr;

template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe, typename... TArgs>
[[nodiscard]] SharedPtr<T, Mode> MakeShared(TArgs&&... args);

template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe, typename... TArgs>
[[nodiscard]] SharedPtr<T, Mode> MakeSharedInPlace(TArgs&&... args);
```

`MakeSharedInPlace` allocates object and control block in one AntMemory allocation.
Add coverage for `PtrThreadSafety::NotThreadSafe` construction, weak locking, and teardown in addition to the default thread-safe path.

- [x] **Step 5.4: Implement SharedRef**

`SharedRef<T>` wraps a non-null `SharedPtr<T>`. Construction from null must `ANT_CHECKF`.

Public helpers:

```cpp
template <typename T, typename... TArgs>
[[nodiscard]] SharedRef<T> MakeRef(TArgs&&... args);
```

- [x] **Step 5.5: Implement EnableSharedFromThis**

Public API:

```cpp
template <typename T>
class EnableSharedFromThis
{
public:
    [[nodiscard]] SharedPtr<T> AsShared();
    [[nodiscard]] SharedPtr<const T> AsShared() const;
};
```

When `MakeShared` constructs a type derived from `EnableSharedFromThis<T>`, initialize its internal weak pointer.

- [x] **Step 5.6: Add thread-safe stress test**

Add a test that copies a `SharedPtr<int>` from multiple threads:

```cpp
TEST_CASE("SharedPtr thread-safe mode supports concurrent retain release", "[Core][Ptr]")
{
    auto shared = Ant::MakeShared<int>(3);
    std::vector<std::thread> threads;

    for (int threadIndex = 0; threadIndex < 8; ++threadIndex)
    {
        threads.emplace_back([shared] {
            for (int i = 0; i < 1000; ++i)
            {
                Ant::SharedPtr<int> local = shared;
                REQUIRE(local);
                CHECK(*local == 3);
            }
        });
    }

    for (std::thread& thread : threads)
    {
        thread.join();
    }
}
```

- [x] **Step 5.7: Run focused tests and memory stats check**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Ptr],[Core][Memory]"
```

Expected: pointer allocations appear in Memory stats and no leaks remain at the end of tests.

- [ ] **Step 5.8: Commit**

```powershell
git add engine/Runtime/Core/Public/Templates tests/Core/PointerTests.cpp
git commit -m "feat: add ant shared pointer family"
```

## Task 6: IntrusivePtr, RefCounting, And PointerCasts

**Files:**

- Create: `engine/Runtime/Core/Public/Templates/IntrusivePtr.h`
- Create: `engine/Runtime/Core/Public/Templates/RefCounting.h`
- Create: `engine/Runtime/Core/Public/Templates/PointerCasts.h`
- Modify: `tests/Core/PointerTests.cpp`

- [x] **Step 6.1: Write intrusive and cast tests**

```cpp
namespace
{
    class IntrusiveThing final : public Ant::RefCountedBase<Ant::PtrThreadSafety::ThreadSafe>
    {
    public:
        int m_Value = 4;
    };

    struct Base
    {
        virtual ~Base() = default;
    };

    struct Derived final : Base
    {
        int m_Value = 6;
    };
}

TEST_CASE("IntrusivePtr retains explicit ref-counted objects", "[Core][Ptr]")
{
    Ant::IntrusivePtr<IntrusiveThing> pointer(new IntrusiveThing());
    CHECK(pointer->m_Value == 4);
    CHECK(pointer->GetRefCountForTesting() == 1);

    Ant::IntrusivePtr<IntrusiveThing> copy = pointer;
    CHECK(pointer->GetRefCountForTesting() == 2);
}

TEST_CASE("Pointer casts preserve shared ownership", "[Core][Ptr]")
{
    Ant::SharedPtr<Derived> derived = Ant::MakeShared<Derived>();
    Ant::SharedPtr<Base> base = Ant::StaticPointerCast<Base>(derived);
    Ant::SharedPtr<Derived> roundTrip = Ant::DynamicPointerCast<Derived>(base);

    REQUIRE(roundTrip);
    CHECK(roundTrip->m_Value == 6);
}
```

- [x] **Step 6.2: Implement RefCounting**

Public API:

```cpp
template <PtrThreadSafety Mode>
class RefCountedBase
{
public:
    void AddRef() const noexcept;
    void ReleaseRef() const noexcept;
    [[nodiscard]] std::uint32_t GetRefCountForTesting() const noexcept;

protected:
    RefCountedBase() = default;
    virtual ~RefCountedBase() = default;
};
```

`ReleaseRef` deletes `this` when the count reaches zero.

- [x] **Step 6.3: Implement IntrusivePtr**

Public API:

```cpp
template <typename T>
class IntrusivePtr final
{
public:
    IntrusivePtr() noexcept = default;
    explicit IntrusivePtr(T* pointer, bool bAddRef = true) noexcept;
    IntrusivePtr(const IntrusivePtr& other) noexcept;
    IntrusivePtr(IntrusivePtr&& other) noexcept;
    IntrusivePtr& operator=(const IntrusivePtr& other) noexcept;
    IntrusivePtr& operator=(IntrusivePtr&& other) noexcept;
    ~IntrusivePtr();
    [[nodiscard]] T* Get() const noexcept;
    void Reset(T* pointer = nullptr, bool bAddRef = true) noexcept;
};
```

- [x] **Step 6.4: Implement PointerCasts**

Provide:

```cpp
StaticPointerCast<T>(SharedPtr<U>)
ConstPointerCast<T>(SharedPtr<U>)
DynamicPointerCast<T>(SharedPtr<U>)
StaticPointerCast<T>(SharedRef<U>)
ConstPointerCast<T>(SharedRef<U>)
DynamicPointerCast<T>(SharedRef<U>)
```

Use `dynamic_cast` only when RTTI is enabled by the compiler. If RTTI is disabled, compile `DynamicPointerCast` only for polymorphic builds guarded by the existing target configuration.

- [ ] **Step 6.5: Run tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Ptr]"
git add engine/Runtime/Core/Public/Templates tests/Core/PointerTests.cpp
git commit -m "feat: add intrusive pointers and pointer casts"
```

Expected: all pointer tests pass.

## Task 7: AntLog 2.0 Records, Registry, And Sinks

**Files:**

- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Modify: `engine/Runtime/Core/Public/Logging/LogCategory.h`
- Modify: `engine/Runtime/Core/Public/Logging/LogSink.h`
- Create: `engine/Runtime/Core/Public/Logging/LogRecord.h`
- Create: `engine/Runtime/Core/Public/Logging/LogRegistry.h`
- Create: `engine/Runtime/Core/Public/Logging/LogFormatter.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Create: `engine/Runtime/Core/Private/Logging/ConsoleLogSink.cpp`
- Create: `engine/Runtime/Core/Private/Logging/FileLogSink.cpp`
- Create: `engine/Runtime/Core/Private/Logging/DebuggerLogSink.cpp`
- Create: `engine/Runtime/Core/Private/Logging/RingBufferLogSink.cpp`
- Modify: `tests/Core/LogTests.cpp`

- [x] **Step 7.1: Extend log tests first**

Add tests for fields, runtime category override, multiple sinks, ring buffer capacity, file sink, and fatal flush fake sink:

```cpp
TEST_CASE("ANT_LOG records rich source and thread metadata", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "metadata {}", 1);

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Sequence > 0);
    CHECK(sink->Records[0].m_Source.GetLine() > 0);
    CHECK(!sink->Records[0].m_ThreadIdText.empty());
}

TEST_CASE("LogRegistry runtime override filters categories", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    Ant::Core::LogRegistry::Get().SetVerbosityOverride("LogCoreTests", Ant::Core::LogVerbosity::Warning);
    ANT_LOG(LogCoreTests, Verbose, "hidden");
    ANT_LOG(LogCoreTests, Error, "visible");
    Ant::Core::LogRegistry::Get().ClearVerbosityOverride("LogCoreTests");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "visible");
}
```

- [x] **Step 7.2: Define LogRecord**

Use:

```cpp
struct LogRecord
{
    std::uint64_t m_Sequence = 0;
    double m_TimeSeconds = 0.0;
    std::string m_ThreadIdText;
    Name m_Category;
    LogVerbosity m_Verbosity = LogVerbosity::Log;
    SourceLocation m_Source;
    std::string m_Message;
};
```

- [x] **Step 7.3: Convert sinks to AntPtr**

Change:

```cpp
void AddSink(std::shared_ptr<ILogSink> sink);
std::vector<std::shared_ptr<ILogSink>> m_Sinks;
```

to:

```cpp
void AddSink(Ant::SharedPtr<ILogSink> sink);
std::vector<Ant::SharedPtr<ILogSink>> m_Sinks;
```

Keep sink objects non-copyable through the interface.

- [x] **Step 7.4: Implement LogRegistry**

Public API:

```cpp
class LogRegistry final
{
public:
    static LogRegistry& Get();
    void RegisterCategory(LogCategory& category);
    void SetVerbosityOverride(std::string_view categoryName, LogVerbosity verbosity);
    void ClearVerbosityOverride(std::string_view categoryName);
    [[nodiscard]] LogVerbosity ResolveVerbosity(const LogCategory& category) const;
};
```

`ANT_DEFINE_LOG_CATEGORY` registers the category lazily on first use or during static construction without requiring heap allocation from memory-tracker critical paths.

- [x] **Step 7.5: Implement sink types**

Required public or private construction helpers:

```cpp
SharedPtr<ILogSink> MakeConsoleLogSink();
SharedPtr<ILogSink> MakeDebuggerLogSink();
SharedPtr<ILogSink> MakeFileLogSink(std::filesystem::path path);
SharedPtr<RingBufferLogSink> MakeRingBufferLogSink(std::size_t capacity);
```

`RingBufferLogSink` exposes:

```cpp
std::vector<LogRecord> Snapshot() const;
```

`FileLogSink` writes one formatted line per record and flushes on `Fatal`.

- [x] **Step 7.6: Implement boot backlog and fatal flush**

Logger stores a bounded backlog of recent records before full sink setup. Add:

```cpp
void SerializeBacklog(ILogSink& sink) const;
void Flush();
```

`Logger::Log` calls `Flush` before invoking `Debug::CheckFailed` for `Fatal`.

- [x] **Step 7.7: Run log tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: existing lazy formatting tests still pass; new registry, sink, file, ring buffer, and flush tests pass.

- [ ] **Step 7.8: Commit**

```powershell
git add engine/Runtime/Core tests/Core/LogTests.cpp
git commit -m "feat: upgrade core logging infrastructure"
```

## Task 8: HandleTable And ReferenceCollector

**Files:**

- Create: `engine/Runtime/Core/Public/Handles/Handle.h`
- Create: `engine/Runtime/Core/Public/Handles/HandleTable.h`
- Create: `engine/Runtime/Core/Public/Handles/ReferenceCollector.h`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `tests/Core/HandleTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 8.1: Write handle table tests**

```cpp
#include "Handles/HandleTable.h"

#include <catch_amalgamated.hpp>

namespace
{
    struct TestHandleTag {};
    using TestHandle = Ant::Core::Handle<TestHandleTag>;
}

TEST_CASE("HandleTable rejects stale handles after reuse", "[Core][Handle]")
{
    Ant::Core::HandleTable<int, TestHandleTag> table;
    const TestHandle first = table.Insert(7);

    REQUIRE(table.Resolve(first) != nullptr);
    CHECK(*table.Resolve(first) == 7);

    table.Remove(first);
    CHECK(table.Resolve(first) == nullptr);

    const TestHandle second = table.Insert(9);
    CHECK(second.m_Index == first.m_Index);
    CHECK(second.m_Generation != first.m_Generation);
    CHECK(table.Resolve(first) == nullptr);
    CHECK(*table.Resolve(second) == 9);
}
```

- [x] **Step 8.2: Implement typed Handle**

```cpp
template <typename TTag>
struct Handle final
{
    static constexpr std::uint32_t InvalidIndex = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t m_Index = InvalidIndex;
    std::uint32_t m_Generation = 0;

    constexpr Handle() noexcept = default;
    constexpr Handle(std::uint32_t index, std::uint32_t generation) noexcept;
    [[nodiscard]] constexpr bool IsValid() const noexcept;
    friend constexpr bool operator==(const Handle&, const Handle&) noexcept = default;
};
```

- [x] **Step 8.3: Implement HandleTable**

Use vector slots:

```cpp
template <typename TObject, typename TTag>
class HandleTable final
{
public:
    template <typename... TArgs>
    [[nodiscard]] Handle<TTag> Emplace(TArgs&&... args);
    [[nodiscard]] Handle<TTag> Insert(TObject object);
    [[nodiscard]] TObject* Resolve(Handle<TTag> handle) noexcept;
    [[nodiscard]] const TObject* Resolve(Handle<TTag> handle) const noexcept;
    bool Remove(Handle<TTag> handle);
    void Clear();
    [[nodiscard]] std::size_t GetLiveCount() const noexcept;
};
```

Generation starts at `1`; removing increments generation and pushes index into a free list.

- [x] **Step 8.4: Implement ReferenceCollector**

Keep it minimal:

```cpp
class ReferenceCollector
{
public:
    virtual ~ReferenceCollector() = default;
    virtual void AddObjectReference(std::string_view owner, std::string_view referenceName, Guid id) = 0;
    virtual void AddAssetReference(std::string_view owner, std::string_view referenceName, std::string_view assetPath) = 0;
};

class ReferenceEnumerable
{
public:
    virtual ~ReferenceEnumerable() = default;
    virtual void CollectReferences(ReferenceCollector& collector) const = 0;
};
```

This is an enumeration bridge for later systems, not a garbage collector.

- [ ] **Step 8.5: Run focused tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Handle]"
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/HandleTests.cpp
git commit -m "feat: add core handle and reference foundation"
```

Expected: handle create, destroy, reuse, stale lookup, invalid handle, and fake reference traversal tests pass.

## Task 9: Core Self-Hosting Migration

**Files:**

- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Modify: `engine/Runtime/Core/Public/Misc/Assert.h`
- Modify: `engine/Runtime/Core/Private/Assert.cpp`
- Modify: `tests/Core/AssertTests.cpp`
- Modify: `tests/Core/LogTests.cpp`
- Modify: `tests/Core/MemoryTests.cpp`

- [x] **Step 9.1: Convert Core logger internals to AntPtr**

Use `SharedPtr<ILogSink>` in logger state. Use `MakeShared<ConsoleLogSink>()` in `ResetToDefaultSinks`.

- [x] **Step 9.2: Route asserts through SourceLocation**

Change `AssertContext`:

```cpp
struct AssertContext
{
    const char* Expression = "";
    Ant::SourceLocation Location;
    std::string Message;
};
```

Keep compatibility macros:

```cpp
#define ANT_CHECKF(expression, format, ...) \
    do { if (!(expression)) { ::Ant::Core::Debug::CheckFailed(#expression, ::Ant::SourceLocation::Current(), ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__)); } } while (false)
```

- [x] **Step 9.3: Make memory diagnostics safe before logging**

Add tests that call memory leak report capture after `Logger::Get().ClearSinks()` and after `Logger::Get().ResetToDefaultSinks()`.

Expected: both paths complete without recursive allocation failures.

- [ ] **Step 9.4: Run Core suite and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe'
git add engine/Runtime/Core tests/Core
git commit -m "refactor: migrate core diagnostics onto core primitives"
```

Expected: all Core tests pass except the public ownership boundary test if public modules are not migrated yet.

## Task 10: Application And DebugUI Public Ownership Migration

**Files:**

- Modify: `engine/Runtime/Application/Public/Application.h`
- Modify: `engine/Runtime/Application/Public/EngineLoop.h`
- Modify: `engine/Runtime/Application/Private/Application.cpp`
- Modify: `engine/Runtime/Application/Private/EngineLoop.cpp`
- Modify: `engine/Runtime/Application/Private/Windows/WindowsApplication.h`
- Modify: `engine/Runtime/Application/Private/Windows/WindowsApplication.cpp`
- Modify: `engine/Runtime/DebugUI/Public/DebugUISystem.h`
- Modify: `engine/Runtime/DebugUI/Private/DebugUISystem.cpp`
- Modify: `tests/Application/EngineLoopTests.cpp`
- Modify: `tests/DebugUI/DebugUISystemTests.cpp`

- [x] **Step 10.1: Write or update tests for Application ownership**

Update test helper types to expect:

```cpp
Ant::UniquePtr<Ant::Application::IApplication> CreateApplication();
Ant::SharedPtr<Ant::Application::IWindow> IApplication::MakeWindow(const WindowDesc& desc);
```

Expected initial failure: type mismatch while production still returns STL pointers.

- [x] **Step 10.2: Migrate Application public headers**

Replace `<memory>` includes with Ant pointer headers. Use:

```cpp
virtual Ant::SharedPtr<IWindow> MakeWindow(const WindowDesc& desc) = 0;
Ant::UniquePtr<IApplication> CreateApplication();
explicit EngineLoop(Ant::UniquePtr<IApplication> application);
Ant::SharedPtr<IWindow> m_MainWindow;
```

- [x] **Step 10.3: Migrate Windows implementation**

Replace `std::make_unique` with `Ant::MakeUnique` and `std::make_shared` with `Ant::MakeShared`.

- [x] **Step 10.4: Migrate DebugUI public ownership**

Change:

```cpp
explicit DebugUISystem(std::unique_ptr<IDebugUIBackend> backend);
std::unique_ptr<IDebugUIBackend> m_Backend;
```

to:

```cpp
explicit DebugUISystem(Ant::UniquePtr<IDebugUIBackend> backend);
Ant::UniquePtr<IDebugUIBackend> m_Backend;
```

Update panel factories only where the ownership crosses a public DebugUI API.

- [ ] **Step 10.5: Run focused tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntApplicationTests AntDebugUITests
& '.\out\build\windows-vs2026\tests\Debug\AntApplicationTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntDebugUITests.exe'
git add engine/Runtime/Application engine/Runtime/DebugUI tests/Application tests/DebugUI
git commit -m "refactor: migrate application and debugui ownership"
```

Expected: Application and DebugUI tests pass.

## Task 11: RHI And Backend Public Ownership Migration

**Files:**

- Modify: `engine/Runtime/RHI/Public/RHIDevice.h`
- Modify: `engine/Runtime/RHI/Public/RHIBackend.h`
- Modify: `engine/Runtime/RHI/Private/RHIBackend.cpp`
- Modify: `engine/Runtime/RHI/Backends/NullRHI/Private/NullRHI.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Public/D3D12RHI.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12RHI.cpp`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.h`
- Modify: `engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12Device.cpp`
- Modify: `tests/RHI/RHITests.cpp`
- Modify: `tests/RHI/NullRHITests.cpp`
- Modify: `tests/RHI/D3D12*.cpp`

- [x] **Step 11.1: Update RHI factory tests first**

Tests should expect:

```cpp
Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::RHI::CreateDevice(desc);
Ant::UniquePtr<Ant::RHI::IRHIBuffer> buffer = device->CreateBuffer(desc, data);
```

- [x] **Step 11.2: Migrate public RHI creation APIs**

Change `std::unique_ptr` returns to `Ant::UniquePtr` in `IRHIDevice`, `RHIDeviceFactory`, `CreateDevice`, and backend public factory headers.

- [x] **Step 11.3: Migrate NullRHI implementation**

Use `MakeUnique` for public resources:

```cpp
return Ant::MakeUnique<NullBuffer>(desc, initialData);
```

- [x] **Step 11.4: Migrate D3D12 public returns**

Use Ant `UniquePtr` at public function boundaries. Keep private `std::shared_ptr<D3D12CommandQueue>`, descriptor leases, and COM `ComPtr` as private implementation details documented in `milestone-9-core-foundation-exceptions.md`.

- [ ] **Step 11.5: Run RHI tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRHITests AntNullRHITests AntD3D12RHITests
& '.\out\build\windows-vs2026\tests\Debug\AntRHITests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntNullRHITests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntD3D12RHITests.exe'
git add engine/Runtime/RHI tests/RHI docs/architecture/milestone-9-core-foundation-exceptions.md
git commit -m "refactor: migrate rhi public ownership"
```

Expected: RHI, NullRHI, and D3D12RHI tests pass.

## Task 12: Renderer And RenderCore Public Ownership Migration

**Files:**

- Modify: `engine/Runtime/Renderer/Public/FirstLightRenderer.h`
- Modify: `engine/Runtime/Renderer/Public/MaterialRenderResource.h`
- Modify: `engine/Runtime/Renderer/Public/RenderScene.h`
- Modify: `engine/Runtime/Renderer/Public/StaticMeshRenderResource.h`
- Modify: `engine/Runtime/Renderer/Private/*.cpp`
- Modify: `tests/Renderer/*.cpp`
- Modify: `tests/RenderCore/*.cpp` if RHI type changes affect graph tests.

- [x] **Step 12.1: Update renderer tests to Ant pointer types**

Replace public expectations with `Ant::UniquePtr` and `Ant::SharedPtr`.

- [x] **Step 12.2: Migrate renderer-owned RHI resources**

Replace fields such as:

```cpp
std::unique_ptr<Ant::RHI::IRHIBuffer> m_VertexBuffer;
```

with:

```cpp
Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_VertexBuffer;
```

Use `Ant::MakeUnique` for renderer-owned objects such as `SceneRenderer`, `StaticMeshRenderResource`, `MaterialRenderResource`, and `RenderPrimitive`.

- [x] **Step 12.3: Migrate material and mesh shared asset references only if still used before M9 AssetHandle**

Use `Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>` and `Ant::SharedPtr<const Ant::Asset::MaterialAsset>` as transitional ownership. Add a note in the exception document that M9 will replace asset shared ownership with `AssetHandle` and soft asset references.

- [ ] **Step 12.4: Run renderer tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntRenderCoreTests AntRendererTests
& '.\out\build\windows-vs2026\tests\Debug\AntRenderCoreTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntRendererTests.exe'
git add engine/Runtime/Renderer engine/Runtime/RenderCore tests/Renderer tests/RenderCore docs/architecture/milestone-9-core-foundation-exceptions.md
git commit -m "refactor: migrate renderer public ownership"
```

Expected: RenderCore and Renderer tests pass.

## Task 13: Scene, Asset, Serialization, Script, And Editor Migration

**Files:**

- Modify: `engine/Runtime/Scene/Public/Actor.h`
- Modify: `engine/Runtime/Scene/Public/Level.h`
- Modify: `engine/Runtime/Scene/Public/World.h`
- Modify: `engine/Runtime/Scene/Public/SceneReflection.h`
- Modify: `engine/Runtime/Scene/Public/StaticMeshComponent.h`
- Modify: `engine/Runtime/Scene/Private/*.cpp`
- Modify: `engine/Runtime/Asset/Public/MaterialAsset.h`
- Modify: `engine/Runtime/Asset/Private/MaterialAsset.cpp`
- Modify: `engine/Runtime/Serialization/Public/*.h` only if result primitives are adopted at public boundaries in this milestone.
- Modify: `engine/Runtime/Script/Public/ScriptComponent.h`
- Modify: `engine/Runtime/Script/Private/*.cpp`
- Modify: `engine/Editor/AntEditor/Public/*.h`
- Modify: `engine/Editor/AntEditor/Private/*.cpp`
- Modify: `tests/Scene/*.cpp`
- Modify: `tests/Asset/*.cpp`
- Modify: `tests/Serialization/*.cpp`
- Modify: `tests/Script/*.cpp`
- Modify: `tests/Editor/*.cpp`

- [x] **Step 13.1: Update Scene tests**

Use `Ant::UniquePtr<Actor>` and `Ant::UniquePtr<ActorComponent>` at ownership-taking APIs:

```cpp
ActorComponent* AddComponent(Ant::UniquePtr<ActorComponent> component);
ActorHandle AddActor(Ant::UniquePtr<Actor> actor);
```

- [x] **Step 13.2: Migrate Scene ownership**

Replace public `std::unique_ptr` component and actor ownership with `Ant::UniquePtr`. Keep raw pointer returns for resolved actors/components because World and Actor own those objects.

- [x] **Step 13.3: Migrate Scene asset references**

Use `Ant::SharedPtr<const StaticMeshAsset>` and `Ant::SharedPtr<const MaterialAsset>` as a transitional public type until M9 asset handles land.

Do not introduce `AssetHandle` in M9.0; record the transition in the exception document.

- [x] **Step 13.4: Migrate Asset material texture reference**

Replace `std::shared_ptr<const TextureAsset>` with `Ant::SharedPtr<const TextureAsset>`.

- [x] **Step 13.5: Migrate Script backend ownership**

Replace `std::shared_ptr<IScriptBackend>` and `std::unique_ptr<ScriptContext>` in public script APIs with Ant pointer equivalents.

- [x] **Step 13.6: Migrate Editor public headers**

Replace:

```cpp
std::unique_ptr<Impl>
std::shared_ptr<EditorLogBuffer>
std::shared_ptr<const StaticMeshAsset>
```

with:

```cpp
Ant::UniquePtr<Impl>
Ant::SharedPtr<EditorLogBuffer>
Ant::SharedPtr<const StaticMeshAsset>
```

- [ ] **Step 13.7: Run focused tests and commit**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntAssetTests AntSceneTests AntSerializationTests AntScriptTests AntEditorTests
& '.\out\build\windows-vs2026\tests\Debug\AntAssetTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntSceneTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntSerializationTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntScriptTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe'
git add engine/Runtime/Scene engine/Runtime/Asset engine/Runtime/Serialization engine/Runtime/Script engine/Editor/AntEditor tests/Scene tests/Asset tests/Serialization tests/Script tests/Editor docs/architecture/milestone-9-core-foundation-exceptions.md
git commit -m "refactor: migrate scene asset script and editor ownership"
```

Expected: all focused tests pass.

## Task 14: Public Boundary Gate Closure

**Files:**

- Modify: `tests/Core/PublicOwnershipBoundaryTests.cpp`
- Modify: `docs/architecture/milestone-9-core-foundation-exceptions.md`

- [x] **Step 14.1: Run public boundary grep**

Use this exact command. Do not use `engine/Runtime/*/Public` in PowerShell because that glob can be passed incorrectly to `rg`.

```powershell
$PublicHeaderRoots = @(
  'engine/Runtime/Application/Public',
  'engine/Runtime/Asset/Public',
  'engine/Runtime/Core/Public',
  'engine/Runtime/DebugUI/Public',
  'engine/Runtime/GeometryCore/Public',
  'engine/Runtime/Reflection/Public',
  'engine/Runtime/RenderCore/Public',
  'engine/Runtime/Renderer/Public',
  'engine/Runtime/RHI/Public',
  'engine/Runtime/RHI/Backends/NullRHI/Public',
  'engine/Runtime/RHI/Backends/D3D12RHI/Public',
  'engine/Runtime/Scene/Public',
  'engine/Runtime/Script/Public',
  'engine/Runtime/Serialization/Public',
  'engine/Editor/AntEditor/Public'
)
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" $PublicHeaderRoots -g "*.h"
```

Expected: no output and ripgrep exit code `1`. If a public exception is truly required, it must be listed in `milestone-9-core-foundation-exceptions.md` with a reason, owner, and removal trigger before this gate is accepted.

- [x] **Step 14.2: Tighten the ownership test**

Update `IsDocumentedException` to read `docs/architecture/milestone-9-core-foundation-exceptions.md` or to include the exact remaining public exception paths. Prefer reading the document so the test and documentation cannot drift.

- [x] **Step 14.3: Run Core tests**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe'
```

Expected: `PublicOwnershipBoundaryTests` passes.

- [ ] **Step 14.4: Commit**

```powershell
git add tests/Core/PublicOwnershipBoundaryTests.cpp docs/architecture/milestone-9-core-foundation-exceptions.md
git commit -m "test: close core ownership boundary gate"
```

## Task 15: Sandbox And AntEditor Memory/Log Smoke Integration

**Files:**

- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/Sandbox/src/SandboxRunMode.h`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/AntEditor/src/Main.cpp`
- Modify: `programs/AntEditor/src/AntEditorRunMode.h`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `engine/Editor/AntEditor/Private/ImGui/LogConsolePanel.cpp`
- Modify: `tests/Sandbox/SandboxModeTests.cpp`
- Modify: `tests/Editor/AntEditorRunModeTests.cpp`
- Modify: `tests/Editor/EditorCoreTests.cpp`

- [x] **Step 15.1: Add smoke diagnostics helpers**

After `EngineLoop` and the application listener have been destroyed, call:

```cpp
Ant::Memory::DumpMemorySummaryToLog("Shutdown memory summary");
Ant::Core::Logger::Get().Flush();
```

For smoke modes, emit a stable display line:

```text
[Display][LogEngineLoop] Engine loop exited
[Display][LogCore] Shutdown memory summary: live=<bytes> peak=
```

The exact peak value can vary; CMake regex should match the prefix and numeric fields.

- [x] **Step 15.2: Update Sandbox smoke regex**

In `programs/Sandbox/CMakeLists.txt`, extend `ANT_SANDBOX_SMOKE_OUTPUT_REGEX`, render smoke regexes, and NullRHI smoke regex to include:

```cmake
"\\[Display\\]\\[LogEngineLoop\\] Engine loop exited\r?\n\\[Display\\]\\[LogCore\\] Shutdown memory summary: live=[0-9]+ peak=[0-9]+ allocations=[0-9]+ frees=[0-9]+"
```

- [x] **Step 15.3: Update AntEditor smoke regex**

In `programs/AntEditor/CMakeLists.txt`, extend smoke regexes with the same memory summary line. Keep existing `AntEditor context created`, `panels registered`, and renderer lines.

- [x] **Step 15.4: Run smoke-focused targets**

In `LogConsolePanel.cpp`, color log rows by `LogVerbosity` during ImGui drawing.
Use UE-style severity cues: `Fatal`/`Error` red, `Warning` yellow, normal logs
using the default foreground, and verbose logs muted gray. Keep this as an
AntEditor presentation concern; do not change Core log records or sink formats.

Add an editor test that guards the verbosity-color mapping and `ImGui::TextColored`
path so later LogConsole edits do not accidentally flatten severity color again.
Keep high-frequency renderer success messages, such as per-frame first-light
renders, out of default-visible `Display` logs so the Log Console remains usable.
Add a renderer logging regression test for that default noise budget.
Refine the Log Console toward UE Output Log ergonomics without copying the full
Slate stack: raise the editor log buffer default capacity from 512 to 10000,
keep drop-oldest protection with a dropped-record counter, expose discovered
categories as a checkbox popup, add explicit severity toggles for error,
warning, normal log, and verbose groups, and render records in a compact
`Level | Category | Message` table with a top toolbar and filtered/total/capacity
status text.

- [x] **Step 15.5: Run smoke-focused targets**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntSandbox AntEditor AntSandboxModeTests AntEditorTests AntRendererTests
& '.\out\build\windows-vs2026\tests\Debug\AntSandboxModeTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe'
& '.\out\build\windows-vs2026\tests\Debug\AntEditorTests.exe' "Editor log console exposes toolbar category severity and count controls"
& '.\out\build\windows-vs2026\tests\Debug\AntRendererTests.exe' "FirstLightRenderer does not spam a display log every frame"
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSandbox.*Smoke|AntEditor.*Smoke"
```

Expected: Sandbox smoke, Sandbox render smoke, Sandbox NullRHI smoke, AntEditor smoke, AntEditor render smoke, and AntEditor NullRHI smoke pass.

- [ ] **Step 15.6: Commit**

```powershell
git add programs/Sandbox programs/AntEditor tests/Sandbox tests/Editor
git commit -m "feat: emit memory diagnostics in sandbox and editor smokes"
```

## Task 16: Final M9.0 Verification And Documentation Closure

**Files:**

- Modify: `docs/architecture/phase-2-roadmap.md`
- Modify: `docs/architecture/milestone-9-core-foundation-implementation-plan.md`
- Modify: `docs/architecture/milestone-9-core-foundation-exceptions.md`

- [x] **Step 16.1: Run full focused build**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntMathTests AntReflectionTests AntApplicationTests AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSerializationTests AntScriptTests AntDebugUITests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
```

Expected: all listed targets build.

- [x] **Step 16.2: Run full CTest**

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: all registered tests pass, including Sandbox and AntEditor smoke tests.

- [x] **Step 16.3: Run ownership gate**

```powershell
$PublicHeaderRoots = @(
  'engine/Runtime/Application/Public',
  'engine/Runtime/Asset/Public',
  'engine/Runtime/Core/Public',
  'engine/Runtime/DebugUI/Public',
  'engine/Runtime/GeometryCore/Public',
  'engine/Runtime/Reflection/Public',
  'engine/Runtime/RenderCore/Public',
  'engine/Runtime/Renderer/Public',
  'engine/Runtime/RHI/Public',
  'engine/Runtime/RHI/Backends/NullRHI/Public',
  'engine/Runtime/RHI/Backends/D3D12RHI/Public',
  'engine/Runtime/Scene/Public',
  'engine/Runtime/Script/Public',
  'engine/Runtime/Serialization/Public',
  'engine/Editor/AntEditor/Public'
)
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" $PublicHeaderRoots -g "*.h"
```

Expected: no output and ripgrep exit code `1`. Run a separate broad scan for private implementation exceptions and compare it against `docs/architecture/milestone-9-core-foundation-exceptions.md`.

- [x] **Step 16.4: Run hygiene gate**

```powershell
git diff --check
git status --short
```

Expected: `git diff --check` reports no whitespace errors. `git status --short` shows only intentional M9.0 changes before commit.

- [x] **Step 16.5: Update docs with closure evidence**

In `docs/architecture/phase-2-roadmap.md`, update M9.0 status wording only after implementation and verification are complete. Add the exact verification commands and observed pass counts to this plan's closure section.

- [ ] **Step 16.6: Commit final closure**

```powershell
git add docs/architecture/phase-2-roadmap.md docs/architecture/milestone-9-core-foundation-implementation-plan.md docs/architecture/milestone-9-core-foundation-exceptions.md
git commit -m "docs: close milestone 9 core foundation"
```

## Closure Evidence

Implementation and verification completed on 2026-07-08 in the `windows-vs2026-debug` build tree.

The per-task Git commit steps above were not executed as separate commits, so they are left unchecked. The implemented and verified M9.0 work was committed on this branch as `13c2019 feat: implement milestone 9 core foundation`; subsequent review-hardening changes should be committed separately.

Verification commands and observed results:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
```

Result: configure and generate completed successfully.

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntMathTests AntReflectionTests AntApplicationTests AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSerializationTests AntScriptTests AntDebugUITests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
```

Result: all requested M9.0 focused targets built successfully, including the targets registered in full CTest.

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Result: 24/24 tests passed, 0 failed, including Sandbox and AntEditor smoke paths.

```powershell
$PublicHeaderRoots = @(
  'engine/Runtime/Application/Public',
  'engine/Runtime/Asset/Public',
  'engine/Runtime/Core/Public',
  'engine/Runtime/DebugUI/Public',
  'engine/Runtime/GeometryCore/Public',
  'engine/Runtime/Reflection/Public',
  'engine/Runtime/RenderCore/Public',
  'engine/Runtime/Renderer/Public',
  'engine/Runtime/RHI/Public',
  'engine/Runtime/RHI/Backends/NullRHI/Public',
  'engine/Runtime/RHI/Backends/D3D12RHI/Public',
  'engine/Runtime/Scene/Public',
  'engine/Runtime/Script/Public',
  'engine/Runtime/Serialization/Public',
  'engine/Editor/AntEditor/Public'
)
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" $PublicHeaderRoots -g "*.h"
```

Result: no output; `rg` exited with code 1 as expected.

```powershell
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" engine/Runtime engine/Editor/AntEditor -g "*.h" -g "*.cpp"
```

Result: remaining hits are isolated to `engine/Runtime/RHI/Backends/D3D12RHI/Private/*` and are recorded in `milestone-9-core-foundation-exceptions.md`.

```powershell
git diff --check
```

Result: exited successfully with no whitespace errors. Git emitted LF-to-CRLF notices for touched files on this Windows checkout.

## Command Reference

Use these commands during execution:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests AntMathTests AntReflectionTests AntApplicationTests AntAssetTests AntSceneTests AntRHITests AntNullRHITests AntD3D12RHITests AntRenderCoreTests AntRendererTests AntSerializationTests AntScriptTests AntDebugUITests AntEditorTests AntSandboxModeTests AntSandbox AntEditor
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure -R "AntSandbox.*Smoke|AntEditor.*Smoke"
$PublicHeaderRoots = @(
  'engine/Runtime/Application/Public',
  'engine/Runtime/Asset/Public',
  'engine/Runtime/Core/Public',
  'engine/Runtime/DebugUI/Public',
  'engine/Runtime/GeometryCore/Public',
  'engine/Runtime/Reflection/Public',
  'engine/Runtime/RenderCore/Public',
  'engine/Runtime/Renderer/Public',
  'engine/Runtime/RHI/Public',
  'engine/Runtime/RHI/Backends/NullRHI/Public',
  'engine/Runtime/RHI/Backends/D3D12RHI/Public',
  'engine/Runtime/Scene/Public',
  'engine/Runtime/Script/Public',
  'engine/Runtime/Serialization/Public',
  'engine/Editor/AntEditor/Public'
)
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" $PublicHeaderRoots -g "*.h"
rg -n "std::unique_ptr|std::shared_ptr|std::weak_ptr|std::make_unique|std::make_shared" engine/Runtime engine/Editor/AntEditor -g "*.h" -g "*.cpp"
git diff --check
```

If configure or build reports `generate.stamp` or access-denied errors, rerun the same explicit CMake command once before treating it as a source regression.

## Self-Review Checklist For Implementers

- Every M9.0 workstream in `docs/architecture/phase-2-roadmap.md` maps to at least one task above.
- Memory tracking works before full logging setup.
- Shared pointer control blocks allocate through `AntMemory`.
- Log filtered messages do not format arguments.
- Fatal logs flush sinks before asserting or aborting.
- `HandleTable` invalidates stale handles deterministically.
- Actor/component lifetime remains owner plus handle/reference oriented, not default shared ownership.
- Asset shared ownership is transitional and explicitly points toward M9 `AssetHandle` and soft references.
- Public Runtime and AntEditor ownership grep passes with documented exceptions only.
- Both `AntSandbox` and `AntEditor` smoke paths prove memory/log diagnostics.

## Execution Choice

Recommended execution mode is subagent-driven development:

1. One fresh worker per task or small task group.
2. Main thread reviews every returned diff.
3. Focused tests run after each task.
4. Full build, CTest, smoke, ownership grep, and `git diff --check` run before closure.

Inline execution is acceptable if the implementer keeps the task boundaries and commits intact.
