# Milestone 1 App, Log, And Tests Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add the first UE-like runtime foundation after Milestone 0: Catch2 tests, assertions, logging categories, time utilities, a Windows application/window layer, normalized input events, and a Sandbox main loop.

**Architecture:** Keep AntEngine small, but copy Unreal Engine's shape where it buys long-term clarity. `Core` gains UE-inspired `Debug`, `LogCategory`, `ANT_LOG`, `PlatformTime`, `TimeSpan`, and `App`. A new `Application` runtime module mirrors UE's `ApplicationCore` boundaries with generic application/window/message-handler interfaces and private Win32 implementations; `Sandbox` drives everything through `EngineLoop`.

**Tech Stack:** C++20, CMake, CTest, Catch2 v3.4.0 amalgamated sources from the local UE 5.7 third-party tree, Win32, Windows/MSVC through the `D:\VS2026` developer shell.

---

## Implementation Notes

- Final code follows the current naming rules from `docs/architecture/coding-style.md`: public structs and class members use `m_`, and boolean members may keep the `b` marker as in `m_bInitialized`.
- Log category names intentionally use UE-style `LogCore`, `LogWindow`, `LogEngineLoop`, and `LogSandbox` names through `ANT_DEFINE_LOG_CATEGORY*` macros.
- In Codex Desktop, the default Ninja preset can report `ninja: error: failed recompaction: Permission denied` when another process or the sandbox holds the build database. Use the explicit CMake at `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe`, a fresh build directory, and an escalated build command instead of retrying the locked build directory.

## Source Material

Use these AntEngine documents as the source of truth:

- `docs/superpowers/specs/2026-05-13-antengine-architecture-design.md`
- `docs/superpowers/plans/2026-05-13-milestone-0-repository-build-skeleton.md`
- `docs/architecture/module-map.md`
- `docs/architecture/coding-style.md`

Use these UE 5.7 files as style references, not as source to copy:

- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\Misc\AssertionMacros.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\Logging\LogVerbosity.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\Logging\LogCategory.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\Logging\LogMacros.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\Misc\App.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Core\Public\HAL\PlatformTime.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericApplication.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericApplicationMessageHandler.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericWindow.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Public\GenericPlatform\GenericWindowDefinition.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Public\Windows\WindowsApplication.h`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\ApplicationCore\Private\Windows\WindowsApplication.cpp`
- `D:\Epic\ue5\UE_5.7\Engine\Source\Runtime\Launch\Public\LaunchEngineLoop.h`

Milestone 1 intentionally does not add UObject, reflection, delegates, Slate, raw input devices, IME, drag/drop, accessibility, renderer/RHI ownership, file logging, async log routing, or editor sinks.

## File Structure

Create or modify these files:

```text
G:\AntEngine
  CMakeLists.txt
  README.md
  docs/
    architecture/
      coding-style.md
      module-map.md
    build.md
    superpowers/
      plans/
        2026-05-14-milestone-1-app-log-tests.md
  engine/
    Runtime/
      Application/
        CMakeLists.txt
        include/
          Ant/
            Application/
              Application.h
              ApplicationMessageHandler.h
              EngineLoop.h
              InputEvent.h
              Window.h
              WindowDesc.h
        src/
          Application.cpp
          EngineLoop.cpp
          Windows/
            WindowsApplication.cpp
            WindowsApplication.h
            WindowsWindow.cpp
            WindowsWindow.h
      Core/
        CMakeLists.txt
        include/
          Ant/
            Core/
              App.h
              Assert.h
              Log.h
              LogCategory.h
              LogSink.h
              LogVerbosity.h
              Time.h
        src/
          App.cpp
          Assert.cpp
          Log.cpp
          Time.cpp
  programs/
    Sandbox/
      CMakeLists.txt
      src/
        Main.cpp
  tests/
    CMakeLists.txt
    Application/
      EngineLoopTests.cpp
      InputEventTests.cpp
    Core/
      AssertTests.cpp
      LogTests.cpp
      TimeTests.cpp
    TestSupport/
      CatchMain.cpp
      TestMacros.h
  third_party/
    Catch2/
      v3.4.0/
        CMakeLists.txt
        extras/
          catch_amalgamated.cpp
          catch_amalgamated.hpp
    README.md
```

## Task 1: Catch2 Test Foundation

**Files:**

- Create: `third_party/Catch2/v3.4.0/CMakeLists.txt`
- Copy: `third_party/Catch2/v3.4.0/extras/catch_amalgamated.hpp`
- Copy: `third_party/Catch2/v3.4.0/extras/catch_amalgamated.cpp`
- Create: `tests/TestSupport/CatchMain.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `third_party/README.md`

- [ ] **Step 1: Copy Catch2 amalgamated sources from the local UE checkout**

Run:

```powershell
New-Item -ItemType Directory -Force third_party\Catch2\v3.4.0\extras
Copy-Item -LiteralPath 'D:\Epic\ue5\UE_5.7\Engine\Source\ThirdParty\Catch2\v3.4.0\extras\catch_amalgamated.hpp' -Destination 'third_party\Catch2\v3.4.0\extras\catch_amalgamated.hpp'
Copy-Item -LiteralPath 'D:\Epic\ue5\UE_5.7\Engine\Source\ThirdParty\Catch2\v3.4.0\extras\catch_amalgamated.cpp' -Destination 'third_party\Catch2\v3.4.0\extras\catch_amalgamated.cpp'
```

Expected: both files exist under `third_party/Catch2/v3.4.0/extras`.

- [ ] **Step 2: Create `third_party/Catch2/v3.4.0/CMakeLists.txt`**

```cmake
add_library(AntCatch2 STATIC
  extras/catch_amalgamated.cpp
  extras/catch_amalgamated.hpp
)

add_library(Ant::Catch2 ALIAS AntCatch2)

target_include_directories(AntCatch2 PUBLIC
  extras
)

ant_configure_target(AntCatch2)
```

- [ ] **Step 3: Create `tests/TestSupport/CatchMain.cpp`**

```cpp
#define CATCH_CONFIG_MAIN
#include <catch_amalgamated.hpp>
```

- [ ] **Step 4: Replace `tests/CMakeLists.txt` with Catch2-driven targets**

```cmake
function(ant_add_test_executable target_name)
  add_executable(${target_name}
    ${ARGN}
    TestSupport/CatchMain.cpp
  )

  target_include_directories(${target_name} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
  )

  target_link_libraries(${target_name} PRIVATE
    Ant::Catch2
  )

  ant_configure_target(${target_name})
  add_test(NAME ${target_name} COMMAND ${target_name})
endfunction()

