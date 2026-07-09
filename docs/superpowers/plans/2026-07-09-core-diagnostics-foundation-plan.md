# Core Diagnostics Foundation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Restore a clean diagnostics verification baseline, add build gates, split formatting ownership, and align assert/verify/ensure semantics.

**Architecture:** This plan keeps all changes inside `AntCore` except for the baseline smoke-test updates. It first removes test-output drift, then creates explicit Core build gates and a shared formatting boundary so assertions can safely emit logs without include cycles. Assertion and ensure behavior is then expanded to the UE-inspired Ant macro surface.

**Tech Stack:** C++20, CMake, MSVC/VS2026, Catch2, AntCore, AntSandbox, AntEditor.

---

### Task 1: Restore Diagnostics Verification Baseline

**Files:**
- Modify: `programs/Sandbox/CMakeLists.txt`
- Modify: `programs/AntEditor/CMakeLists.txt`
- Modify: `tests/Renderer/FirstLightRendererLifetimeTests.cpp`

- [ ] **Step 1: Update Sandbox render smoke expectations**

Remove the required `Rendered first-light frame` lines from the three Sandbox
render smoke regular expressions. Keep these required lines:

```text
[Display][LogFirstLightRenderer] Scene renderer built 2 static mesh draws
[Display][LogFirstLightRenderer] RHI adapter: <adapter name>
[Display][LogEngineLoop] Engine loop exited
[Display][LogCore] Shutdown memory summary: live=<count> peak=<count> allocations=<count> frees=<count>
```

For the DebugUI smoke regex, keep `LogDebugUI initialized` and
`LogDebugUI shutdown`.

- [ ] **Step 2: Update AntEditor smoke expectations**

Allow the Log color demo records between `AntEditor context created` and
`AntEditor panels registered` in `programs/AntEditor/CMakeLists.txt`.

The smoke regex should accept these current records:

```text
[Display][LogAntEditor] Log color demo: Display uses the default foreground
[Warning][LogAntEditor] Log color demo: Warning should be yellow
[Error][LogAntEditor] Log color demo: Error should be red
[Verbose][LogAntEditor] Log color demo: Verbose should be muted gray
[VeryVerbose][LogAntEditor] Log color demo: VeryVerbose should be muted gray
```

Also remove required `Rendered first-light frame` lines from AntEditor render
smoke regexes.

- [ ] **Step 3: Update renderer source-test trace names**

In `tests/Renderer/FirstLightRendererLifetimeTests.cpp`, replace the two stale
checks:

```cpp
TraceLastItem("Log Console", "CategoryInput"
TraceLastItem("Log Console", "TextInput"
```

with checks for the current Log Console trace and category popup surface:

```cpp
TraceLastItem("Log Console", "SearchInput"
BeginPopup("LogCategoryFilter"
```

- [ ] **Step 4: Verify full CTest baseline**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: all registered tests pass. If CMake reports a `generate.stamp`
access-denied error inside the sandbox, rerun the same command with approved
unsandboxed execution and record that the first failure was environmental.

### Task 2: Add Core Build Gates

**Files:**
- Create: `engine/Runtime/Core/Public/Misc/Build.h`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Modify: `cmake/AntCompilerOptions.cmake`
- Test: `tests/Core/AssertTests.cpp`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Create `Build.h`**

Create `engine/Runtime/Core/Public/Misc/Build.h` with these macro defaults:

```cpp
#pragma once

#ifndef ANT_DO_CHECK
#define ANT_DO_CHECK 1
#endif

#ifndef ANT_DO_GUARD_SLOW
#define ANT_DO_GUARD_SLOW 1
#endif

#ifndef ANT_DO_ENSURE
#define ANT_DO_ENSURE 1
#endif

#ifndef ANT_NO_LOGGING
#define ANT_NO_LOGGING 0
#endif

#ifndef ANT_LOG_INCLUDE_SOURCE_LOCATION
#define ANT_LOG_INCLUDE_SOURCE_LOCATION 1
#endif

#ifndef ANT_LOG_COMPILED_IN_MINIMUM_VERBOSITY
#define ANT_LOG_COMPILED_IN_MINIMUM_VERBOSITY VeryVerbose
#endif
```

- [ ] **Step 2: Add `Build.h` to `AntCore`**

Add `Public/Misc/Build.h` near the other `Misc` headers in
`engine/Runtime/Core/CMakeLists.txt`.

- [ ] **Step 3: Set Debug/Release defaults in CMake**

In `cmake/AntCompilerOptions.cmake`, add compile definitions so Debug keeps
all diagnostics enabled and non-Debug disables only slow guards:

