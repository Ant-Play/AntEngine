# Core Diagnostics Reports And Editor Tooling Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add local fatal/ensure diagnostic reports and expand AntEditor diagnostics tooling around log categories, ensures, reports, and output devices.

**Architecture:** Core owns diagnostic report capture and persistence. AntEditor consumes Core snapshots through editor-friendly buffers and panels. The first report system is local-file only and does not implement a remote crash reporter.

**Tech Stack:** C++20, AntCore, AntEditor, DebugUI/ImGui, Catch2, CMake.

---

### Task 1: Add Diagnostics Report Model

**Files:**
- Create: `engine/Runtime/Core/Public/Misc/DiagnosticsReport.h`
- Create: `engine/Runtime/Core/Private/Misc/DiagnosticsReport.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`
- Test: `tests/Core/AssertTests.cpp`

- [ ] **Step 1: Define report types**

Create:

```cpp
enum class DiagnosticsReportKind
{
    Ensure,
    Fatal,
};

struct DiagnosticsReport
{
    DiagnosticsReportKind m_Kind = DiagnosticsReportKind::Ensure;
    std::string m_Expression;
    std::string m_Message;
    Ant::SourceLocation m_Source;
    std::string m_ThreadIdText;
    std::vector<LogRecord> m_Backlog;
};
```

- [ ] **Step 2: Add report formatting**

Add:

```cpp
std::string FormatDiagnosticsReport(const DiagnosticsReport& report);
```

The text output includes:

- kind;
- expression;
- message;
- file, line, function;
- thread id;
- backlog records formatted with `FormatLogRecord`.

- [ ] **Step 3: Add report persistence**

Add:

```cpp
bool WriteDiagnosticsReport(const DiagnosticsReport& report, const std::filesystem::path& path);
```

Use `std::ofstream` and return false if the file cannot be opened.

- [ ] **Step 4: Add formatting tests**

Add tests that build an in-memory report and verify the formatted text includes
expression, message, source file, and backlog line.

### Task 2: Add Stack Trace Facade