ant_add_test_executable(AntCoreTests
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

ant_add_test_executable(AntMathTests
  Math/VectorTests.cpp
  TestSupport/TestMacros.h
)

target_link_libraries(AntMathTests PRIVATE
  Ant::Math
)
```

- [ ] **Step 5: Convert `tests/Core/VersionTests.cpp` to Catch2**

```cpp
#include <Ant/Core/Version.h>

#include <catch_amalgamated.hpp>
#include <string_view>

TEST_CASE("Core version reports engine identity", "[Core][Version]")
{
    CHECK(Ant::Core::GetEngineName() == std::string_view("AntEngine"));
    CHECK(Ant::Core::GetEngineVersion() == std::string_view("0.1.0"));
}
```

- [ ] **Step 6: Convert `tests/Math/VectorTests.cpp` to Catch2**

```cpp
#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Vector2 supports addition and dot product", "[Math][Vector2]")
{
    const Ant::Math::Vector2 a(1.0f, 2.0f);
    const Ant::Math::Vector2 b(3.0f, 4.0f);

    const Ant::Math::Vector2 sum = a + b;

    CHECK(sum.X() == Catch::Approx(4.0f));
    CHECK(sum.Y() == Catch::Approx(6.0f));
    CHECK(a.Dot(b) == Catch::Approx(11.0f));
}

TEST_CASE("Vector3 supports addition and dot product", "[Math][Vector3]")
{
    const Ant::Math::Vector3 a(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 b(4.0f, 5.0f, 6.0f);

    const Ant::Math::Vector3 sum = a + b;

    CHECK(sum.X() == Catch::Approx(5.0f));
    CHECK(sum.Y() == Catch::Approx(7.0f));
    CHECK(sum.Z() == Catch::Approx(9.0f));
    CHECK(a.Dot(b) == Catch::Approx(32.0f));
}

TEST_CASE("Vector4 supports addition and dot product", "[Math][Vector4]")
{
    const Ant::Math::Vector4 a(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::Vector4 b(5.0f, 6.0f, 7.0f, 8.0f);

    const Ant::Math::Vector4 sum = a + b;

    CHECK(sum.X() == Catch::Approx(6.0f));
    CHECK(sum.Y() == Catch::Approx(8.0f));
    CHECK(sum.Z() == Catch::Approx(10.0f));
    CHECK(sum.W() == Catch::Approx(12.0f));
    CHECK(a.Dot(b) == Catch::Approx(70.0f));
}
```

- [ ] **Step 7: Add Catch2 to the root build**

Modify the root `CMakeLists.txt` so Catch2 is available before tests:

```cmake
if(ANT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(third_party/Catch2/v3.4.0)
endif()
```

Keep this block before `add_subdirectory(tests)`.

- [ ] **Step 8: Update `third_party/README.md`**

```markdown
# Third Party Dependencies

## Catch2

- dependency name: Catch2
- version: 3.4.0
- license: Boost Software License 1.0
- source URL: https://github.com/catchorg/Catch2
- integration method: vendored amalgamated source copied from the local UE 5.7 third-party tree
- modules that depend on it: tests only

Catch2 is built as `Ant::Catch2` and linked only by test executables.
```

- [ ] **Step 9: Build and run existing tests**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug
```

Expected: `AntCoreTests` and `AntMathTests` pass through Catch2.

- [ ] **Step 10: Commit Catch2 integration**

```powershell
git add CMakeLists.txt tests third_party
git commit -m "test: add Catch2 test foundation"
```

Expected: Git creates a commit containing the vendored test framework and converted tests.

## Task 2: Core Assertions

**Files:**

- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `engine/Runtime/Core/include/Ant/Core/Assert.h`
- Create: `engine/Runtime/Core/src/Assert.cpp`
- Create: `tests/Core/AssertTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing assertion tests**

Create `tests/Core/AssertTests.cpp`:

```cpp
#include <Ant/Core/Assert.h>

#include <catch_amalgamated.hpp>
#include <string>

namespace
{
    struct RecordedFailure
    {
        std::string Expression;
        std::string File;
        int Line = 0;
        std::string Message;
    };

    RecordedFailure g_LastFailure;

    void ThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        g_LastFailure.Expression = context.Expression;
        g_LastFailure.File = context.File;
        g_LastFailure.Line = context.Line;
        g_LastFailure.Message = context.Message;
        throw Ant::Core::AssertionException(context.Message);
    }

    void CountingEnsureHandler(const Ant::Core::AssertContext& context)
    {
        g_LastFailure.Expression = context.Expression;
        g_LastFailure.File = context.File;
        g_LastFailure.Line = context.Line;
        g_LastFailure.Message = context.Message;
    }

    struct ScopedDebugHandler
    {
        ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
            Ant::Core::Debug::SetEnsureHandler(&CountingEnsureHandler);
            g_LastFailure = {};
        }

        ~ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
            Ant::Core::Debug::SetEnsureHandler(nullptr);
        }
    };
}

TEST_CASE("ANT_CHECK reports expression, file, line, and message", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    CHECK_THROWS_AS(ANT_CHECKF(1 == 2, "bad value {}", 7), Ant::Core::AssertionException);
    CHECK(g_LastFailure.Expression == std::string("1 == 2"));
    CHECK(g_LastFailure.File.find("AssertTests.cpp") != std::string::npos);
    CHECK(g_LastFailure.Line > 0);
    CHECK(g_LastFailure.Message == "bad value 7");
}

TEST_CASE("ANT_VERIFY evaluates the expression before checking it", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    int value = 0;
    const bool result = ANT_VERIFY(++value == 1);

    CHECK(result);
    CHECK(value == 1);
}

TEST_CASE("ANT_ENSURE returns false and records a recoverable failure", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    const bool result = ANT_ENSUREF(false, "recoverable {}", 42);

    CHECK_FALSE(result);
    CHECK(g_LastFailure.Expression == std::string("false"));
    CHECK(g_LastFailure.Message == "recoverable 42");
}
```

- [ ] **Step 2: Add the assertion test target input**

Modify the `AntCoreTests` source list in `tests/CMakeLists.txt`:

```cmake
ant_add_test_executable(AntCoreTests
  Core/AssertTests.cpp
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)
```

- [ ] **Step 3: Run the failing assertion tests**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: build fails because `Ant/Core/Assert.h` does not exist.

- [ ] **Step 4: Add `Assert.h`**

```cpp
#pragma once

#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace Ant::Core
{
    struct AssertContext
    {
        const char* Expression = "";
        const char* File = "";
        int Line = 0;
        std::string Message;
    };

    class AssertionException final : public std::runtime_error
    {
    public:
        explicit AssertionException(const std::string& message)
            : std::runtime_error(message)
        {
        }
    };

    class Debug
    {
    public:
        using AssertHandler = void (*)(const AssertContext& context);

        static void SetAssertHandler(AssertHandler handler) noexcept;
        static void SetEnsureHandler(AssertHandler handler) noexcept;

        [[noreturn]] static void CheckFailed(
            const char* expression,
            const char* file,
            int line,
            std::string message);

        static bool EnsureFailed(
            const char* expression,
            const char* file,
            int line,
            std::string message);

    private:
        static AssertHandler GetAssertHandler() noexcept;
        static AssertHandler GetEnsureHandler() noexcept;
    };

    inline std::string FormatMessage(std::string_view message)
    {
        return std::string(message);
    }

    template <typename... TArgs>
    std::string FormatMessage(std::format_string<TArgs...> format, TArgs&&... args)
    {
        return std::format(format, std::forward<TArgs>(args)...);
    }
}

#define ANT_CHECKF(expression, format, ...)                                                        \
    do                                                                                             \
    {                                                                                              \
        if (!(expression))                                                                         \
        {                                                                                          \
            ::Ant::Core::Debug::CheckFailed(                                                      \
                #expression,                                                                       \
                __FILE__,                                                                          \
                __LINE__,                                                                          \
                ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__));                    \
        }                                                                                          \
    } while (false)

#define ANT_CHECK(expression) ANT_CHECKF(expression, "")

#define ANT_VERIFYF(expression, format, ...)                                                       \
    ((expression) ? true                                                                           \
                  : (::Ant::Core::Debug::CheckFailed(                                             \
                         #expression,                                                             \
                         __FILE__,                                                                \
                         __LINE__,                                                                \
                         ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__)),           \
                     false))

#define ANT_VERIFY(expression) ANT_VERIFYF(expression, "")

#define ANT_ENSUREF(expression, format, ...)                                                       \
    ((expression) ? true                                                                           \
                  : ::Ant::Core::Debug::EnsureFailed(                                             \
                        #expression,                                                              \
                        __FILE__,                                                                 \
                        __LINE__,                                                                 \
                        ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__)))

#define ANT_ENSURE(expression) ANT_ENSUREF(expression, "")
```

- [ ] **Step 5: Add `Assert.cpp`**

```cpp
#include <Ant/Core/Assert.h>

#include <cstdlib>
#include <iostream>

namespace Ant::Core
{
    namespace
    {
        Debug::AssertHandler g_AssertHandler = nullptr;
        Debug::AssertHandler g_EnsureHandler = nullptr;
    }

    void Debug::SetAssertHandler(AssertHandler handler) noexcept
    {
        g_AssertHandler = handler;
    }

    void Debug::SetEnsureHandler(AssertHandler handler) noexcept
    {
        g_EnsureHandler = handler;
    }

    [[noreturn]] void Debug::CheckFailed(
        const char* expression,
        const char* file,
        int line,
        std::string message)
    {
        const AssertContext context{expression, file, line, std::move(message)};

        if (const AssertHandler handler = GetAssertHandler())
        {
            handler(context);
        }

        std::cerr << "Fatal assertion failed: " << context.Expression << " at " << context.File
                  << ":" << context.Line << '\n';
        if (!context.Message.empty())
        {
            std::cerr << "  " << context.Message << '\n';
        }

        std::abort();
    }

    bool Debug::EnsureFailed(
        const char* expression,
        const char* file,
        int line,
        std::string message)
    {
        const AssertContext context{expression, file, line, std::move(message)};

        if (const AssertHandler handler = GetEnsureHandler())
        {
            handler(context);
        }
        else
        {
            std::cerr << "Ensure failed: " << context.Expression << " at " << context.File << ":"
                      << context.Line << '\n';
            if (!context.Message.empty())
            {
                std::cerr << "  " << context.Message << '\n';
            }
        }

        return false;
    }

    Debug::AssertHandler Debug::GetAssertHandler() noexcept
    {
        return g_AssertHandler;
    }

    Debug::AssertHandler Debug::GetEnsureHandler() noexcept
    {
        return g_EnsureHandler;
    }
}
```

- [ ] **Step 6: Add assertions to `engine/Runtime/Core/CMakeLists.txt`**

```cmake
add_library(AntCore STATIC
  include/Ant/Core/Assert.h
  include/Ant/Core/Version.h
  src/Assert.cpp
  src/Version.cpp
)
```

Leave the alias, include directories, and `ant_configure_target(AntCore)` unchanged.

- [ ] **Step 7: Verify assertion tests pass**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: `AntCoreTests` and `AntMathTests` pass.

- [ ] **Step 8: Commit assertions**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/AssertTests.cpp
git commit -m "feat: add Core assertion macros"
```

## Task 3: Core Logging Categories

**Files:**

- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `engine/Runtime/Core/include/Ant/Core/LogVerbosity.h`
- Create: `engine/Runtime/Core/include/Ant/Core/LogCategory.h`
- Create: `engine/Runtime/Core/include/Ant/Core/LogSink.h`
- Create: `engine/Runtime/Core/include/Ant/Core/Log.h`
- Create: `engine/Runtime/Core/src/Log.cpp`
- Create: `tests/Core/LogTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing log tests**

Create `tests/Core/LogTests.cpp`:

```cpp
#include <Ant/Core/Log.h>

#include <catch_amalgamated.hpp>
#include <memory>
#include <string>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogCoreTests, Log, VeryVerbose);