```cmake
target_compile_definitions(${target_name} PRIVATE
  "$<$<CONFIG:Debug>:ANT_DO_CHECK=1;ANT_DO_GUARD_SLOW=1;ANT_DO_ENSURE=1;ANT_NO_LOGGING=0>"
  "$<$<NOT:$<CONFIG:Debug>>:ANT_DO_CHECK=1;ANT_DO_GUARD_SLOW=0;ANT_DO_ENSURE=1;ANT_NO_LOGGING=0>"
)
```

Adapt the exact insertion to the existing `ant_configure_target` helper so every
engine and test target receives the definitions.

- [ ] **Step 4: Add gate smoke tests**

In `tests/Core/AssertTests.cpp`, include `Misc/Build.h` and add:

```cpp
TEST_CASE("Core diagnostics build gates are defined", "[Core][Assert]")
{
    CHECK((ANT_DO_CHECK == 0 || ANT_DO_CHECK == 1));
    CHECK((ANT_DO_GUARD_SLOW == 0 || ANT_DO_GUARD_SLOW == 1));
    CHECK((ANT_DO_ENSURE == 0 || ANT_DO_ENSURE == 1));
    CHECK((ANT_NO_LOGGING == 0 || ANT_NO_LOGGING == 1));
}
```

- [ ] **Step 5: Verify focused Core tests**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Assert]","[Core][Log]"
```

Expected: focused Core assert/log tests pass.

### Task 3: Split Shared Formatting Ownership

**Files:**
- Create: `engine/Runtime/Core/Public/Misc/Format.h`
- Modify: `engine/Runtime/Core/Public/Misc/Assert.h`
- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/PublicOwnershipBoundaryTests.cpp`

- [ ] **Step 1: Create `Format.h`**

Move `FormatCoreMessage` into a new header:

```cpp
#pragma once

#include <format>
#include <string>
#include <string_view>
#include <utility>

#if defined(FormatMessage)
#undef FormatMessage
#endif

namespace Ant::Core
{
    inline std::string FormatCoreMessage(std::string_view message)
    {
        return std::string(message);
    }

    template <typename... TArgs>
    std::string FormatCoreMessage(std::format_string<TArgs...> format, TArgs&&... args)
    {
        return std::format(format, std::forward<TArgs>(args)...);
    }
}
```

- [ ] **Step 2: Update includes**

In `Assert.h`, include `Misc/Format.h` and remove direct `<format>`,
`<string_view>`, and `<utility>` includes that are only used by formatting.

In `Log.h`, include `Misc/Format.h` instead of `Misc/Assert.h`.

In `Log.cpp`, include `Misc/Assert.h` privately because fatal logging still
dispatches through `Debug::CheckFailed`.

- [ ] **Step 3: Add boundary source test**

In `tests/Core/PublicOwnershipBoundaryTests.cpp`, add a source scan that reads
`engine/Runtime/Core/Public/Logging/Log.h` and checks:

```cpp
CHECK(logHeader.find("#include \"Misc/Assert.h\"") == std::string::npos);
CHECK(logHeader.find("#include \"Misc/Format.h\"") != std::string::npos);
```

- [ ] **Step 4: Verify Core build**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
```

Expected: `AntCoreTests` builds successfully.

### Task 4: Add Non-Recursive Fatal Record Support

**Files:**
- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Add fatal behavior enum**

Add this enum in `Log.h` near `LogBacklogReplay`:

```cpp
enum class LogFatalBehavior
{
    TriggerAssertion,
    RecordOnly,
};
```

Extend `Logger::Log`:

```cpp
void Log(
    LogCategory& category,
    LogVerbosity verbosity,
    Ant::SourceLocation source,
    std::string message,
    LogFatalBehavior fatalBehavior = LogFatalBehavior::TriggerAssertion);
```

- [ ] **Step 2: Implement behavior in `Log.cpp`**

Keep record construction and sink fan-out unchanged. Change fatal dispatch to:

```cpp
if (verbosity == LogVerbosity::Fatal)
{
    Flush();
    if (fatalBehavior == LogFatalBehavior::TriggerAssertion)
    {
        Debug::CheckFailed("ANT_LOG Fatal", source, record.m_Message);
    }
}
```

- [ ] **Step 3: Add focused test**

In `tests/Core/LogTests.cpp`, add a test that installs a memory sink, installs a
throwing assert handler, calls `Logger::Get().Log` with
`LogFatalBehavior::RecordOnly`, and verifies:

- one fatal record was captured;
- sink `FlushCount` is `1`;
- the assert handler was not invoked.

- [ ] **Step 4: Verify fatal log behavior**

Run:

```powershell
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: existing fatal log test still proves
`ANT_LOG(LogCoreTests, Fatal, "fatal path")` triggers assert handling, and the
new record-only test proves the internal non-recursive path.

