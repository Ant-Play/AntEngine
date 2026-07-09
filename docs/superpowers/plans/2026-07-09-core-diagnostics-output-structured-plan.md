# Core Diagnostics Output And Structured Logging Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Upgrade logging from direct synchronous sink fan-out to an Ant-sized redirector with backlog, sink traits, optional async queue, and structured log records.

**Architecture:** `Logger` remains the public facade. A new `LogRedirector` owns sinks, backlog, and flushing. `AsyncLogQueue` is introduced behind an explicit setting. Structured log fields are added to `LogRecord` without breaking existing `ANT_LOG` call sites.

**Tech Stack:** C++20, AntCore, Catch2, CMake, standard threading primitives.

---

### Task 1: Add Sink Traits

**Files:**
- Modify: `engine/Runtime/Core/Public/Logging/LogSink.h`
- Modify: `engine/Runtime/Core/Private/Logging/ConsoleLogSink.cpp`
- Modify: `engine/Runtime/Core/Private/Logging/FileLogSink.cpp`
- Modify: `engine/Runtime/Core/Private/Logging/DebuggerLogSink.cpp`
- Modify: `engine/Runtime/Core/Private/Logging/RingBufferLogSink.cpp`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Extend `ILogSink`**

Add default trait methods:

```cpp
virtual bool CanUseDuringFatal() const noexcept { return true; }
virtual bool RequiresMainThread() const noexcept { return false; }
virtual bool SupportsStructuredRecord() const noexcept { return false; }
```

- [ ] **Step 2: Override traits where useful**

Use these initial traits:

- console sink: fatal-safe, not main-thread-only;
- file sink: fatal-safe after construction, not main-thread-only;
- debugger sink: fatal-safe on Windows, not main-thread-only;
- ring-buffer sink: not fatal-safe if it may allocate while growing, but safe
  once capacity has been reached. Keep the simple answer `false`.

- [ ] **Step 3: Add trait tests**

In `tests/Core/LogTests.cpp`, construct each sink helper and assert trait
values match the policy above.

### Task 2: Introduce `LogRedirector`

**Files:**
- Create: `engine/Runtime/Core/Public/Logging/LogRedirector.h`
- Create: `engine/Runtime/Core/Private/Logging/LogRedirector.cpp`
- Modify: `engine/Runtime/Core/Public/Logging/Log.h`
- Modify: `engine/Runtime/Core/Private/Log.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Define redirector API**

Create `LogRedirector.h` with:

```cpp
#pragma once

#include "Logging/LogRecord.h"
#include "Logging/LogSink.h"
#include "Templates/SharedPtr.h"

#include <cstddef>
#include <vector>

namespace Ant::Core
{
    class LogRedirector final
    {
    public:
        explicit LogRedirector(std::size_t backlogCapacity = 128);

        void AddSink(Ant::SharedPtr<ILogSink> sink, bool bReplayBacklog);
        void ClearSinks();
        void ResetToDefaultSinks();
        void SerializeBacklog(ILogSink& sink) const;
        void Serialize(const LogRecord& record);
        void Flush();
        [[nodiscard]] std::vector<LogRecord> SnapshotBacklog() const;