namespace
{
    class MemoryLogSink final : public Ant::Core::ILogSink
    {
    public:
        void Serialize(const Ant::Core::LogRecord& record) override
        {
            Records.push_back(record);
        }

        std::vector<Ant::Core::LogRecord> Records;
    };
}

TEST_CASE("ANT_LOG writes active records to registered sinks", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(sink);

    ANT_LOG(LogCoreTests, Display, "hello {}", 17);

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].Category == "LogCoreTests");
    CHECK(sink->Records[0].Verbosity == Ant::Core::LogVerbosity::Display);
    CHECK(sink->Records[0].Message == "hello 17");

    Ant::Core::Logger::Get().ResetToDefaultSinks();
}

TEST_CASE("ANT_LOG filters before formatting inactive messages", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(sink);

    int sideEffect = 0;
    LogCoreTests.SetVerbosity(Ant::Core::LogVerbosity::Warning);

    ANT_LOG(LogCoreTests, Verbose, "{}", ++sideEffect);

    CHECK(sideEffect == 0);
    CHECK(sink->Records.empty());

    LogCoreTests.SetVerbosity(Ant::Core::LogVerbosity::Log);
    Ant::Core::Logger::Get().ResetToDefaultSinks();
}

TEST_CASE("ANT_CLOG only logs when condition is true", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(sink);

    ANT_CLOG(false, LogCoreTests, Warning, "hidden");
    ANT_CLOG(true, LogCoreTests, Warning, "visible");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].Message == "visible");

    Ant::Core::Logger::Get().ResetToDefaultSinks();
}
```

- [ ] **Step 2: Add `LogTests.cpp` to `AntCoreTests`**

```cmake
ant_add_test_executable(AntCoreTests
  Core/AssertTests.cpp
  Core/LogTests.cpp
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)
```

- [ ] **Step 3: Run the failing log tests**

Run:

```powershell
cmake --build --preset windows-msvc-debug
```

Expected: build fails because logging headers do not exist.

- [ ] **Step 4: Add `LogVerbosity.h`**

```cpp
#pragma once

#include <string_view>

namespace Ant::Core
{
    enum class LogVerbosity : unsigned char
    {
        Fatal = 0,
        Error,
        Warning,
        Display,
        Log,
        Verbose,
        VeryVerbose
    };

    std::string_view ToString(LogVerbosity verbosity) noexcept;
}
```

- [ ] **Step 5: Add `LogCategory.h`**

```cpp
#pragma once

#include <Ant/Core/LogVerbosity.h>

#include <string_view>

namespace Ant::Core
{
    class LogCategory
    {
    public:
        constexpr LogCategory(
            std::string_view name,
            LogVerbosity defaultVerbosity,
            LogVerbosity compileTimeVerbosity) noexcept
            : m_Name(name)
            , m_DefaultVerbosity(defaultVerbosity)
            , m_CompileTimeVerbosity(compileTimeVerbosity)
            , m_CurrentVerbosity(defaultVerbosity)
        {
        }

        std::string_view GetName() const noexcept { return m_Name; }
        LogVerbosity GetVerbosity() const noexcept { return m_CurrentVerbosity; }
        LogVerbosity GetDefaultVerbosity() const noexcept { return m_DefaultVerbosity; }
        LogVerbosity GetCompileTimeVerbosity() const noexcept { return m_CompileTimeVerbosity; }

        void SetVerbosity(LogVerbosity verbosity) noexcept { m_CurrentVerbosity = verbosity; }

        bool IsSuppressed(LogVerbosity verbosity) const noexcept
        {
            return verbosity > m_CurrentVerbosity || verbosity > m_CompileTimeVerbosity;
        }

    private:
        std::string_view m_Name;
        LogVerbosity m_DefaultVerbosity;
        LogVerbosity m_CompileTimeVerbosity;
        LogVerbosity m_CurrentVerbosity;
    };
}

#define ANT_DECLARE_LOG_CATEGORY_EXTERN(CategoryName, DefaultVerbosity, CompileTimeVerbosity)       \
    extern ::Ant::Core::LogCategory CategoryName

#define ANT_DEFINE_LOG_CATEGORY(CategoryName, DefaultVerbosity, CompileTimeVerbosity)               \
    ::Ant::Core::LogCategory CategoryName(                                                         \
        #CategoryName,                                                                              \
        ::Ant::Core::LogVerbosity::DefaultVerbosity,                                               \
        ::Ant::Core::LogVerbosity::CompileTimeVerbosity)

#define ANT_DEFINE_LOG_CATEGORY_STATIC(CategoryName, DefaultVerbosity, CompileTimeVerbosity)        \
    static ::Ant::Core::LogCategory CategoryName(                                                  \
        #CategoryName,                                                                              \
        ::Ant::Core::LogVerbosity::DefaultVerbosity,                                               \
        ::Ant::Core::LogVerbosity::CompileTimeVerbosity)
```

- [ ] **Step 6: Add `LogSink.h`**

```cpp
#pragma once

#include <Ant/Core/LogVerbosity.h>

#include <string>

namespace Ant::Core
{
    struct LogRecord
    {
        std::string Category;
        LogVerbosity Verbosity = LogVerbosity::Log;
        std::string Message;
        const char* File = "";
        int Line = 0;
        double TimeSeconds = 0.0;
    };

    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual void Serialize(const LogRecord& record) = 0;
    };
}
```

- [ ] **Step 7: Add `Log.h`**

```cpp
#pragma once

#include <Ant/Core/Assert.h>
#include <Ant/Core/LogCategory.h>
#include <Ant/Core/LogSink.h>

#include <memory>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    ANT_DECLARE_LOG_CATEGORY_EXTERN(LogCore, Log, VeryVerbose);

    class Logger
    {
    public:
        static Logger& Get();

        void AddSink(std::shared_ptr<ILogSink> sink);
        void ClearSinks();
        void ResetToDefaultSinks();
        void Log(
            LogCategory& category,
            LogVerbosity verbosity,
            const char* file,
            int line,
            std::string message);

    private:
        Logger();

        std::mutex m_Mutex;
        std::vector<std::shared_ptr<ILogSink>> m_Sinks;
    };

    class ConsoleLogSink final : public ILogSink
    {
    public:
        void Serialize(const LogRecord& record) override;
    };
}

#define ANT_LOG(CategoryName, Verbosity, format, ...)                                              \
    do                                                                                             \
    {                                                                                              \
        if (!CategoryName.IsSuppressed(::Ant::Core::LogVerbosity::Verbosity))                     \
        {                                                                                          \
            ::Ant::Core::Logger::Get().Log(                                                       \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity,                                             \
                __FILE__,                                                                          \
                __LINE__,                                                                          \
                ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__));                    \
        }                                                                                          \
    } while (false)

#define ANT_CLOG(Condition, CategoryName, Verbosity, format, ...)                                  \
    do                                                                                             \
    {                                                                                              \
        if (Condition)                                                                             \
        {                                                                                          \
            ANT_LOG(CategoryName, Verbosity, format __VA_OPT__(, ) __VA_ARGS__);                   \
        }                                                                                          \
    } while (false)
```

- [ ] **Step 8: Add `Log.cpp`**

```cpp
#include <Ant/Core/Log.h>

#include <iostream>
#include <utility>

namespace Ant::Core
{
    ANT_DEFINE_LOG_CATEGORY(LogCore, Log, VeryVerbose);

    std::string_view ToString(LogVerbosity verbosity) noexcept
    {
        switch (verbosity)
        {
        case LogVerbosity::Fatal:
            return "Fatal";
        case LogVerbosity::Error:
            return "Error";
        case LogVerbosity::Warning:
            return "Warning";
        case LogVerbosity::Display:
            return "Display";
        case LogVerbosity::Log:
            return "Log";
        case LogVerbosity::Verbose:
            return "Verbose";
        case LogVerbosity::VeryVerbose:
            return "VeryVerbose";
        }

        return "Unknown";
    }

    Logger& Logger::Get()
    {
        static Logger logger;
        return logger;
    }

    Logger::Logger()
    {
        ResetToDefaultSinks();
    }

    void Logger::AddSink(std::shared_ptr<ILogSink> sink)
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.push_back(std::move(sink));
    }

    void Logger::ClearSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
    }

    void Logger::ResetToDefaultSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
        m_Sinks.push_back(std::make_shared<ConsoleLogSink>());
    }

    void Logger::Log(
        LogCategory& category,
        LogVerbosity verbosity,
        const char* file,
        int line,
        std::string message)
    {
        LogRecord record;
        record.Category = std::string(category.GetName());
        record.Verbosity = verbosity;
        record.Message = std::move(message);
        record.File = file;
        record.Line = line;
        record.TimeSeconds = 0.0;

        std::scoped_lock lock(m_Mutex);
        for (const std::shared_ptr<ILogSink>& sink : m_Sinks)
        {
            sink->Serialize(record);
        }

        if (verbosity == LogVerbosity::Fatal)
        {
            Debug::CheckFailed("ANT_LOG Fatal", file, line, record.Message);
        }
    }

    void ConsoleLogSink::Serialize(const LogRecord& record)
    {
        std::ostream& stream =
            (record.Verbosity <= LogVerbosity::Warning) ? std::cerr : std::cout;
        stream << "[" << ToString(record.Verbosity) << "][" << record.Category << "] "
               << record.Message << '\n';
    }
}
```

- [ ] **Step 9: Add logging files to `AntCore`**

```cmake
add_library(AntCore STATIC
  include/Ant/Core/Assert.h
  include/Ant/Core/Log.h
  include/Ant/Core/LogCategory.h
  include/Ant/Core/LogSink.h
  include/Ant/Core/LogVerbosity.h
  include/Ant/Core/Version.h
  src/Assert.cpp
  src/Log.cpp
  src/Version.cpp
)
```

- [ ] **Step 10: Verify logging tests pass**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: all tests pass.

- [ ] **Step 11: Commit logging**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/LogTests.cpp
git commit -m "feat: add Core logging categories"
```

