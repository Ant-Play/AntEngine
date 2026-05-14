# Milestone 0 Repository Build Skeleton Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the first AntEngine repository skeleton with CMake, C++20, Core, Math, Sandbox, tests, and initial docs.

**Architecture:** This milestone creates the smallest buildable engine shape from the approved architecture spec. Runtime modules begin with `Core` and `Math`, `Sandbox` proves the engine can link into an executable, and CTest proves the project can run automated checks before D3D12 work starts.

**Tech Stack:** C++20, CMake, CTest, Windows/MSVC through the `D:\VS2026` developer shell, Git.

---

## Source Spec

Use this design document as the source of truth:

- `docs/superpowers/specs/2026-05-13-antengine-architecture-design.md`

Milestone 0 implements only the first implementation scope from that spec:

- repository metadata
- CMake workspace
- C++20 configuration
- Visual Studio 2026 solution generation through CMake
- `Core` module with basic definitions
- `Math` module with full-name vector types
- `Sandbox` executable
- first test executable
- initial docs

## File Structure

Create or modify these files:

```text
G:\AntEngine
  .clang-format
  .editorconfig
  .gitignore
  CMakeLists.txt
  CMakePresets.json
  GenerateVS2026Solution.cmd
  README.md
  cmake/
    AntCompilerOptions.cmake
  docs/
    architecture/
      coding-style.md
      module-map.md
    build.md
    superpowers/
      plans/
        2026-05-13-milestone-0-repository-build-skeleton.md
      specs/
        2026-05-13-antengine-architecture-design.md
  engine/
    Runtime/
      Core/
        CMakeLists.txt
        include/
          Ant/
            Core/
              Version.h
        src/
          Version.cpp
      Math/
        CMakeLists.txt
        include/
          Ant/
            Math/
              Vector.h
        src/
          Vector.cpp
  programs/
    Sandbox/
      CMakeLists.txt
      src/
        Main.cpp
  tests/
    CMakeLists.txt
    Core/
      VersionTests.cpp
    Math/
      VectorTests.cpp
    TestSupport/
      TestMacros.h
  third_party/
    README.md
```

## Task 1: Repository Metadata

**Files:**

- Create: `.gitignore`
- Create: `.editorconfig`
- Create: `.clang-format`
- Create: `README.md`
- Create: `third_party/README.md`

- [ ] **Step 1: Create `.gitignore`**

```gitignore
# Build output
build/
out/

# CMake generated files
CMakeCache.txt
CMakeFiles/
cmake_install.cmake
compile_commands.json

# Visual Studio
.vs/
*.sln
*.vcxproj
*.vcxproj.filters
*.vcxproj.user
*.user
*.suo

# JetBrains / VS Code local settings
.idea/
.vscode/

# Binaries and intermediates
*.exe
*.dll
*.lib
*.obj
*.pdb
*.ilk
*.exp

# Logs
*.log
```

- [ ] **Step 2: Create `.editorconfig`**

```ini
root = true

[*]
charset = utf-8
end_of_line = lf
insert_final_newline = true
indent_style = space
indent_size = 4
trim_trailing_whitespace = true

[*.md]
trim_trailing_whitespace = false

[*.{cmake,txt,json}]
indent_size = 2
```

- [ ] **Step 3: Create `.clang-format`**

```yaml
BasedOnStyle: Microsoft
Language: Cpp
Standard: c++20
IndentWidth: 4
ColumnLimit: 100
NamespaceIndentation: All
AllowShortFunctionsOnASingleLine: Empty
AllowShortIfStatementsOnASingleLine: Never
AllowShortLoopsOnASingleLine: false
PointerAlignment: Left
SortIncludes: CaseSensitive
```

- [ ] **Step 4: Create `README.md`**

````markdown
# AntEngine

AntEngine is a personal C++20 game engine. The first direction is:

1. Build a small usable game engine.
2. Grow into a modern renderer with a proper RHI.
3. Add UE-style architecture where it provides long-term value.

The first milestone builds the repository skeleton, CMake workspace, Core module,
Math module, Sandbox executable, and test entry points.

## Build

Use a Visual Studio developer shell from `D:\VS2026`, then run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

## Layout

- `engine/Runtime`: runtime engine modules.
- `programs/Sandbox`: first executable testbed.
- `tests`: automated tests run by CTest.
- `docs`: architecture, build, and planning docs.
````

