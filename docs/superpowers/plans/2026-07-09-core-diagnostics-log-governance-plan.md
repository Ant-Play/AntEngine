# Core Diagnostics Log Governance Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn `LogRegistry` into a real category registry and add Ant-sized log command and startup configuration support.

**Architecture:** This plan builds on the foundation plan. Category construction registers categories with `LogRegistry`; runtime suppression becomes observable and editable; command parsing lives in Core while executables only pass startup command strings into Core.

**Tech Stack:** C++20, CMake, Catch2, AntCore, AntSandbox, AntEditor.

---

### Task 1: Implement Category Registration

**Files:**
- Modify: `engine/Runtime/Core/Public/Logging/LogCategory.h`
- Modify: `engine/Runtime/Core/Public/Logging/LogRegistry.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Add category snapshot type**

Add to `LogRegistry.h`:

```cpp
struct LogCategorySnapshot
{
    std::string m_Name;
    LogVerbosity m_DefaultVerbosity = LogVerbosity::Log;
    LogVerbosity m_CurrentVerbosity = LogVerbosity::Log;
    LogVerbosity m_CompileTimeVerbosity = LogVerbosity::VeryVerbose;
    bool m_bHasRuntimeOverride = false;
    bool m_bBreakOnLog = false;
};
```

- [ ] **Step 2: Add registry APIs**

Add:

```cpp
void RegisterCategory(LogCategory& category);
void UnregisterCategory(LogCategory& category);
std::vector<LogCategorySnapshot> GetCategorySnapshots() const;
bool SetCategoryVerbosity(std::string_view categoryName, LogVerbosity verbosity);
bool ResetCategoryVerbosity(std::string_view categoryName);
void ResetAllCategoryVerbosity();
void SetGlobalVerbosityOverride(LogVerbosity verbosity);
void ClearGlobalVerbosityOverride();
bool SetBreakOnLog(std::string_view categoryName, bool bBreakOnLog);
```

- [ ] **Step 3: Make `LogCategory` self-register**

In `LogCategory` constructor, call `LogRegistry::Get().RegisterCategory(*this)`.
If destructor ownership is safe in this codebase, add a destructor that calls
`UnregisterCategory`. If static destruction order makes that unsafe, skip the
destructor and document that process-lifetime categories are expected.

- [ ] **Step 4: Implement registry state**

In `Log.cpp`, extend `LogRegistryState` with:

```cpp
std::vector<LogCategory*> m_Categories;
std::optional<LogVerbosity> m_GlobalOverride;
std::unordered_map<std::string, bool> m_BreakOnLog;
```

Use the existing mutex. Keep duplicate category names stable by storing all
pointers and applying overrides by name to every matching category.

- [ ] **Step 5: Add tests**

In `tests/Core/LogTests.cpp`, add tests that:

- a static test category appears in `GetCategorySnapshots()`;
- setting verbosity by name changes `ResolveVerbosity`;
- resetting the category restores default verbosity;
- global override suppresses verbose logs across categories;
- break-on-log can be set and observed in snapshots.

- [ ] **Step 6: Verify**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: log registry tests pass.

### Task 2: Fix `ANT_CLOG` Evaluation Order

**Files:**
- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Rewrite `ANT_CLOG`**

Change `ANT_CLOG` so suppression is checked before `Condition`:

```cpp
#define ANT_CLOG(Condition, CategoryName, Verbosity, format, ...)                                  \
    do                                                                                             \
    {                                                                                              \
        if (!::Ant::Core::LogRegistry::Get().IsSuppressed(                                         \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity))                                             \
        {                                                                                          \
            if (Condition)                                                                         \
            {                                                                                      \
                ::Ant::Core::Logger::Get().Log(                                                    \
                    CategoryName,                                                                  \
                    ::Ant::Core::LogVerbosity::Verbosity,                                         \
                    ::Ant::SourceLocation::Current(),                                              \
                    ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__));            \
            }                                                                                      \
        }                                                                                          \
    } while (false)