## Task 4: Core Time Utilities And App

**Files:**

- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Create: `engine/Runtime/Core/include/Ant/Core/Time.h`
- Create: `engine/Runtime/Core/include/Ant/Core/App.h`
- Create: `engine/Runtime/Core/src/Time.cpp`
- Create: `engine/Runtime/Core/src/App.cpp`
- Create: `tests/Core/TimeTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing time tests**

Create `tests/Core/TimeTests.cpp`:

```cpp
#include <Ant/Core/App.h>
#include <Ant/Core/Time.h>

#include <catch_amalgamated.hpp>
#include <thread>

TEST_CASE("TimeSpan factories expose seconds and milliseconds", "[Core][Time]")
{
    const Ant::Core::TimeSpan span = Ant::Core::TimeSpan::FromMilliseconds(1500.0);

    CHECK(span.GetTotalSeconds() == Catch::Approx(1.5));
    CHECK(span.GetTotalMilliseconds() == Catch::Approx(1500.0));
}

TEST_CASE("PlatformTime uses a monotonic clock", "[Core][Time]")
{
    const double before = Ant::Core::PlatformTime::Seconds();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const double after = Ant::Core::PlatformTime::Seconds();

    CHECK(after >= before);
}

TEST_CASE("Timeout expires after its duration", "[Core][Time]")
{
    Ant::Core::Timeout timeout(Ant::Core::TimeSpan::FromMilliseconds(1.0));
    std::this_thread::sleep_for(std::chrono::milliseconds(2));

    CHECK(timeout.HasExpired());
}

TEST_CASE("App tracks frame delta time", "[Core][App]")
{
    Ant::Core::App::ResetTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    Ant::Core::App::UpdateTime();

    CHECK(Ant::Core::App::GetCurrentTime() >= Ant::Core::App::GetLastTime());
    CHECK(Ant::Core::App::GetDeltaTime() >= 0.0);
}
```

- [ ] **Step 2: Add `TimeTests.cpp` to `AntCoreTests`**

```cmake
ant_add_test_executable(AntCoreTests
  Core/AssertTests.cpp
  Core/LogTests.cpp
  Core/TimeTests.cpp
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)
```

- [ ] **Step 3: Run the failing time tests**

Run:

```powershell
cmake --build --preset windows-msvc-debug
```

Expected: build fails because `Ant/Core/App.h` and `Ant/Core/Time.h` do not exist.

- [ ] **Step 4: Add `Time.h`**

```cpp
#pragma once

#include <chrono>
#include <cstdint>

namespace Ant::Core
{
    class TimeSpan
    {
    public:
        constexpr TimeSpan() noexcept = default;

        static constexpr TimeSpan FromSeconds(double seconds) noexcept
        {
            return TimeSpan(seconds);
        }

        static constexpr TimeSpan FromMilliseconds(double milliseconds) noexcept
        {
            return TimeSpan(milliseconds / 1000.0);
        }

        constexpr double GetTotalSeconds() const noexcept { return m_Seconds; }
        constexpr double GetTotalMilliseconds() const noexcept { return m_Seconds * 1000.0; }

    private:
        explicit constexpr TimeSpan(double seconds) noexcept
            : m_Seconds(seconds)
        {
        }

        double m_Seconds = 0.0;
    };

    class PlatformTime
    {
    public:
        static double Seconds() noexcept;
        static std::uint64_t Cycles64() noexcept;
        static double ToSeconds64(std::uint64_t cycles) noexcept;
        static std::uint64_t SecondsToCycles64(double seconds) noexcept;
    };

    class Timeout
    {
    public:
        explicit Timeout(TimeSpan duration) noexcept;

        bool HasExpired() const noexcept;
        TimeSpan GetRemainingTime() const noexcept;

    private:
        double m_ExpireTimeSeconds = 0.0;
    };
}
```

- [ ] **Step 5: Add `Time.cpp`**

```cpp
#include <Ant/Core/Time.h>

#include <algorithm>

namespace Ant::Core
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        const Clock::time_point StartTime = Clock::now();
    }

    double PlatformTime::Seconds() noexcept
    {
        const std::chrono::duration<double> elapsed = Clock::now() - StartTime;
        return elapsed.count();
    }

    std::uint64_t PlatformTime::Cycles64() noexcept
    {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - StartTime)
                .count());
    }

    double PlatformTime::ToSeconds64(std::uint64_t cycles) noexcept
    {
        return static_cast<double>(cycles) / 1'000'000'000.0;
    }

    std::uint64_t PlatformTime::SecondsToCycles64(double seconds) noexcept
    {
        return static_cast<std::uint64_t>(seconds * 1'000'000'000.0);
    }

    Timeout::Timeout(TimeSpan duration) noexcept
        : m_ExpireTimeSeconds(PlatformTime::Seconds() + duration.GetTotalSeconds())
    {
    }

    bool Timeout::HasExpired() const noexcept
    {
        return PlatformTime::Seconds() >= m_ExpireTimeSeconds;
    }

    TimeSpan Timeout::GetRemainingTime() const noexcept
    {
        const double remaining = std::max(0.0, m_ExpireTimeSeconds - PlatformTime::Seconds());
        return TimeSpan::FromSeconds(remaining);
    }
}
```

- [ ] **Step 6: Add `App.h`**

```cpp
#pragma once

namespace Ant::Core
{
    class App
    {
    public:
        static void ResetTime() noexcept;
        static void UpdateTime() noexcept;

        static double GetCurrentTime() noexcept;
        static double GetLastTime() noexcept;
        static double GetDeltaTime() noexcept;

    private:
        static double s_CurrentTime;
        static double s_LastTime;
        static double s_DeltaTime;
    };
}
```

- [ ] **Step 7: Add `App.cpp`**

```cpp
#include <Ant/Core/App.h>
#include <Ant/Core/Time.h>

namespace Ant::Core
{
    double App::s_CurrentTime = 0.0;
    double App::s_LastTime = 0.0;
    double App::s_DeltaTime = 0.0;

    void App::ResetTime() noexcept
    {
        s_CurrentTime = PlatformTime::Seconds();
        s_LastTime = s_CurrentTime;
        s_DeltaTime = 0.0;
    }

    void App::UpdateTime() noexcept
    {
        s_LastTime = s_CurrentTime;
        s_CurrentTime = PlatformTime::Seconds();
        s_DeltaTime = s_CurrentTime - s_LastTime;
    }

    double App::GetCurrentTime() noexcept
    {
        return s_CurrentTime;
    }

    double App::GetLastTime() noexcept
    {
        return s_LastTime;
    }

    double App::GetDeltaTime() noexcept
    {
        return s_DeltaTime;
    }
}
```

- [ ] **Step 8: Add time files to `AntCore`**

Add these files to `engine/Runtime/Core/CMakeLists.txt`:

```cmake
  include/Ant/Core/App.h
  include/Ant/Core/Time.h
  src/App.cpp
  src/Time.cpp
```

- [ ] **Step 9: Verify time tests pass**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: all tests pass.

- [ ] **Step 10: Commit time utilities**

```powershell
git add engine/Runtime/Core tests/CMakeLists.txt tests/Core/TimeTests.cpp
git commit -m "feat: add Core time utilities"
```

## Task 5: Application Generic Interfaces And Input Events

**Files:**

- Modify: `CMakeLists.txt`
- Create: `engine/Runtime/Application/CMakeLists.txt`
- Create: `engine/Runtime/Application/include/Ant/Application/WindowDesc.h`
- Create: `engine/Runtime/Application/include/Ant/Application/Window.h`
- Create: `engine/Runtime/Application/include/Ant/Application/InputEvent.h`
- Create: `engine/Runtime/Application/include/Ant/Application/ApplicationMessageHandler.h`
- Create: `engine/Runtime/Application/include/Ant/Application/Application.h`
- Create: `engine/Runtime/Application/src/Application.cpp`
- Create: `tests/Application/InputEventTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Add the Application module to the root build**

Modify `CMakeLists.txt`:

```cmake
add_subdirectory(engine/Runtime/Core)
add_subdirectory(engine/Runtime/Math)
add_subdirectory(engine/Runtime/Application)
```

- [ ] **Step 2: Create `engine/Runtime/Application/CMakeLists.txt`**

```cmake
add_library(AntApplication STATIC
  include/Ant/Application/Application.h
  include/Ant/Application/ApplicationMessageHandler.h
  include/Ant/Application/InputEvent.h
  include/Ant/Application/Window.h
  include/Ant/Application/WindowDesc.h
  src/Application.cpp
)

add_library(Ant::Application ALIAS AntApplication)

target_include_directories(AntApplication PUBLIC
  include
)

target_link_libraries(AntApplication PUBLIC
  Ant::Core
)

ant_configure_target(AntApplication)
```