**Files:**
- Create: `engine/Runtime/Core/Public/Misc/StackTrace.h`
- Create: `engine/Runtime/Core/Private/Misc/StackTrace.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Define facade**

Create:

```cpp
namespace Ant::Core
{
    [[nodiscard]] std::string CaptureStackTraceText(std::uint32_t framesToSkip = 0);
}
```

- [ ] **Step 2: Implement portable fallback**

Return:

```text
Stack trace capture is not available on this platform.
```

On Windows, add a guarded implementation using `CaptureStackBackTrace` and
symbol names only when the required platform headers and libraries are available
in the Core target. If symbolization is not available, return frame addresses.

- [ ] **Step 3: Add non-empty test**

Add a test that calls `CaptureStackTraceText()` and checks the returned string
is not empty.

### Task 3: Capture Ensure And Fatal Reports

**Files:**
- Modify: `engine/Runtime/Core/Private/Assert.cpp`
- Modify: `engine/Runtime/Core/Public/Misc/Assert.h`
- Modify: `tests/Core/AssertTests.cpp`

- [ ] **Step 1: Add report hooks**

Add handler types:

```cpp
using DiagnosticsReportHandler = void (*)(const DiagnosticsReport& report);
static void SetDiagnosticsReportHandler(DiagnosticsReportHandler handler) noexcept;
```

Keep this test-friendly and process-wide like the existing assert handlers.

- [ ] **Step 2: Build reports in assert paths**

On ensure failure, build a report with kind `Ensure`, expression, message,
source, current thread id, and logger backlog snapshot.

On check failure, build a report with kind `Fatal` before invoking the assert
handler or aborting.

- [ ] **Step 3: Add tests**

In `AssertTests.cpp`, install a report handler and verify:

- `ANT_ENSUREF(false, ...)` produces an ensure report;
- `ANT_CHECKF(false, ...)` through a throwing assert handler produces a fatal
  report;
- report source and message match the failing callsite.

### Task 4: Add Local Report Files

**Files:**
- Modify: `programs/Sandbox/src/Main.cpp`
- Modify: `programs/AntEditor/src/Main.cpp`
- Modify: `tests/Core/AssertTests.cpp`

- [ ] **Step 1: Add default report writer**

In both executable startup paths, install a diagnostics report handler that
writes reports under:

```text
Saved/Diagnostics
```

Use filenames:

```text
ensure-<sequence>.txt
fatal-<sequence>.txt
```

The sequence can be process-local and monotonic.

- [ ] **Step 2: Keep tests isolated**

Tests should override the report handler and restore it to null in scoped
guards, matching the existing assert handler pattern.

- [ ] **Step 3: Verify smoke paths**

Run:

```powershell
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke
```

Expected: smoke paths still pass. They do not create reports unless a failure is
triggered.

### Task 5: Expand Editor Log Buffer For Structured Records

**Files:**
- Modify: `engine/Editor/AntEditor/Public/EditorLogBuffer.h`
- Modify: `engine/Editor/AntEditor/Private/EditorLogBuffer.cpp`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Extend editor record**

Add to `EditorLogRecord`:

```cpp
std::uint64_t m_Sequence = 0;
std::string m_ThreadIdText;
std::string m_Function;
std::vector<Ant::Core::LogField> m_Fields;
```

- [ ] **Step 2: Copy data from `LogRecord`**

In `EditorLogBuffer::Serialize`, copy sequence, thread id, function, and fields.

- [ ] **Step 3: Add field filtering**

Extend `EditorLogFilter` with:

```cpp
std::string m_FieldSubstring;
```

`MatchesFilter` returns true when any field name or value contains the substring.

- [ ] **Step 4: Add editor tests**

Add tests that serialize a structured record and verify:

- fields are preserved;
- source function is preserved;
- field substring filtering works.

### Task 6: Add Log Categories Panel

**Files:**
- Create: `engine/Editor/AntEditor/Private/ImGui/LogCategoryPanel.cpp`
- Modify: `engine/Editor/AntEditor/Private/ImGui/EditorImGuiPanels.h`
- Modify: `engine/Editor/AntEditor/Private/EditorPanelRegistry.cpp`
- Modify: `engine/Editor/AntEditor/CMakeLists.txt`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Create panel**

Create an ImGui panel named `Log Categories`. It reads
`LogRegistry::Get().GetCategorySnapshots()` and shows:

- category name;
- current verbosity;
- default verbosity;
- compile-time verbosity;
- runtime override marker;
- break-on-log checkbox.

- [ ] **Step 2: Add controls**

For each category, expose:

- verbosity combo;
- reset button;
- break checkbox.

Use `LogRegistry` APIs for changes.

- [ ] **Step 3: Register panel**

Add the panel to `EditorPanelRegistry` beside the existing Log Console.

- [ ] **Step 4: Add source tests**

Add source-level tests in `EditorCoreTests.cpp` that check:

- `LogCategoryPanel.cpp` exists in CMake;
- it includes `Logging/LogRegistry.h`;
- it calls `GetCategorySnapshots`;
- it exposes reset and break controls.

### Task 7: Add Ensures And Reports Panels

**Files:**
- Create: `engine/Editor/AntEditor/Public/EditorDiagnosticsModel.h`
- Create: `engine/Editor/AntEditor/Private/EditorDiagnosticsModel.cpp`
- Create: `engine/Editor/AntEditor/Private/ImGui/EnsurePanel.cpp`
- Create: `engine/Editor/AntEditor/Private/ImGui/DiagnosticsReportPanel.cpp`
- Modify: `engine/Editor/AntEditor/Public/EditorContext.h`
- Modify: `engine/Editor/AntEditor/Private/EditorContext.cpp`
- Modify: `engine/Editor/AntEditor/CMakeLists.txt`
- Test: `tests/Editor/EditorCoreTests.cpp`

- [ ] **Step 1: Add editor diagnostics model**

`EditorDiagnosticsModel` stores recent `DiagnosticsReport` snapshots with a
bounded capacity and exposes:

```cpp
void AddReport(const Ant::Core::DiagnosticsReport& report);
std::vector<Ant::Core::DiagnosticsReport> GetReports() const;
void Clear();
```

- [ ] **Step 2: Wire model into `EditorContext`**

Add `GetDiagnosticsModel()` accessors to `EditorContext`.

- [ ] **Step 3: Add Ensure panel**

Create an `Ensures` panel showing ensure reports only:

- expression;
- source file and line;
- message;
- hit count per expression/file/line;
- clear button.

- [ ] **Step 4: Add Reports panel**

Create a `Diagnostics Reports` panel showing all reports and formatted text for
the selected report.

- [ ] **Step 5: Add tests**

Add tests that:

- `EditorDiagnosticsModel` stores bounded reports;
- ensure filtering groups repeated callsites;
- panel source files are listed in CMake.

### Task 8: Final Docs And Full Gate

**Files:**
- Modify: `docs/architecture/core-diagnostics-big-alignment.md`
- Modify: `docs/architecture/coding-style.md`
- Modify: `docs/architecture/module-map.md`
- Modify: `docs/architecture/phase-2-roadmap.md`

- [ ] **Step 1: Update architecture docs**

Record the implemented diagnostics report and editor tooling behavior in
`core-diagnostics-big-alignment.md`.

- [ ] **Step 2: Update roadmap status**

In `phase-2-roadmap.md`, keep M9.0 as the Core foundation milestone and add a
note that Core Diagnostics Big Alignment is a deeper follow-up, not a replacement
for M9 Project and AssetRegistry-lite.

- [ ] **Step 3: Run final verification**

Run:

```powershell
git diff --check
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: whitespace check passes and full CTest passes.