```

- [ ] **Step 2: Add side-effect tests**

Add tests that verify:

- when category verbosity suppresses the record, the condition side effect does
  not run;
- when condition is false, format argument side effects do not run;
- when active and condition is true, one record is emitted.

- [ ] **Step 3: Verify**

Run:

```powershell
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: `ANT_CLOG` tests pass and existing `ANT_LOG` lazy formatting tests
still pass.

### Task 3: Add Log Command Parser

**Files:**
- Create: `engine/Runtime/Core/Public/Logging/LogCommand.h`
- Create: `engine/Runtime/Core/Private/Logging/LogCommand.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Define command result**

Create `LogCommand.h` with:

```cpp
#pragma once

#include "Misc/Result.h"

#include <string>
#include <string_view>
#include <vector>

namespace Ant::Core
{
    struct LogCommandOutput
    {
        std::vector<std::string> m_Lines;
    };

    [[nodiscard]] Result<LogCommandOutput, std::string> ApplyLogCommand(
        std::string_view command);

    [[nodiscard]] Result<LogCommandOutput, std::string> ApplyLogCommandList(
        std::string_view commandList);
}
```

- [ ] **Step 2: Implement command parsing**

Implement commands:

```text
list
list <substring>
reset
global <verbosity>
<category> <verbosity>
<category> off
<category> on
<category> default
<category> break
<category> nobreak
```

Use comma and semicolon as separators in `ApplyLogCommandList`.

- [ ] **Step 3: Add command tests**

In `tests/Core/LogTests.cpp`, add tests for:

- `list` returns registered categories;
- `LogCore Warning` applies a category override;
- `global Error` suppresses warning logs;
- `reset` clears overrides;
- invalid verbosity returns an error result;
- comma-separated command list applies in order.

- [ ] **Step 4: Verify**

Run:

```powershell
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: command parser tests pass.

### Task 4: Wire Startup Log Commands

**Files:**
- Modify: `programs/Sandbox/src/SandboxRunMode.h`
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/AntEditor/src/AntEditorRunMode.h`
- Modify: `programs/AntEditor/src/Main.cpp`
- Test: `tests/Editor/AntEditorRunModeTests.cpp`
- Test: `tests/Sandbox/SandboxModeTests.cpp`

- [ ] **Step 1: Capture `--log-cmds` in run modes**

Add `std::string m_LogCommands;` to both run-mode structs.

Parse:

```text
--log-cmds <commands>
--log-cmds=<commands>
```

Store the raw command list string.

- [ ] **Step 2: Apply commands at startup**

After registering RHI backends and resolving run mode, call
`ApplyLogCommandList(runMode.m_LogCommands)` when the string is non-empty.

If parsing fails, log an error through the local program category and return
non-zero before entering the engine loop.

- [ ] **Step 3: Add run mode tests**

Add tests that verify both separated and equals forms:

```text
--log-cmds "LogCore Verbose"
--log-cmds=LogCore Verbose
```

For the equals form with spaces, keep the command-line token behavior explicit:
only the substring after `=` in that single token is captured. Users should quote
the whole token when passing spaces through a shell.

- [ ] **Step 4: Verify smoke commands**

Run:

```powershell
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke --log-cmds "LogSandbox VeryVerbose"
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke --log-cmds "LogAntEditor VeryVerbose"
```

Expected: both programs exit successfully and retain normal smoke output.

### Task 5: Document Log Governance Policy

**Files:**
- Modify: `docs/architecture/coding-style.md`
- Modify: `docs/architecture/module-map.md`

- [ ] **Step 1: Update macro list**

Add the new assert and log command vocabulary to `coding-style.md`.

- [ ] **Step 2: Update Core responsibility**

In `module-map.md`, change the Core logging bullet to mention:

```text
logging categories, registry, runtime suppression, log commands, and sinks
```

- [ ] **Step 3: Verify docs and full test gate**

Run:

```powershell
git diff --check
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: no whitespace errors and full CTest passes.