- [ ] **Step 3: Create `WindowDesc.h`**

```cpp
#pragma once

#include <cstdint>
#include <string>

namespace Ant::Application
{
    struct WindowDesc
    {
        std::string Title = "AntEngine";
        std::uint32_t Width = 1280;
        std::uint32_t Height = 720;
        bool bResizable = true;
        bool bDecorated = true;
        bool bAcceptsInput = true;
        bool bShowImmediately = true;
    };
}
```

- [ ] **Step 4: Create `Window.h`**

```cpp
#pragma once

#include <cstdint>

namespace Ant::Application
{
    class IWindow
    {
    public:
        virtual ~IWindow() = default;

        virtual void Show() = 0;
        virtual void Destroy() = 0;
        virtual bool IsValid() const noexcept = 0;
        virtual void* GetNativeHandle() const noexcept = 0;
        virtual std::uint32_t GetWidth() const noexcept = 0;
        virtual std::uint32_t GetHeight() const noexcept = 0;
    };
}
```

- [ ] **Step 5: Create `InputEvent.h`**

```cpp
#pragma once

#include <cstdint>

namespace Ant::Application
{
    enum class InputEventType
    {
        KeyDown,
        KeyUp,
        MouseButtonDown,
        MouseButtonUp,
        MouseMove,
        MouseWheel,
        WindowClose,
        WindowResize
    };

    struct KeyEvent
    {
        std::uint32_t KeyCode = 0;
        std::uint32_t CharacterCode = 0;
        bool bIsRepeat = false;
    };

    struct MouseEvent
    {
        int X = 0;
        int Y = 0;
        int WheelDelta = 0;
        std::uint32_t Button = 0;
    };

    struct WindowEvent
    {
        std::uint32_t Width = 0;
        std::uint32_t Height = 0;
    };

    struct InputEvent
    {
        InputEventType Type = InputEventType::KeyDown;
        KeyEvent Key;
        MouseEvent Mouse;
        WindowEvent Window;
    };
}
```

- [ ] **Step 6: Create `ApplicationMessageHandler.h`**

```cpp
#pragma once

#include <Ant/Application/Window.h>

#include <cstdint>

namespace Ant::Application
{
    class IApplicationMessageHandler
    {
    public:
        virtual ~IApplicationMessageHandler() = default;

        virtual bool OnKeyDown(std::uint32_t keyCode, std::uint32_t characterCode, bool bIsRepeat)
        {
            return false;
        }

        virtual bool OnKeyUp(std::uint32_t keyCode, std::uint32_t characterCode, bool bIsRepeat)
        {
            return false;
        }

        virtual bool OnMouseMove(int x, int y)
        {
            return false;
        }

        virtual bool OnMouseButtonDown(std::uint32_t button, int x, int y)
        {
            return false;
        }

        virtual bool OnMouseButtonUp(std::uint32_t button, int x, int y)
        {
            return false;
        }

        virtual bool OnMouseWheel(int delta, int x, int y)
        {
            return false;
        }

        virtual void OnWindowResize(IWindow& window, std::uint32_t width, std::uint32_t height)
        {
        }

        virtual void OnWindowClose(IWindow& window)
        {
        }
    };
}
```

- [ ] **Step 7: Create `Application.h`**

```cpp
#pragma once

#include <Ant/Application/ApplicationMessageHandler.h>
#include <Ant/Application/WindowDesc.h>

#include <memory>

namespace Ant::Application
{
    class IApplication
    {
    public:
        virtual ~IApplication() = default;

        virtual void SetMessageHandler(IApplicationMessageHandler* messageHandler) = 0;
        virtual std::shared_ptr<IWindow> MakeWindow(const WindowDesc& desc) = 0;
        virtual void PumpMessages(float timeDeltaSeconds) = 0;
        virtual bool ShouldQuit() const noexcept = 0;
        virtual void RequestQuit() noexcept = 0;
    };

    std::unique_ptr<IApplication> CreateApplication();
}
```

- [ ] **Step 8: Create placeholder `Application.cpp`**

```cpp
#include <Ant/Application/Application.h>

namespace Ant::Application
{
    std::unique_ptr<IApplication> CreateApplication()
    {
        return nullptr;
    }
}
```

- [ ] **Step 9: Write generic input event tests**

Create `tests/Application/InputEventTests.cpp`:

```cpp
#include <Ant/Application/InputEvent.h>
#include <Ant/Application/WindowDesc.h>

#include <catch_amalgamated.hpp>

TEST_CASE("WindowDesc defaults match the first Sandbox window", "[Application][Window]")
{
    const Ant::Application::WindowDesc desc;

    CHECK(desc.Title == "AntEngine");
    CHECK(desc.Width == 1280);
    CHECK(desc.Height == 720);
    CHECK(desc.bResizable);
    CHECK(desc.bDecorated);
    CHECK(desc.bAcceptsInput);
    CHECK(desc.bShowImmediately);
}

TEST_CASE("Input events store normalized key data", "[Application][Input]")
{
    Ant::Application::InputEvent event;
    event.Type = Ant::Application::InputEventType::KeyDown;
    event.Key.KeyCode = 65;
    event.Key.CharacterCode = 'A';
    event.Key.bIsRepeat = true;

    CHECK(event.Type == Ant::Application::InputEventType::KeyDown);
    CHECK(event.Key.KeyCode == 65);
    CHECK(event.Key.CharacterCode == 'A');
    CHECK(event.Key.bIsRepeat);
}
```

- [ ] **Step 10: Add `AntApplicationTests`**

Append to `tests/CMakeLists.txt`:

```cmake
ant_add_test_executable(AntApplicationTests
  Application/InputEventTests.cpp
)

target_link_libraries(AntApplicationTests PRIVATE
  Ant::Application
)
```

- [ ] **Step 11: Verify generic application tests pass**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: `AntCoreTests`, `AntMathTests`, and `AntApplicationTests` pass.

- [ ] **Step 12: Commit generic Application interfaces**

```powershell
git add CMakeLists.txt engine/Runtime/Application tests/CMakeLists.txt tests/Application/InputEventTests.cpp
git commit -m "feat: add Application interfaces"
```

## Task 6: Windows Application And Window Implementation

**Files:**

- Modify: `engine/Runtime/Application/CMakeLists.txt`
- Modify: `engine/Runtime/Application/src/Application.cpp`
- Create: `engine/Runtime/Application/src/Windows/WindowsApplication.h`
- Create: `engine/Runtime/Application/src/Windows/WindowsApplication.cpp`
- Create: `engine/Runtime/Application/src/Windows/WindowsWindow.h`
- Create: `engine/Runtime/Application/src/Windows/WindowsWindow.cpp`

- [ ] **Step 1: Replace `Application.cpp` with a Windows factory**

```cpp
#include <Ant/Application/Application.h>

#if defined(_WIN32)
#include "Windows/WindowsApplication.h"
#endif

namespace Ant::Application
{
    std::unique_ptr<IApplication> CreateApplication()
    {
#if defined(_WIN32)
        return std::make_unique<WindowsApplication>();
#else
        return nullptr;
#endif
    }
}
```

- [ ] **Step 2: Create `WindowsWindow.h`**

```cpp
#pragma once

#include <Ant/Application/Window.h>
#include <Ant/Application/WindowDesc.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace Ant::Application
{
    class WindowsApplication;

    class WindowsWindow final : public IWindow
    {
    public:
        WindowsWindow(WindowsApplication& application, const WindowDesc& desc);
        ~WindowsWindow() override;

        bool Initialize(HINSTANCE instanceHandle);

        void Show() override;
        void Destroy() override;
        bool IsValid() const noexcept override;
        void* GetNativeHandle() const noexcept override;
        std::uint32_t GetWidth() const noexcept override;
        std::uint32_t GetHeight() const noexcept override;

        HWND GetHwnd() const noexcept { return m_WindowHandle; }
        void UpdateSize(std::uint32_t width, std::uint32_t height) noexcept;

    private:
        WindowsApplication& m_Application;
        WindowDesc m_Desc;
        HWND m_WindowHandle = nullptr;
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
    };
}
```

- [ ] **Step 3: Create `WindowsWindow.cpp`**