- [ ] **Step 5: Create `third_party/README.md`**

```markdown
# Third Party Dependencies

AntEngine starts with no vendored third-party source in Milestone 0.

When a dependency is introduced, record:

- dependency name
- version or commit
- license
- source URL
- integration method
- modules that depend on it
```

- [ ] **Step 6: Verify repository metadata files exist**

Run:

```powershell
Get-ChildItem -Force .gitignore, .editorconfig, .clang-format, README.md, third_party/README.md
```

Expected: PowerShell lists all five files without an error.

- [ ] **Step 7: Commit repository metadata**

Run:

```powershell
git add .gitignore .editorconfig .clang-format README.md third_party/README.md
git commit -m "chore: add repository metadata"
```

Expected: Git creates a commit containing the five metadata files.

## Task 2: Minimal CMake Workspace

**Files:**

- Create: `CMakeLists.txt`
- Create: `CMakePresets.json`
- Create: `cmake/AntCompilerOptions.cmake`

- [ ] **Step 1: Create root `CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.26)

project(AntEngine
  VERSION 0.1.0
  DESCRIPTION "A personal C++20 game engine"
  LANGUAGES CXX
)

option(ANT_BUILD_TESTS "Build AntEngine tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AntCompilerOptions)
```

- [ ] **Step 2: Create `cmake/AntCompilerOptions.cmake`**

```cmake
function(ant_configure_target target_name)
  target_compile_features(${target_name} PUBLIC cxx_std_20)

  if(MSVC)
    target_compile_options(${target_name} PRIVATE
      /W4
      /permissive-
      /Zc:__cplusplus
      /Zc:preprocessor
    )
  else()
    target_compile_options(${target_name} PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
  endif()

  target_compile_definitions(${target_name} PRIVATE
    $<$<CONFIG:Debug>:ANT_DEBUG=1>
    $<$<CONFIG:Release>:ANT_RELEASE=1>
    $<$<CONFIG:RelWithDebInfo>:ANT_RELEASE=1>
    $<$<CONFIG:MinSizeRel>:ANT_RELEASE=1>
  )
endfunction()
```

- [ ] **Step 3: Create `CMakePresets.json`**

```json
{
  "version": 6,
  "cmakeMinimumRequired": {
    "major": 3,
    "minor": 26,
    "patch": 0
  },
  "configurePresets": [
    {
      "name": "windows-msvc-debug",
      "displayName": "Windows MSVC Debug",
      "description": "Debug build using MSVC from the active Visual Studio developer shell.",
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/out/build/${presetName}",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "CMAKE_EXPORT_COMPILE_COMMANDS": "ON",
        "ANT_BUILD_TESTS": "ON"
      }
    }
  ],
  "buildPresets": [
    {
      "name": "windows-msvc-debug",
      "configurePreset": "windows-msvc-debug"
    }
  ],
  "testPresets": [
    {
      "name": "windows-msvc-debug",
      "configurePreset": "windows-msvc-debug",
      "output": {
        "outputOnFailure": true
      }
    }
  ]
}
```

- [ ] **Step 4: Configure the empty CMake project**

Run from a Visual Studio developer shell rooted at `D:\VS2026`:

```powershell
cmake --preset windows-msvc-debug
```

Expected: CMake configures successfully and writes files under `out/build/windows-msvc-debug`.

- [ ] **Step 5: Commit the CMake workspace**

Run:

```powershell
git add CMakeLists.txt CMakePresets.json cmake/AntCompilerOptions.cmake
git commit -m "build: add initial CMake workspace"
```

Expected: Git creates a commit containing the root CMake workspace.

## Task 3: Core Module With Version Test

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/Core/CMakeLists.txt`
- Create: `engine/Runtime/Core/include/Ant/Core/Version.h`
- Create: `engine/Runtime/Core/src/Version.cpp`
- Create: `tests/CMakeLists.txt`
- Create: `tests/TestSupport/TestMacros.h`
- Create: `tests/Core/VersionTests.cpp`

- [ ] **Step 1: Modify root `CMakeLists.txt` to include Core and tests**

```cmake
cmake_minimum_required(VERSION 3.26)

project(AntEngine
  VERSION 0.1.0
  DESCRIPTION "A personal C++20 game engine"
  LANGUAGES CXX
)