    private:
        mutable std::mutex m_Mutex;
        std::vector<Ant::SharedPtr<ILogSink>> m_Sinks;
        std::vector<LogRecord> m_Backlog;
        std::size_t m_BacklogCapacity = 128;
    };
}
```

Include `<mutex>` in the final file.

- [ ] **Step 2: Move sink and backlog logic**

Move the sink vector and backlog vector from `Logger` into `LogRedirector`.
`Logger` keeps sequence numbering and record construction, then calls
`m_Redirector.Serialize(record)`.

- [ ] **Step 3: Preserve existing public behavior**

Keep these `Logger` APIs working:

- `AddSink`
- `ClearSinks`
- `ResetToDefaultSinks`
- `SerializeBacklog`
- `Flush`
- `Log`

They should delegate to `LogRedirector`.

- [ ] **Step 4: Verify existing log tests**

Run:

```powershell
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Log]"
```

Expected: all existing log sink, backlog, file, and fatal tests pass.

### Task 3: Add Optional Async Log Queue

**Files:**
- Create: `engine/Runtime/Core/Public/Logging/AsyncLogQueue.h`
- Create: `engine/Runtime/Core/Private/Logging/AsyncLogQueue.cpp`
- Modify: `engine/Runtime/Core/Public/Logging/LogRedirector.h`
- Modify: `engine/Runtime/Core/Private/Logging/LogRedirector.cpp`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Define queue**

Create `AsyncLogQueue` with:

```cpp
class AsyncLogQueue final
{
public:
    void Enqueue(LogRecord record);
    std::vector<LogRecord> Drain();
    [[nodiscard]] std::size_t GetPendingCount() const;

private:
    mutable std::mutex m_Mutex;
    std::vector<LogRecord> m_Records;
};
```

- [ ] **Step 2: Add redirector async mode**

Add:

```cpp
void SetAsyncEnabled(bool bEnabled);
bool IsAsyncEnabled() const noexcept;
void FlushQueuedRecords();
```

When async is enabled and the record is not fatal, enqueue. Fatal records always
flush queued records first and serialize synchronously.

- [ ] **Step 3: Add queue tests**

Add tests that:

- async mode queues non-fatal records until flush;
- `FlushQueuedRecords` emits queued records in order;
- fatal record flushes queued records before itself.

### Task 4: Add Structured Log Fields

**Files:**
- Create: `engine/Runtime/Core/Public/Logging/LogField.h`
- Create: `engine/Runtime/Core/Public/Logging/StructuredLog.h`
- Modify: `engine/Runtime/Core/Public/Logging/LogRecord.h`
- Modify: `engine/Runtime/Core/Public/Logging/LogFormatter.h`
- Modify: `engine/Runtime/Core/CMakeLists.txt`
- Test: `tests/Core/LogTests.cpp`

- [ ] **Step 1: Define `LogField`**

Create `LogField.h`:

```cpp
#pragma once

#include <string>

namespace Ant::Core
{
    struct LogField
    {
        std::string m_Name;
        std::string m_Value;
    };
}
```

- [ ] **Step 2: Extend `LogRecord`**

Add:

```cpp
std::vector<LogField> m_Fields;
```

Include `Logging/LogField.h` and `<vector>`.

- [ ] **Step 3: Add structured logging helper**

Create `StructuredLog.h` with helpers to build fields:

```cpp
namespace Ant::Core
{
    template <typename TValue>
    LogField MakeLogField(std::string name, const TValue& value)
    {
        return LogField{std::move(name), FormatCoreMessage("{}", value)};
    }
}

#define ANT_LOG_FIELD(Name, Value) ::Ant::Core::MakeLogField(Name, Value)
```

Add a `Logger::LogStructured` overload that accepts
`std::vector<LogField> fields`.

- [ ] **Step 4: Extend formatter**

Keep `FormatLogRecord` unchanged for compact text. Add:

```cpp
std::string FormatLogRecordVerbose(const LogRecord& record);
std::string FormatLogRecordJsonLine(const LogRecord& record);
```

Verbose output includes source, thread, sequence, and fields. JSON lines escape
quotes, backslashes, and newline characters.

- [ ] **Step 5: Add structured tests**

Add tests that:

- structured record stores fields;
- verbose formatter prints field names and values;
- JSON formatter emits valid JSON object syntax for simple values.

### Task 5: Keep Existing Text Logs Stable

**Files:**
- Test: `tests/Core/LogTests.cpp`
- Test: `programs/Sandbox/CMakeLists.txt`
- Test: `programs/AntEditor/CMakeLists.txt`

- [ ] **Step 1: Verify compact output remains stable**

Run existing file sink test and smoke tests. Compact output must remain:

```text
[Display][LogCoreTests] file 3
```

- [ ] **Step 2: Verify full gate**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: full CTest passes.