```cpp
#include "WindowsWindow.h"

#include "WindowsApplication.h"

namespace Ant::Application
{
    WindowsWindow::WindowsWindow(WindowsApplication& application, const WindowDesc& desc)
        : m_Application(application)
        , m_Desc(desc)
        , m_Width(desc.Width)
        , m_Height(desc.Height)
    {
    }

    WindowsWindow::~WindowsWindow()
    {
        Destroy();
    }

    bool WindowsWindow::Initialize(HINSTANCE instanceHandle)
    {
        DWORD style = m_Desc.bDecorated ? WS_OVERLAPPEDWINDOW : WS_POPUP;
        if (!m_Desc.bResizable)
        {
            style &= ~WS_THICKFRAME;
            style &= ~WS_MAXIMIZEBOX;
        }

        RECT rect{0, 0, static_cast<LONG>(m_Desc.Width), static_cast<LONG>(m_Desc.Height)};
        AdjustWindowRect(&rect, style, FALSE);

        const std::wstring title(m_Desc.Title.begin(), m_Desc.Title.end());
        m_WindowHandle = CreateWindowExW(
            0,
            WindowsApplication::GetWindowClassName(),
            title.c_str(),
            style,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            rect.right - rect.left,
            rect.bottom - rect.top,
            nullptr,
            nullptr,
            instanceHandle,
            this);

        if (m_WindowHandle == nullptr)
        {
            return false;
        }

        if (m_Desc.bShowImmediately)
        {
            Show();
        }

        return true;
    }

    void WindowsWindow::Show()
    {
        if (m_WindowHandle != nullptr)
        {
            ShowWindow(m_WindowHandle, SW_SHOW);
            UpdateWindow(m_WindowHandle);
        }
    }

    void WindowsWindow::Destroy()
    {
        if (m_WindowHandle != nullptr)
        {
            DestroyWindow(m_WindowHandle);
            m_WindowHandle = nullptr;
        }
    }

    bool WindowsWindow::IsValid() const noexcept
    {
        return m_WindowHandle != nullptr;
    }

    void* WindowsWindow::GetNativeHandle() const noexcept
    {
        return m_WindowHandle;
    }

    std::uint32_t WindowsWindow::GetWidth() const noexcept
    {
        return m_Width;
    }

    std::uint32_t WindowsWindow::GetHeight() const noexcept
    {
        return m_Height;
    }

    void WindowsWindow::UpdateSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        m_Width = width;
        m_Height = height;
    }
}
```

- [ ] **Step 4: Create `WindowsApplication.h`**

```cpp
#pragma once

#include <Ant/Application/Application.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <windowsx.h>

#include <memory>
#include <unordered_map>

namespace Ant::Application
{
    class WindowsWindow;

    class WindowsApplication final : public IApplication
    {
    public:
        WindowsApplication();
        ~WindowsApplication() override;

        static const wchar_t* GetWindowClassName() noexcept;

        void SetMessageHandler(IApplicationMessageHandler* messageHandler) override;
        std::shared_ptr<IWindow> MakeWindow(const WindowDesc& desc) override;
        void PumpMessages(float timeDeltaSeconds) override;
        bool ShouldQuit() const noexcept override;
        void RequestQuit() noexcept override;

        LRESULT ProcessMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

    private:
        bool RegisterWindowClass();
        void UnregisterWindowClass();
        WindowsWindow* FindWindow(HWND hwnd) const;

        static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

        HINSTANCE m_InstanceHandle = nullptr;
        ATOM m_WindowClassAtom = 0;
        IApplicationMessageHandler* m_MessageHandler = nullptr;
        std::unordered_map<HWND, WindowsWindow*> m_Windows;
        bool m_ShouldQuit = false;
    };
}
```

- [ ] **Step 5: Create `WindowsApplication.cpp`**

```cpp
#include "WindowsApplication.h"

#include "WindowsWindow.h"

#include <Ant/Core/Assert.h>
#include <Ant/Core/Log.h>

#include <cstdint>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogWindow, Log, VeryVerbose);

namespace Ant::Application
{
    namespace
    {
        WindowsApplication* g_WindowsApplication = nullptr;

        std::uint32_t LowWord(LPARAM value)
        {
            return static_cast<std::uint32_t>(LOWORD(value));
        }

        std::uint32_t HighWord(LPARAM value)
        {
            return static_cast<std::uint32_t>(HIWORD(value));
        }
    }

    WindowsApplication::WindowsApplication()
        : m_InstanceHandle(GetModuleHandleW(nullptr))
    {
        ANT_CHECK(g_WindowsApplication == nullptr);
        g_WindowsApplication = this;
        ANT_CHECK(RegisterWindowClass());
    }

    WindowsApplication::~WindowsApplication()
    {
        UnregisterWindowClass();
        g_WindowsApplication = nullptr;
    }

    const wchar_t* WindowsApplication::GetWindowClassName() noexcept
    {
        return L"AntEngineWindow";
    }

    void WindowsApplication::SetMessageHandler(IApplicationMessageHandler* messageHandler)
    {
        m_MessageHandler = messageHandler;
    }

    std::shared_ptr<IWindow> WindowsApplication::MakeWindow(const WindowDesc& desc)
    {
        auto window = std::make_shared<WindowsWindow>(*this, desc);
        if (!window->Initialize(m_InstanceHandle))
        {
            ANT_LOG(LogWindow, Error, "Failed to create Windows window '{}'", desc.Title);
            return nullptr;
        }

        m_Windows.emplace(window->GetHwnd(), window.get());
        ANT_LOG(LogWindow, Display, "Created Windows window '{}'", desc.Title);
        return window;
    }

    void WindowsApplication::PumpMessages(float timeDeltaSeconds)
    {
        (void)timeDeltaSeconds;

        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
        {
            if (message.message == WM_QUIT)
            {
                RequestQuit();
                continue;
            }

            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }

    bool WindowsApplication::ShouldQuit() const noexcept
    {
        return m_ShouldQuit;
    }

    void WindowsApplication::RequestQuit() noexcept
    {
        m_ShouldQuit = true;
    }

    LRESULT WindowsApplication::ProcessMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        WindowsWindow* window = FindWindow(hwnd);

        switch (message)
        {
        case WM_CLOSE:
            if (window != nullptr && m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnWindowClose(*window);
            }
            RequestQuit();
            return 0;

        case WM_SIZE:
            if (window != nullptr)
            {
                const std::uint32_t width = LowWord(lParam);
                const std::uint32_t height = HighWord(lParam);
                window->UpdateSize(width, height);
                if (m_MessageHandler != nullptr)
                {
                    m_MessageHandler->OnWindowResize(*window, width, height);
                }
            }
            return 0;

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (m_MessageHandler != nullptr)
            {
                const bool bIsRepeat = (lParam & (1 << 30)) != 0;
                m_MessageHandler->OnKeyDown(
                    static_cast<std::uint32_t>(wParam),
                    static_cast<std::uint32_t>(wParam),
                    bIsRepeat);
            }
            return 0;

        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnKeyUp(
                    static_cast<std::uint32_t>(wParam),
                    static_cast<std::uint32_t>(wParam),
                    false);
            }
            return 0;

        case WM_MOUSEMOVE:
            if (m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;

        case WM_LBUTTONDOWN:
            if (m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnMouseButtonDown(0, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;

        case WM_LBUTTONUP:
            if (m_MessageHandler != nullptr)
            {
                m_MessageHandler->OnMouseButtonUp(0, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;

        case WM_DESTROY:
            m_Windows.erase(hwnd);
            RequestQuit();
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    }

    bool WindowsApplication::RegisterWindowClass()
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(WNDCLASSEXW);
        windowClass.style = CS_HREDRAW | CS_VREDRAW;
        windowClass.lpfnWndProc = &WindowsApplication::StaticWndProc;
        windowClass.hInstance = m_InstanceHandle;
        windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
        windowClass.lpszClassName = GetWindowClassName();

        m_WindowClassAtom = RegisterClassExW(&windowClass);
        return m_WindowClassAtom != 0;
    }

    void WindowsApplication::UnregisterWindowClass()
    {
        if (m_WindowClassAtom != 0)
        {
            UnregisterClassW(GetWindowClassName(), m_InstanceHandle);
            m_WindowClassAtom = 0;
        }
    }

    WindowsWindow* WindowsApplication::FindWindow(HWND hwnd) const
    {
        const auto iterator = m_Windows.find(hwnd);
        return iterator != m_Windows.end() ? iterator->second : nullptr;
    }

    LRESULT CALLBACK WindowsApplication::StaticWndProc(
        HWND hwnd,
        UINT message,
        WPARAM wParam,
        LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
            auto* window = static_cast<WindowsWindow*>(createStruct->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
        }

        if (g_WindowsApplication != nullptr)
        {
            return g_WindowsApplication->ProcessMessage(hwnd, message, wParam, lParam);
        }

        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}
```

- [ ] **Step 6: Include Windows sources in Application CMake**

Replace `engine/Runtime/Application/CMakeLists.txt` with:

```cmake
add_library(AntApplication STATIC
  include/Ant/Application/Application.h
  include/Ant/Application/ApplicationMessageHandler.h
  include/Ant/Application/InputEvent.h
  include/Ant/Application/Window.h
  include/Ant/Application/WindowDesc.h
  src/Application.cpp
  src/Windows/WindowsApplication.cpp
  src/Windows/WindowsApplication.h
  src/Windows/WindowsWindow.cpp
  src/Windows/WindowsWindow.h
)

add_library(Ant::Application ALIAS AntApplication)

target_include_directories(AntApplication PUBLIC
  include
)

target_link_libraries(AntApplication PUBLIC
  Ant::Core
)

if(WIN32)
  target_compile_definitions(AntApplication PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
endif()

ant_configure_target(AntApplication)
```

- [ ] **Step 7: Verify Windows Application builds**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: all tests pass. There is no window-opening automated test in this task; GUI behavior is verified through Sandbox in Task 7.

- [ ] **Step 8: Commit Windows Application**

```powershell
git add engine/Runtime/Application
git commit -m "feat: add Windows application layer"
```

## Task 7: Engine Loop And Sandbox Main Loop

**Files:**