option(ANT_BUILD_TESTS "Build AntEngine tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AntCompilerOptions)

add_subdirectory(engine/Runtime/Core)

if(ANT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
```

- [ ] **Step 2: Create `tests/TestSupport/TestMacros.h`**

```cpp
#pragma once

#include <cmath>
#include <iostream>

#define ANT_TEST_EXPECT_TRUE(condition)                                                            \
    do                                                                                             \
    {                                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            std::cerr << "Expectation failed: " #condition << " at " << __FILE__ << ":"           \
                      << __LINE__ << '\n';                                                         \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

#define ANT_TEST_EXPECT_EQ(actual, expected)                                                       \
    do                                                                                             \
    {                                                                                              \
        const auto actualValue = (actual);                                                         \
        const auto expectedValue = (expected);                                                     \
        if (!(actualValue == expectedValue))                                                       \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " == " #expected << " at " << __FILE__    \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << actualValue << '\n';                                      \
            std::cerr << "  expected: " << expectedValue << '\n';                                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

#define ANT_TEST_EXPECT_NEAR(actual, expected, tolerance)                                          \
    do                                                                                             \
    {                                                                                              \
        const auto actualValue = static_cast<double>(actual);                                      \
        const auto expectedValue = static_cast<double>(expected);                                  \
        const auto toleranceValue = static_cast<double>(tolerance);                                \
        if (std::fabs(actualValue - expectedValue) > toleranceValue)                               \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " near " #expected << " at " << __FILE__  \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << actualValue << '\n';                                      \
            std::cerr << "  expected: " << expectedValue << '\n';                                  \
            std::cerr << "  tolerance: " << toleranceValue << '\n';                               \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
```

- [ ] **Step 3: Create the failing Core test in `tests/Core/VersionTests.cpp`**

```cpp
#include <Ant/Core/Version.h>

#include "TestSupport/TestMacros.h"

#include <string_view>

int main()
{
    ANT_TEST_EXPECT_EQ(Ant::Core::GetEngineName(), std::string_view("AntEngine"));
    ANT_TEST_EXPECT_EQ(Ant::Core::GetEngineVersion(), std::string_view("0.1.0"));
    return 0;
}
```

- [ ] **Step 4: Create `tests/CMakeLists.txt`**

```cmake
add_executable(AntCoreTests
  Core/VersionTests.cpp
)

target_include_directories(AntCoreTests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

ant_configure_target(AntCoreTests)

add_test(NAME AntCoreTests COMMAND AntCoreTests)
```

- [ ] **Step 5: Create `engine/Runtime/Core/CMakeLists.txt`**

```cmake
add_library(AntCore STATIC
  src/Version.cpp
)

add_library(Ant::Core ALIAS AntCore)

target_include_directories(AntCore PUBLIC
  include
)

ant_configure_target(AntCore)
```

- [ ] **Step 6: Create `engine/Runtime/Core/include/Ant/Core/Version.h`**

```cpp
#pragma once

#include <string_view>

namespace Ant::Core
{
    std::string_view GetEngineName() noexcept;
    std::string_view GetEngineVersion() noexcept;
}
```

- [ ] **Step 7: Create the intentionally failing Core implementation in `engine/Runtime/Core/src/Version.cpp`**

```cpp
#include <Ant/Core/Version.h>

namespace Ant::Core
{
    std::string_view GetEngineName() noexcept
    {
        return "AntEngine";
    }

    std::string_view GetEngineVersion() noexcept
    {
        return "0.0.0";
    }
}
```

- [ ] **Step 8: Run the Core test and verify it fails**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Expected: `AntCoreTests` fails because `GetEngineVersion()` returns `0.0.0` instead of `0.1.0`.

- [ ] **Step 9: Fix `engine/Runtime/Core/src/Version.cpp`**

```cpp
#include <Ant/Core/Version.h>

namespace Ant::Core
{
    std::string_view GetEngineName() noexcept
    {
        return "AntEngine";
    }

    std::string_view GetEngineVersion() noexcept
    {
        return "0.1.0";
    }
}
```

- [ ] **Step 10: Run the Core test and verify it passes**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Expected: `AntCoreTests` passes.

- [ ] **Step 11: Commit Core**

Run:

```powershell
git add CMakeLists.txt engine/Runtime/Core tests
git commit -m "feat: add Core module skeleton"
```

Expected: Git creates a commit containing Core and its first test.

## Task 4: Math Module With Full-Name Vector Types

**Files:**

- Modify: `CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Create: `engine/Runtime/Math/CMakeLists.txt`
- Create: `engine/Runtime/Math/include/Ant/Math/Vector.h`
- Create: `engine/Runtime/Math/src/Vector.cpp`
- Create: `tests/Math/VectorTests.cpp`

- [ ] **Step 1: Modify root `CMakeLists.txt` to include Math**

```cmake
cmake_minimum_required(VERSION 3.26)

project(AntEngine
  VERSION 0.1.0
  DESCRIPTION "A personal C++20 game engine"
  LANGUAGES CXX
)

option(ANT_BUILD_TESTS "Build AntEngine tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AntCompilerOptions)

add_subdirectory(engine/Runtime/Core)
add_subdirectory(engine/Runtime/Math)

if(ANT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
```

- [ ] **Step 2: Modify `tests/CMakeLists.txt` to include Math tests**

```cmake
add_executable(AntCoreTests
  Core/VersionTests.cpp
)

target_include_directories(AntCoreTests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

ant_configure_target(AntCoreTests)

add_test(NAME AntCoreTests COMMAND AntCoreTests)

add_executable(AntMathTests
  Math/VectorTests.cpp
)

target_include_directories(AntMathTests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(AntMathTests PRIVATE
  Ant::Math
)

ant_configure_target(AntMathTests)

add_test(NAME AntMathTests COMMAND AntMathTests)
```

- [ ] **Step 3: Create `tests/Math/VectorTests.cpp`**

```cpp
#include <Ant/Math/Vector.h>

#include "TestSupport/TestMacros.h"

int main()
{
    const Ant::Math::Vector2 a2(1.0f, 2.0f);
    const Ant::Math::Vector2 b2(3.0f, 4.0f);
    const Ant::Math::Vector2 sum2 = a2 + b2;
    ANT_TEST_EXPECT_NEAR(sum2.X(), 4.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum2.Y(), 6.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a2.Dot(b2), 11.0f, 0.0001f);

    const Ant::Math::Vector3 a3(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 b3(4.0f, 5.0f, 6.0f);
    const Ant::Math::Vector3 sum3 = a3 + b3;
    ANT_TEST_EXPECT_NEAR(sum3.X(), 5.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum3.Y(), 7.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum3.Z(), 9.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a3.Dot(b3), 32.0f, 0.0001f);

    const Ant::Math::Vector4 a4(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::Vector4 b4(5.0f, 6.0f, 7.0f, 8.0f);
    const Ant::Math::Vector4 sum4 = a4 + b4;
    ANT_TEST_EXPECT_NEAR(sum4.X(), 6.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.Y(), 8.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.Z(), 10.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(sum4.W(), 12.0f, 0.0001f);
    ANT_TEST_EXPECT_NEAR(a4.Dot(b4), 70.0f, 0.0001f);

    return 0;
}
```

- [ ] **Step 4: Create `engine/Runtime/Math/CMakeLists.txt`**

```cmake
add_library(AntMath STATIC
  src/Vector.cpp
)

add_library(Ant::Math ALIAS AntMath)

target_include_directories(AntMath PUBLIC
  include
)

target_link_libraries(AntMath PUBLIC
  Ant::Core
)

ant_configure_target(AntMath)
```

- [ ] **Step 5: Create intentionally failing `engine/Runtime/Math/include/Ant/Math/Vector.h`**

```cpp
#pragma once

namespace Ant::Math
{
    class Vector2
    {
    public:
        constexpr Vector2() noexcept = default;
        constexpr Vector2(float x, float y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }

        constexpr Vector2 operator+(const Vector2& other) const noexcept
        {
            return Vector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr float Dot(const Vector2& other) const noexcept
        {
            return 0.0f;
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
    };

    class Vector3
    {
    public:
        constexpr Vector3() noexcept = default;
        constexpr Vector3(float x, float y, float z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }

        constexpr Vector3 operator+(const Vector3& other) const noexcept
        {
            return Vector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr float Dot(const Vector3& other) const noexcept
        {
            return 0.0f;
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
    };

    class Vector4
    {
    public:
        constexpr Vector4() noexcept = default;
        constexpr Vector4(float x, float y, float z, float w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }
        constexpr float W() const noexcept { return m_W; }

        constexpr Vector4 operator+(const Vector4& other) const noexcept
        {
            return Vector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr float Dot(const Vector4& other) const noexcept
        {
            return 0.0f;
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
        float m_W = 0.0f;
    };
}
```

- [ ] **Step 6: Create `engine/Runtime/Math/src/Vector.cpp`**

```cpp
#include <Ant/Math/Vector.h>
```

- [ ] **Step 7: Run the Math test and verify it fails**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Expected: `AntMathTests` fails because every `Dot()` function returns `0.0f`.

- [ ] **Step 8: Fix `engine/Runtime/Math/include/Ant/Math/Vector.h`**

```cpp
#pragma once

namespace Ant::Math
{
    class Vector2
    {
    public:
        constexpr Vector2() noexcept = default;
        constexpr Vector2(float x, float y) noexcept
            : m_X(x)
            , m_Y(y)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }

        constexpr Vector2 operator+(const Vector2& other) const noexcept
        {
            return Vector2(m_X + other.m_X, m_Y + other.m_Y);
        }

        constexpr float Dot(const Vector2& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
    };

    class Vector3
    {
    public:
        constexpr Vector3() noexcept = default;
        constexpr Vector3(float x, float y, float z) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }

        constexpr Vector3 operator+(const Vector3& other) const noexcept
        {
            return Vector3(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z);
        }

        constexpr float Dot(const Vector3& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
    };

    class Vector4
    {
    public:
        constexpr Vector4() noexcept = default;
        constexpr Vector4(float x, float y, float z, float w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }
        constexpr float W() const noexcept { return m_W; }

        constexpr Vector4 operator+(const Vector4& other) const noexcept
        {
            return Vector4(m_X + other.m_X, m_Y + other.m_Y, m_Z + other.m_Z, m_W + other.m_W);
        }

        constexpr float Dot(const Vector4& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
        float m_W = 0.0f;
    };
}
```

- [ ] **Step 9: Run all tests and verify they pass**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Expected: `AntCoreTests` and `AntMathTests` pass.

- [ ] **Step 10: Commit Math**

Run:

```powershell
git add CMakeLists.txt engine/Runtime/Math tests/CMakeLists.txt tests/Math/VectorTests.cpp
git commit -m "feat: add Math vector types"
```

Expected: Git creates a commit containing Math and its tests.

## Task 5: Sandbox Executable

**Files:**

- Modify: `CMakeLists.txt`
- Create: `programs/Sandbox/CMakeLists.txt`
- Create: `programs/Sandbox/src/Main.cpp`

- [ ] **Step 1: Modify root `CMakeLists.txt` to include Sandbox**

```cmake
cmake_minimum_required(VERSION 3.26)

project(AntEngine
  VERSION 0.1.0
  DESCRIPTION "A personal C++20 game engine"
  LANGUAGES CXX
)

option(ANT_BUILD_TESTS "Build AntEngine tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AntCompilerOptions)

add_subdirectory(engine/Runtime/Core)
add_subdirectory(engine/Runtime/Math)
add_subdirectory(programs/Sandbox)

if(ANT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
```

- [ ] **Step 2: Create `programs/Sandbox/CMakeLists.txt`**

```cmake
add_executable(AntSandbox
  src/Main.cpp
)

target_link_libraries(AntSandbox PRIVATE
  Ant::Core
  Ant::Math
)

ant_configure_target(AntSandbox)
```

- [ ] **Step 3: Create `programs/Sandbox/src/Main.cpp`**

```cpp
#include <Ant/Core/Version.h>
#include <Ant/Math/Vector.h>

#include <iostream>

int main()
{
    const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

    std::cout << Ant::Core::GetEngineName() << " " << Ant::Core::GetEngineVersion() << '\n';
    std::cout << "Vector3 dot: " << left.Dot(right) << '\n';

    return 0;
}
```

- [ ] **Step 4: Build Sandbox**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
```

Expected: the build creates `AntSandbox.exe` under `out/build/windows-msvc-debug/programs/Sandbox`.

- [ ] **Step 5: Run Sandbox**

Run:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe
```

Expected output:

```text
AntEngine 0.1.0
Vector3 dot: 32
```

- [ ] **Step 6: Commit Sandbox**

Run:

```powershell
git add CMakeLists.txt programs/Sandbox
git commit -m "feat: add Sandbox executable"
```

Expected: Git creates a commit containing the Sandbox executable.

## Task 6: Initial Build And Architecture Docs

**Files:**

- Create: `docs/build.md`
- Create: `docs/architecture/module-map.md`
- Create: `docs/architecture/coding-style.md`

- [ ] **Step 1: Create `docs/build.md`**

````markdown
# Build Guide

AntEngine uses CMake and C++20.

## Windows MSVC Debug

Open a PowerShell session and enter the Visual Studio developer shell from
`D:\VS2026`:

```powershell
& 'D:\VS2026\Common7\Tools\Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64
```

Configure, build, and test:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Run Sandbox:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe
```

Expected Sandbox output:

```text
AntEngine 0.1.0
Vector3 dot: 32
```

## Build Output

CMake writes generated files to:

```text
out/build/windows-msvc-debug
```

The generated output directory is intentionally ignored by Git.
````

- [ ] **Step 2: Create `docs/architecture/module-map.md`**

```markdown
# Module Map

Milestone 0 creates the first Runtime modules and the first executable program.

## Runtime

### Core

Path: `engine/Runtime/Core`

Responsibilities:

- engine name and version
- base runtime utilities as they are introduced
- no dependency on Math, rendering, scene, editor, or game modules

### Math

Path: `engine/Runtime/Math`

Responsibilities:

- full-name math types such as `Vector2`, `Vector3`, and `Vector4`
- small tested math operations
- no dependency on rendering, scene, editor, or game modules

## Programs

### Sandbox

Path: `programs/Sandbox`

Responsibilities:

- first executable smoke test
- proves Core and Math can be linked into a program
- becomes the early runtime playground before the editor exists

## Tests

Path: `tests`

Responsibilities:

- CTest-driven checks
- focused tests per Runtime module
- no dependency on Sandbox
```

- [ ] **Step 3: Create `docs/architecture/coding-style.md`**

````markdown
# Coding Style

This document records the naming rules used by Milestone 0.

## Namespaces

Use the root namespace `Ant`.

Module namespaces use full names:

- `Ant::Core`
- `Ant::Math`

## Types

Types use `PascalCase`.

Examples:

- `Vector2`
- `Vector3`
- `Vector4`

## Functions

Functions and methods use `PascalCase`.

Examples:

- `GetEngineName`
- `GetEngineVersion`
- `Dot`

## Variables

- local variables: `camelCase`
- member variables: `m_` prefix
- static variables: `s_` prefix
- global variables: `g_` prefix
- constants: no prefix

Example:

```cpp
class Example
{
public:
    float GetValue() const noexcept { return m_Value; }

private:
    float m_Value = 0.0f;
};
```

## Files

File names match the primary concept in the file.

Examples:

- `Version.h`
- `Vector.h`
- `Main.cpp`
````

- [ ] **Step 4: Verify documentation files exist**

Run:

```powershell
Get-ChildItem docs\build.md, docs\architecture\module-map.md, docs\architecture\coding-style.md
```

Expected: PowerShell lists all three documentation files without an error.

- [ ] **Step 5: Commit docs**

Run:

```powershell
git add docs/build.md docs/architecture/module-map.md docs/architecture/coding-style.md
git commit -m "docs: add build and architecture notes"
```

Expected: Git creates a commit containing the new docs.

## Task 6.5: Visual Studio 2026 Solution Generation

**Files:**

- Modify: `CMakePresets.json`
- Modify: `.gitignore`
- Modify: `README.md`
- Modify: `docs/build.md`
- Create: `GenerateVS2026Solution.cmd`

- [ ] **Step 1: Verify the new preset is absent before adding it**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
```

Expected: CMake reports that `windows-vs2026` does not exist.

- [ ] **Step 2: Add Visual Studio 2026 presets to `CMakePresets.json`**

Add a configure preset:

```json
{
  "name": "windows-vs2026",
  "displayName": "Windows Visual Studio 2026",
  "description": "Generate AntEngine.slnx for Visual Studio 2026.",
  "generator": "Visual Studio 18 2026",
  "architecture": "x64",
  "binaryDir": "${sourceDir}/out/build/${presetName}",
  "cacheVariables": {
    "ANT_BUILD_TESTS": "ON"
  }
}
```

Add a build preset:

```json
{
  "name": "windows-vs2026-debug",
  "configurePreset": "windows-vs2026",
  "configuration": "Debug"
}
```

Add a test preset:

```json
{
  "name": "windows-vs2026-debug",
  "configurePreset": "windows-vs2026",
  "configuration": "Debug",
  "output": {
    "outputOnFailure": true
  }
}
```

- [ ] **Step 3: Ignore generated VS2026 solution files**

Add `*.slnx` under the Visual Studio section in `.gitignore`, next to
`*.sln`, so generated VS2026 solution files stay out of source control.

- [ ] **Step 4: Add root double-click script**

Create `GenerateVS2026Solution.cmd`:

```bat
@echo off
setlocal

set "ROOT_DIR=%~dp0"
set "LOCAL_CMAKE=G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe"

if exist "%LOCAL_CMAKE%" (
    set "CMAKE_EXE=%LOCAL_CMAKE%"
) else (
    where cmake >nul 2>nul
    if errorlevel 1 (
        echo [AntEngine] CMake 4.2 or newer is required to generate a Visual Studio 2026 solution.
        echo [AntEngine] Install CMake or add cmake.exe to PATH, then run this script again.
        echo.
        pause
        exit /b 1
    )

    set "CMAKE_EXE=cmake"
)

"%CMAKE_EXE%" --help | findstr /C:"Visual Studio 18 2026" >nul
if errorlevel 1 (
    echo [AntEngine] CMake with Visual Studio 2026 generator support is required.
    echo [AntEngine] Install CMake 4.2 or newer, or use G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe.
    echo.
    pause
    exit /b 1
)

echo [AntEngine] Generating Visual Studio 2026 solution...
echo [AntEngine] Project root: %ROOT_DIR%
echo.

pushd "%ROOT_DIR%"
"%CMAKE_EXE%" --preset windows-vs2026
if errorlevel 1 (
    echo.
    echo [AntEngine] Failed to generate Visual Studio 2026 solution.
    echo.
    popd
    pause
    exit /b 1
)
popd

echo.
echo [AntEngine] Solution generated:
echo   %ROOT_DIR%out\build\windows-vs2026\AntEngine.slnx
echo.
echo [AntEngine] Open the solution in Visual Studio 2026, or build from a terminal with:
echo   "%CMAKE_EXE%" --build --preset windows-vs2026-debug
echo.
pause
```

- [ ] **Step 5: Update build docs**

Document both workflows:

```text
GenerateVS2026Solution.cmd
out/build/windows-vs2026/AntEngine.slnx
cmake --preset windows-vs2026
cmake --build --preset windows-vs2026-debug
ctest --preset windows-vs2026-debug
```

Expected: README and `docs/build.md` explain that CMake remains the source of
truth and `.slnx` files are generated outputs.

- [ ] **Step 6: Verify Visual Studio solution generation**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
```

Expected: CMake generates `out/build/windows-vs2026/AntEngine.slnx`.

- [ ] **Step 7: Build and test the Visual Studio solution preset**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: build succeeds and CTest reports all tests passing.

- [ ] **Step 8: Commit Visual Studio solution workflow**

Run:

```powershell
git add .gitignore CMakePresets.json GenerateVS2026Solution.cmd README.md docs/build.md docs/superpowers/plans/2026-05-13-milestone-0-repository-build-skeleton.md
git commit -m "build: add Visual Studio solution workflow"
```

Expected: Git creates a commit containing the VS2026 solution workflow.

## Task 6.6: Visual Studio Physical Folder Organization

**Files:**

- Modify: `CMakeLists.txt`
- Modify: `cmake/AntCompilerOptions.cmake`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Modify: `README.md`
- Modify: `docs/build.md`
- Modify: `docs/superpowers/plans/2026-05-13-milestone-0-repository-build-skeleton.md`

- [ ] **Step 1: Enable Visual Studio folders in root CMake**

Add:

```cmake
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
```

Expected: Visual Studio generators can place targets under solution folders.

- [ ] **Step 2: Set Sandbox as the startup project**

After `add_subdirectory(programs/Sandbox)`, add:

```cmake
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT AntSandbox)
```

Expected: opening the generated VS2026 solution uses `AntSandbox` as the startup
project.

- [ ] **Step 3: Add physical-folder source grouping helper**

Add a helper in `cmake/AntCompilerOptions.cmake` that:

- sets each target's `FOLDER` property from its physical directory relative to
  the repository root
- calls `source_group(TREE "${PROJECT_SOURCE_DIR}" FILES ...)`
- skips generator-expression sources
- keeps generated Visual Studio filters aligned with the repository layout

Expected: generated Visual Studio filters mirror physical source directories,
not custom logical categories.

- [ ] **Step 4: List headers in targets**

Add public headers to the relevant targets:

```cmake
add_library(AntCore STATIC
  include/Ant/Core/Version.h
  src/Version.cpp
)

add_library(AntMath STATIC
  include/Ant/Math/Vector.h
  src/Vector.cpp
)
```

Add `tests/TestSupport/TestMacros.h` to test executable sources so the support
header appears in Visual Studio.

Expected: headers are visible in the generated Visual Studio projects.

- [ ] **Step 5: Update docs**

Document that the generated VS2026 solution follows the repository's physical
folder layout and uses `AntSandbox` as the startup project.

- [ ] **Step 6: Regenerate VS2026 solution**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --fresh --preset windows-vs2026
```

Expected: `out/build/windows-vs2026/AntEngine.slnx` is generated.

- [ ] **Step 7: Verify generated Visual Studio metadata**

Inspect generated project files:

```powershell
Select-String -Path out\build\windows-vs2026\AntEngine.slnx -Pattern 'AntSandbox'
Select-String -Path out\build\windows-vs2026\engine\Runtime\Core\AntCore.vcxproj.filters -Pattern 'engine\\Runtime\\Core\\include\\Ant\\Core'
Select-String -Path out\build\windows-vs2026\programs\Sandbox\AntSandbox.vcxproj.filters -Pattern 'programs\\Sandbox\\src'
```

Expected: the solution references `AntSandbox`, and generated filters include
physical folder paths.

- [ ] **Step 8: Build and test**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: build succeeds and CTest reports all tests passing.

- [ ] **Step 9: Commit Visual Studio organization**

Run:

```powershell
git add CMakeLists.txt cmake/AntCompilerOptions.cmake engine/Runtime/Core/CMakeLists.txt engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt README.md docs/build.md docs/superpowers/plans/2026-05-13-milestone-0-repository-build-skeleton.md
git commit -m "build: organize Visual Studio solution"
```

Expected: Git creates a commit containing the generated-IDE organization rules.

## Task 7: Final Milestone 0 Verification

**Files:**

- Modify only files required to fix verification failures discovered in this task.

- [ ] **Step 1: Check formatting inputs**

Run:

```powershell
Get-ChildItem -Recurse -Include *.h,*.cpp,*.cmake,CMakeLists.txt
```

Expected: PowerShell lists the C++ and CMake files created in previous tasks.

- [ ] **Step 2: Configure from a clean build directory**

Run:

```powershell
cmake --preset windows-msvc-debug
```

Expected: CMake reports configuration and generation complete.

- [ ] **Step 3: Build the full workspace**

Run:

```powershell
cmake --build --preset windows-msvc-debug
```

Expected: `AntCore`, `AntMath`, `AntCoreTests`, `AntMathTests`, and `AntSandbox` build successfully.

- [ ] **Step 4: Run tests**

Run:

```powershell
ctest --preset windows-msvc-debug
```

Expected output includes:

```text
100% tests passed
```

- [ ] **Step 5: Run Sandbox**

Run:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe
```

Expected output:

```text
AntEngine 0.1.0
Vector3 dot: 32
```

- [ ] **Step 6: Check Git status**

Run:

```powershell
git status --short
```

Expected: no modified or untracked source files remain, except build output under ignored directories.

- [ ] **Step 7: Tag the milestone if the user wants a local tag**

Run only after the user approves tagging:

```powershell
git tag milestone-0
```

Expected: Git creates the local tag `milestone-0`.

## Completion Criteria

Milestone 0 is complete when:

- `cmake --preset windows-msvc-debug` succeeds.
- `cmake --build --preset windows-msvc-debug` succeeds.
- `ctest --preset windows-msvc-debug` reports all tests passing.
- `cmake --preset windows-vs2026` generates `out/build/windows-vs2026/AntEngine.slnx`.
- `cmake --build --preset windows-vs2026-debug` succeeds.
- `ctest --preset windows-vs2026-debug` reports all tests passing.
- `GenerateVS2026Solution.cmd` exists at the repository root for double-click solution generation.
- The generated VS2026 solution follows physical repository folders and starts from `AntSandbox`.
- `AntSandbox.exe` prints the expected engine version and vector dot product.
- Git history contains small commits for metadata, build, Core, Math, Sandbox, and docs.
- The repository keeps generated build output ignored.