### Task 5: Route Assert And Ensure Through Logging

**Files:**
- Modify: `engine/Runtime/Core/Private/Assert.cpp`
- Modify: `tests/Core/AssertTests.cpp`
- Modify: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Ensure failure emits `LogCore` warning**

In `Assert.cpp`, include `Logging/Log.h`. In `Debug::EnsureFailed`, build the
existing `AssertContext`, invoke the ensure handler, and emit a warning record:

```cpp
Logger::Get().Log(
    LogCore,
    LogVerbosity::Warning,
    context.Location,
    context.Message.empty()
        ? std::format("Ensure failed: {}", context.Expression)
        : std::format("Ensure failed: {} - {}", context.Expression, context.Message));
```

Preserve the existing `false` return.

- [ ] **Step 2: Check failure emits `LogCore` fatal**

In `Debug::CheckFailed`, emit a fatal record with
`LogFatalBehavior::RecordOnly`, then flush, then invoke the assert handler or
abort. Keep a minimal `std::cerr` fallback for paths where logging itself is
unavailable.

- [ ] **Step 3: Add assert log tests**

In `tests/Core/AssertTests.cpp`, add tests that:

- install a memory log sink;
- install throwing assert/recording ensure handlers;
- call `ANT_ENSUREF(false, "recoverable {}", 42)`;
- verify a `LogCore` warning record exists;
- call `ANT_CHECKF(false, "fatal {}", 7)` through a throwing handler;
- verify a `LogCore` fatal record exists before the exception escapes.

- [ ] **Step 4: Verify focused tests**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Assert]","[Core][Log]"
```

Expected: focused assert/log tests pass.

### Task 6: Add UE-Style Ant Guard Macros

**Files:**
- Modify: `engine/Runtime/Core/Public/Misc/Assert.h`
- Modify: `engine/Runtime/Core/Private/Assert.cpp`
- Test: `tests/Core/AssertTests.cpp`

- [ ] **Step 1: Add slow check macros**

When `ANT_DO_GUARD_SLOW` is enabled:

```cpp
#define ANT_CHECK_SLOW(expression) ANT_CHECK(expression)
#define ANT_CHECKF_SLOW(expression, format, ...) ANT_CHECKF(expression, format __VA_OPT__(, ) __VA_ARGS__)
#define ANT_VERIFY_SLOW(expression) ANT_VERIFY(expression)
#define ANT_VERIFYF_SLOW(expression, format, ...) ANT_VERIFYF(expression, format __VA_OPT__(, ) __VA_ARGS__)
```

When disabled, checks become assumptions or expression evaluation according to
the normal check/verify distinction.

- [ ] **Step 2: Add semantic guard macros**

Add:

```cpp
#define ANT_CHECK_NO_ENTRY() ANT_CHECKF(false, "Code path should never be reached")
#define ANT_UNIMPLEMENTED() ANT_CHECKF(false, "Unimplemented function called")
```

Implement `ANT_CHECK_NO_REENTRY` with a callsite static flag. Implement
`ANT_CHECK_NO_RECURSION` with a small RAII scope marker and a callsite
thread-local recursion counter.

- [ ] **Step 3: Add ensure always macros**

Add:

```cpp
static bool EnsureFailedAlways(
    const char* expression,
    Ant::SourceLocation location,
    std::string message);

#define ANT_ENSURE_ALWAYSF(expression, format, ...)                                                \
    ((expression) ? true                                                                           \
                  : ::Ant::Core::Debug::EnsureFailedAlways(                                        \
                        #expression,                                                              \
                        ::Ant::SourceLocation::Current(),                                         \
                        ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__)))
#define ANT_ENSURE_ALWAYS(expression) ANT_ENSURE_ALWAYSF(expression, "")
```

Keep `ANT_ENSURE` once-per-callsite by default and `ANT_ENSURE_ALWAYS` reporting
on every failure.

- [ ] **Step 4: Add macro tests**

In `tests/Core/AssertTests.cpp`, add focused tests for:

- `ANT_VERIFY` evaluates exactly once;
- `ANT_ENSURE` reports once for repeated failures at one callsite;
- `ANT_ENSURE_ALWAYS` reports every failure;
- `ANT_CHECK_NO_REENTRY` fails on second entry;
- `ANT_CHECK_NO_RECURSION` fails on recursive entry.

- [ ] **Step 5: Verify**

Run:

```powershell
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Assert]"
```

Expected: all assert tests pass and no handler state leaks between tests.