- Modify: `engine/Runtime/Application/CMakeLists.txt`
- Create: `engine/Runtime/Application/include/Ant/Application/EngineLoop.h`
- Create: `engine/Runtime/Application/src/EngineLoop.cpp`
- Create: `tests/Application/EngineLoopTests.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/Sandbox/src/Main.cpp`

- [ ] **Step 1: Write the failing EngineLoop tests**

Create `tests/Application/EngineLoopTests.cpp`:

```cpp
#include <Ant/Application/Application.h>
#include <Ant/Application/EngineLoop.h>

#include <catch_amalgamated.hpp>

namespace
{
    class TestWindow final : public Ant::Application::IWindow
    {
    public:
        void Show() override {}
        void Destroy() override { m_bValid = false; }
        bool IsValid() const noexcept override { return m_bValid; }
        void* GetNativeHandle() const noexcept override { return nullptr; }
        std::uint32_t GetWidth() const noexcept override { return 64; }
        std::uint32_t GetHeight() const noexcept override { return 32; }

        bool m_bValid = true;
    };

    class TestApplication final : public Ant::Application::IApplication
    {
    public:
        void SetMessageHandler(Ant::Application::IApplicationMessageHandler* messageHandler) override
        {
            m_MessageHandler = messageHandler;
        }

        std::shared_ptr<Ant::Application::IWindow> MakeWindow(
            const Ant::Application::WindowDesc& desc) override
        {
            m_LastDesc = desc;
            m_Window = std::make_shared<TestWindow>();
            return m_Window;
        }

        void PumpMessages(float timeDeltaSeconds) override
        {
            (void)timeDeltaSeconds;
            ++m_PumpCount;
        }

        bool ShouldQuit() const noexcept override { return m_bShouldQuit; }
        void RequestQuit() noexcept override { m_bShouldQuit = true; }

        Ant::Application::IApplicationMessageHandler* m_MessageHandler = nullptr;
        Ant::Application::WindowDesc m_LastDesc;
        std::shared_ptr<TestWindow> m_Window;
        int m_PumpCount = 0;
        bool m_bShouldQuit = false;
    };

    class CountingListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        void OnInit(Ant::Application::EngineLoop& loop) override
        {
            (void)loop;
            ++m_InitCount;
        }

        void Tick(Ant::Application::EngineLoop& loop, double deltaSeconds) override
        {
            (void)loop;
            (void)deltaSeconds;
            ++m_TickCount;
        }

        void OnExit(Ant::Application::EngineLoop& loop) override
        {
            (void)loop;
            ++m_ExitCount;
        }

        int m_InitCount = 0;
        int m_TickCount = 0;
        int m_ExitCount = 0;
    };
}

TEST_CASE("EngineLoop initializes application and ticks a bounded run", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

    Ant::Application::EngineLoop loop(std::move(application));

    CountingListener listener;
    Ant::Application::EngineLoopDesc desc;
    desc.MainWindowDesc.Title = "Test Window";
    desc.MaxFrames = 3;
    desc.Listener = &listener;

    const int result = loop.Run(desc);

    CHECK(result == 0);
    CHECK(rawApplication->m_MessageHandler == &loop);
    CHECK(rawApplication->m_LastDesc.Title == "Test Window");
    CHECK(rawApplication->m_PumpCount == 3);
    CHECK(listener.m_InitCount == 1);
    CHECK(listener.m_TickCount == 3);
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop requests exit on window close", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

    Ant::Application::EngineLoop loop(std::move(application));
    Ant::Application::EngineLoopDesc desc;
    desc.MaxFrames = 100;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window != nullptr);

    loop.OnWindowClose(*rawApplication->m_Window);

    CHECK(loop.IsExitRequested());
    loop.Exit();
}
```

- [ ] **Step 2: Add `EngineLoopTests.cpp` to `AntApplicationTests`**

```cmake
ant_add_test_executable(AntApplicationTests
  Application/EngineLoopTests.cpp
  Application/InputEventTests.cpp
)
```

- [ ] **Step 3: Run the failing EngineLoop tests**

Run:

```powershell
cmake --build --preset windows-msvc-debug
```

Expected: build fails because `Ant/Application/EngineLoop.h` does not exist.

- [ ] **Step 4: Create `EngineLoop.h`**

```cpp
#pragma once

#include <Ant/Application/Application.h>
#include <Ant/Application/ApplicationMessageHandler.h>
#include <Ant/Application/WindowDesc.h>

#include <cstdint>
#include <memory>

namespace Ant::Application
{
    class EngineLoop;

    class IEngineLoopListener
    {
    public:
        virtual ~IEngineLoopListener() = default;
        virtual void OnInit(EngineLoop& loop) { (void)loop; }
        virtual void Tick(EngineLoop& loop, double deltaSeconds)
        {
            (void)loop;
            (void)deltaSeconds;
        }
        virtual void OnExit(EngineLoop& loop) { (void)loop; }
    };

    struct EngineLoopDesc
    {
        WindowDesc MainWindowDesc;
        IEngineLoopListener* Listener = nullptr;
        std::uint32_t MaxFrames = 0;
    };

    class EngineLoop final : public IApplicationMessageHandler
    {
    public:
        EngineLoop();
        explicit EngineLoop(std::unique_ptr<IApplication> application);
        ~EngineLoop() override;

        bool PreInit();
        bool Init(const EngineLoopDesc& desc);
        void Tick();
        void Exit();
        int Run(const EngineLoopDesc& desc);

        void RequestExit() noexcept;
        bool IsExitRequested() const noexcept;

        void OnWindowClose(IWindow& window) override;

    private:
        EngineLoopDesc m_Desc;
        std::unique_ptr<IApplication> m_Application;
        std::shared_ptr<IWindow> m_MainWindow;
        bool m_bInitialized = false;
        bool m_bExitRequested = false;
        std::uint32_t m_FrameCounter = 0;
    };
}
```

- [ ] **Step 5: Create `EngineLoop.cpp`**

```cpp
#include <Ant/Application/EngineLoop.h>

#include <Ant/Core/App.h>
#include <Ant/Core/Assert.h>
#include <Ant/Core/Log.h>

#include <utility>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogEngineLoop, Log, VeryVerbose);

namespace Ant::Application
{
    EngineLoop::EngineLoop()
        : EngineLoop(CreateApplication())
    {
    }

    EngineLoop::EngineLoop(std::unique_ptr<IApplication> application)
        : m_Application(std::move(application))
    {
    }

    EngineLoop::~EngineLoop()
    {
        Exit();
    }

    bool EngineLoop::PreInit()
    {
        Ant::Core::App::ResetTime();
        ANT_LOG(LogEngineLoop, Display, "Engine loop pre-initialized");
        return m_Application != nullptr;
    }

    bool EngineLoop::Init(const EngineLoopDesc& desc)
    {
        if (m_bInitialized)
        {
            return true;
        }

        m_Desc = desc;

        if (!PreInit())
        {
            ANT_LOG(LogEngineLoop, Error, "Failed to create platform application");
            return false;
        }

        m_Application->SetMessageHandler(this);
        m_MainWindow = m_Application->MakeWindow(m_Desc.MainWindowDesc);
        if (!m_MainWindow)
        {
            ANT_LOG(LogEngineLoop, Error, "Failed to create main window");
            return false;
        }

        m_bInitialized = true;
        if (m_Desc.Listener != nullptr)
        {
            m_Desc.Listener->OnInit(*this);
        }

        return true;
    }

    void EngineLoop::Tick()
    {
        ANT_CHECK(m_bInitialized);

        Ant::Core::App::UpdateTime();
        m_Application->PumpMessages(static_cast<float>(Ant::Core::App::GetDeltaTime()));

        if (m_Desc.Listener != nullptr)
        {
            m_Desc.Listener->Tick(*this, Ant::Core::App::GetDeltaTime());
        }

        ++m_FrameCounter;
        if (m_Desc.MaxFrames > 0 && m_FrameCounter >= m_Desc.MaxFrames)
        {
            RequestExit();
        }

        if (m_Application->ShouldQuit())
        {
            RequestExit();
        }
    }

    void EngineLoop::Exit()
    {
        if (!m_bInitialized)
        {
            return;
        }

        if (m_Desc.Listener != nullptr)
        {
            m_Desc.Listener->OnExit(*this);
        }

        if (m_MainWindow)
        {
            m_MainWindow->Destroy();
            m_MainWindow.reset();
        }

        m_bInitialized = false;
        ANT_LOG(LogEngineLoop, Display, "Engine loop exited");
    }

    int EngineLoop::Run(const EngineLoopDesc& desc)
    {
        if (!Init(desc))
        {
            return 1;
        }

        while (!IsExitRequested())
        {
            Tick();
        }

        Exit();
        return 0;
    }

    void EngineLoop::RequestExit() noexcept
    {
        m_bExitRequested = true;
        if (m_Application != nullptr)
        {
            m_Application->RequestQuit();
        }
    }

    bool EngineLoop::IsExitRequested() const noexcept
    {
        return m_bExitRequested;
    }

    void EngineLoop::OnWindowClose(IWindow& window)
    {
        (void)window;
        RequestExit();
    }
}
```

- [ ] **Step 6: Add EngineLoop files to Application CMake**

Add:

```cmake
  include/Ant/Application/EngineLoop.h
  src/EngineLoop.cpp
```

to the `AntApplication` source list.

- [ ] **Step 7: Update Sandbox CMake to link Application**

Replace `programs/Sandbox/CMakeLists.txt` with:

```cmake
add_executable(AntSandbox
  src/Main.cpp
)

target_link_libraries(AntSandbox PRIVATE
  Ant::Application
  Ant::Core
  Ant::Math
)

ant_configure_target(AntSandbox)
```

- [ ] **Step 8: Replace Sandbox main with an EngineLoop-driven app**

```cpp
#include <Ant/Application/EngineLoop.h>
#include <Ant/Core/Log.h>
#include <Ant/Core/Version.h>
#include <Ant/Math/Vector.h>

#include <algorithm>
#include <string_view>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    bool HasArgument(int argc, char** argv, std::string_view argument)
    {
        for (int index = 1; index < argc; ++index)
        {
            if (std::string_view(argv[index]) == argument)
            {
                return true;
            }
        }

        return false;
    }

    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        void OnInit(Ant::Application::EngineLoop& loop) override
        {
            (void)loop;

            const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
            const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

            ANT_LOG(
                LogSandbox,
                Display,
                "{} {}",
                Ant::Core::GetEngineName(),
                Ant::Core::GetEngineVersion());
            ANT_LOG(LogSandbox, Display, "Vector3 dot: {}", left.Dot(right));
        }

        void Tick(Ant::Application::EngineLoop& loop, double deltaSeconds) override
        {
            (void)loop;
            (void)deltaSeconds;
        }
    };
}

int main(int argc, char** argv)
{
    SandboxListener listener;

    Ant::Application::EngineLoopDesc desc;
    desc.MainWindowDesc.Title = "AntEngine Sandbox";
    desc.MainWindowDesc.Width = 1280;
    desc.MainWindowDesc.Height = 720;
    desc.Listener = &listener;
    desc.MaxFrames = HasArgument(argc, argv, "--smoke") ? 3u : 0u;

    Ant::Application::EngineLoop engineLoop;
    return engineLoop.Run(desc);
}
```

- [ ] **Step 9: Verify EngineLoop tests pass**

Run:

```powershell
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: `AntApplicationTests` passes along with existing tests.

- [ ] **Step 10: Run Sandbox smoke mode**

Run:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe --smoke
```

Expected output includes:

```text
[Display][LogSandbox] AntEngine 0.1.0
[Display][LogSandbox] Vector3 dot: 32
```

Expected behavior: a small window may appear briefly and close after three frames.

- [ ] **Step 11: Commit EngineLoop and Sandbox**

```powershell
git add engine/Runtime/Application programs/Sandbox tests/CMakeLists.txt tests/Application/EngineLoopTests.cpp
git commit -m "feat: add Application engine loop"
```

## Task 8: Documentation And Final Verification

**Files:**

- Modify: `README.md`
- Modify: `docs/build.md`
- Modify: `docs/architecture/module-map.md`
- Modify: `docs/architecture/coding-style.md`
- Modify: `docs/superpowers/plans/2026-05-14-milestone-1-app-log-tests.md` only if verification discovers plan corrections

- [ ] **Step 1: Update `docs/architecture/module-map.md`**

Add:

```markdown
### Application

Path: `engine/Runtime/Application`

Responsibilities:

- platform-neutral application and window interfaces
- normalized keyboard, mouse, and window events
- Windows application and window implementation for the first platform
- `EngineLoop` lifecycle: pre-init, init, per-frame tick, exit
- no renderer, scene, editor, or gameplay ownership
```

Also update Core responsibilities:

```markdown
- assertions through UE-like `ANT_CHECK`, `ANT_VERIFY`, and `ANT_ENSURE`
- logging categories through `ANT_LOG` and `LogCategory`
- monotonic time utilities through `PlatformTime`, `TimeSpan`, `Timeout`, and `App`
```

- [ ] **Step 2: Update `docs/architecture/coding-style.md`**

Add:

```markdown
## Boolean Variables

Boolean variables may use a `b` marker before the meaningful name:

- local variables: `bIsRepeat`
- public configuration fields: `bResizable`
- member variables: `m_bInitialized`
- static variables: `s_bHasFocus`
- global variables: `g_bIsRunning`

Non-boolean variables keep the existing `camelCase`, `m_`, `s_`, and `g_`
rules.

## Macros

Engine-wide macros use the `ANT_` prefix:

- `ANT_CHECK`
- `ANT_VERIFY`
- `ANT_ENSURE`
- `ANT_LOG`
- `ANT_CLOG`
- `ANT_DECLARE_LOG_CATEGORY_EXTERN`
- `ANT_DEFINE_LOG_CATEGORY`
- `ANT_DEFINE_LOG_CATEGORY_STATIC`
```

- [ ] **Step 3: Update `README.md` Sandbox instructions**

Replace the old expected output block with:

````markdown
Run Sandbox smoke mode:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe --smoke
```

Expected output includes:

```text
[Display][LogSandbox] AntEngine 0.1.0
[Display][LogSandbox] Vector3 dot: 32
```
````

- [ ] **Step 4: Update `docs/build.md` Sandbox instructions**

Use the same smoke-mode command and expected output from Step 3. Note that running
without `--smoke` opens the Sandbox window until the user closes it.

- [ ] **Step 5: Configure, build, and test Ninja Debug**

Run:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset windows-msvc-debug
ctest --preset windows-msvc-debug --output-on-failure
```

Expected: all tests pass.

- [ ] **Step 6: Run Sandbox smoke mode**

Run:

```powershell
.\out\build\windows-msvc-debug\programs\Sandbox\AntSandbox.exe --smoke
```

Expected output includes the two `LogSandbox` lines from Task 7.

- [ ] **Step 7: Regenerate VS2026 solution**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --fresh --preset windows-vs2026
```

Expected: `out/build/windows-vs2026/AntEngine.slnx` is generated.

- [ ] **Step 8: Build and test the VS2026 preset**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: build succeeds and all tests pass.

- [ ] **Step 9: Inspect Visual Studio physical folders**

Run:

```powershell
Select-String -Path out\build\windows-vs2026\engine\Runtime\Application\AntApplication.vcxproj.filters -Pattern 'engine\\Runtime\\Application\\include\\Ant\\Application'
Select-String -Path out\build\windows-vs2026\engine\Runtime\Application\AntApplication.vcxproj.filters -Pattern 'engine\\Runtime\\Application\\src\\Windows'
```

Expected: generated filters include public Application headers and private Windows source paths.

- [ ] **Step 10: Check Git status**

Run:

```powershell
git status --short
```

Expected: no modified or untracked source files remain, except ignored build output.

- [ ] **Step 11: Commit docs**

```powershell
git add README.md docs/build.md docs/architecture/module-map.md docs/architecture/coding-style.md docs/superpowers/plans/2026-05-14-milestone-1-app-log-tests.md
git commit -m "docs: add Milestone 1 notes"
```

## Completion Criteria

Milestone 1 is complete when:

- Catch2 v3.4.0 is vendored under `third_party/Catch2/v3.4.0` and linked only by tests.
- `AntCoreTests`, `AntMathTests`, and `AntApplicationTests` run through CTest.
- `Core` provides UE-like `ANT_CHECK`, `ANT_CHECKF`, `ANT_VERIFY`, `ANT_VERIFYF`, `ANT_ENSURE`, and `ANT_ENSUREF`.
- `Core` provides UE-like log categories and `ANT_LOG`/`ANT_CLOG`.
- Logging filters inactive messages before formatting arguments.
- `Core` provides `PlatformTime`, `TimeSpan`, `Timeout`, and `App`.
- `Application` provides generic application/window/message-handler interfaces.
- `Application` provides a private Win32 application/window implementation.
- `EngineLoop` owns platform application lifetime, creates a main window, pumps messages, tracks frame time, and exits on window close.
- `Sandbox` uses `EngineLoop` and supports `--smoke` for automated verification.
- `cmake --preset windows-msvc-debug` succeeds.
- `cmake --build --preset windows-msvc-debug` succeeds.
- `ctest --preset windows-msvc-debug --output-on-failure` reports all tests passing.
- `AntSandbox.exe --smoke` prints the expected `LogSandbox` lines.
- `cmake --fresh --preset windows-vs2026` generates `AntEngine.slnx`.
- `cmake --build --preset windows-vs2026-debug` succeeds.
- `ctest --preset windows-vs2026-debug --output-on-failure` reports all tests passing.
- Generated Visual Studio filters keep the physical repository folder layout.
- Git history contains small commits for test foundation, assertions, logging, time, Application interfaces, Windows Application, EngineLoop/Sandbox, and docs.

## Self-Review Notes

- Spec coverage: all Milestone 1 bullets are covered by a task: assertions in Task 2, logging in Task 3, time in Task 4, window creation/input/main loop in Tasks 5-7, Catch2/CTest in Task 1.
- UE-like constraint: the plan copies UE's boundaries and naming shape, but not UE systems such as UObject, Slate, reflection, raw input devices, file logging, or async output redirectors.
- Test risk: GUI tests are avoided in CTest. The window path is verified by `AntSandbox.exe --smoke`, while generic event and loop behavior are tested with fake application objects.
- Type consistency: runtime types follow the existing PascalCase, `I` interface prefix, and `Desc` suffix rules; only boolean variables keep the UE-like `b` marker.
