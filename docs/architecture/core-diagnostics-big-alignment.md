# Core Diagnostics Big Alignment

Date: 2026-07-09

## Purpose

This document defines the long-form UE-inspired alignment route for AntEngine
assertions, ensures, logging, output devices, crash-time diagnostics, and editor
diagnostic tooling.

The goal is not to copy Unreal Engine line-for-line. The goal is to build an
Ant-sized diagnostics foundation with the same mature separation of concerns:

- build gates decide which checks and logs exist in each build profile;
- assertions and ensures have clear fatal and recoverable semantics;
- log categories are registered, enumerable, suppressible, and configurable;
- log records move through a redirector that can replay backlog and flush fatal
  records reliably;
- structured log data can be consumed by tools, tests, and editor panels;
- fatal failures and handled ensures leave useful local diagnostic reports.

This work extends the M9.0 Core foundation rather than replacing it. M9.0
already introduced `SourceLocation`, `AntLog 2.0`, memory diagnostics, pointer
vocabulary, identity/result primitives, and handle/reference foundations. This
document scopes a deeper diagnostics pass that can take as long as needed.

## Original Baseline

Before this alignment pass, Core provided:

- `ANT_CHECK`, `ANT_CHECKF`, `ANT_VERIFY`, `ANT_VERIFYF`, `ANT_ENSURE`, and
  `ANT_ENSUREF` in `engine/Runtime/Core/Public/Misc/Assert.h`;
- process-wide assert and ensure handlers in
  `engine/Runtime/Core/Private/Assert.cpp`;
- `ANT_LOG` and `ANT_CLOG` in `engine/Runtime/Core/Public/Logging/Log.h`;
- `LogCategory`, `LogVerbosity`, `LogRegistry`, `LogRecord`, `ILogSink`, and
  `Logger` in `engine/Runtime/Core/Public/Logging`;
- console, debugger, file, and ring-buffer sinks under
  `engine/Runtime/Core/Private/Logging`;
- AntEditor log buffer and Log Console support under
  `engine/Editor/AntEditor`.

Known gaps at the start of the pass:

- `LogRegistry::RegisterCategory` is still a stub and does not enumerate
  live categories.
- `ANT_CLOG` evaluates its condition before checking category suppression.
- `ANT_ENSURE` reports every failure instead of reporting once per callsite by
  default.
- `Log.h` currently depends on `Assert.h` for formatting helpers, which blocks a
  clean assert-through-log route.
- there are no explicit `ANT_DO_CHECK`, `ANT_DO_GUARD_SLOW`,
  `ANT_DO_ENSURE`, or `ANT_NO_LOGGING` gates.
- there is no Ant equivalent of UE's log command surface, output redirector,
  structured log records, or local crash/ensure report.

## Implemented Status

The first Core Diagnostics Big Alignment pass is now implemented in code.

Implemented Core pieces:

- explicit diagnostics build gates in `Misc/Build.h`;
- shared formatting in `Misc/Format.h`;
- expanded check, verify, slow-guard, ensure, no-entry, no-reentry,
  no-recursion, and unimplemented macros;
- assert/ensure failures routed through `LogCore` with report hooks;
- self-registering log categories and enumerable `LogRegistry` snapshots;
- runtime category/global verbosity commands through `--log-cmds`;
- `LogRedirector` with sink traits, backlog replay, fatal flush, and optional
  async queue support;
- structured `LogField` data, `ANT_LOG_FIELD`, `Logger::LogStructured`, verbose
  text formatting, and JSON-lines formatting;
- local `DiagnosticsReport` and portable stack-trace facade.

Implemented program/editor pieces:

- Sandbox and AntEditor install a diagnostics report handler at startup and
  write handled ensure/fatal reports under `Saved/Diagnostics`;
- `EditorLogBuffer` stores structured fields, sequence, thread id, and source
  function;
- AntEditor includes `Log Categories`, `Ensures`, and `Diagnostics Reports`
  DebugUI panels backed by editor-side models;
- the existing `Log Console` remains the text-log view and can now filter
  structured fields.

Deferred from the larger architecture:

- startup switches for log file/debugger/console sink policy beyond
  `--log-cmds`;
- an `Output Devices` editor panel;
- platform-native stack walking and renderer/RHI-specific report appendices.

## UE Reference Shape

The relevant UE 5.8 references are:

- `Runtime/Core/Public/Misc/Build.h`
- `Runtime/Core/Public/Misc/AssertionMacros.h`
- `Runtime/Core/Private/Misc/AssertionMacros.cpp`
- `Runtime/Core/Public/Logging/LogVerbosity.h`
- `Runtime/Core/Public/Logging/LogCategory.h`
- `Runtime/Core/Public/Logging/LogMacros.h`
- `Runtime/Core/Private/Logging/LogCategory.cpp`
- `Runtime/Core/Private/Logging/LogSuppressionInterface.cpp`
- `Runtime/Core/Public/Misc/OutputDevice.h`
- `Runtime/Core/Public/Misc/OutputDeviceRedirector.h`
- `Runtime/Core/Private/Misc/OutputDeviceRedirector.cpp`
- `Runtime/Core/Public/Logging/StructuredLog.h`

The useful ideas to borrow are:

- build-profile gates for checks, slow guards, ensures, and logging;
- fatal check versus side-effect-preserving verify semantics;
- recoverable ensure semantics, with once-per-callsite and always-report
  variants;
- small guard macros for impossible paths, reentry, recursion, slow checks, and
  unimplemented code;
- self-registering log categories with runtime suppression;
- log command parsing for category and global verbosity control;
- an output-device redirector that can fan out, replay backlog, and flush fatal
  records;
- structured log fields and scoped log context;
- local diagnostic reports for fatal failures and handled ensures.

The UE systems to avoid until AntEngine actually needs them:

- crash reporter server integration;
- full config hot reload and environment command rewriting;
- localization-heavy structured logging;
- full `FOutputDeviceRedirector` panic-thread complexity on every platform;
- UE's large macro volume and lowercase macro aliases;
- `FSlowTask` and full feedback-context UI until editor workflows need it.

## Architecture Principles

1. Keep the public Ant macro vocabulary explicit and prefixed with `ANT_`.
2. Make build gates explicit before adding more macro behavior.
3. Keep fatal paths small, flushable, and recursion-resistant.
4. Make category registration real before building category UI or command-line
   control on top of it.
5. Keep log records structured internally even when text output remains compact.
6. Make every major phase testable through `AntCoreTests` before wiring it into
   Sandbox or AntEditor.
7. Prefer Ant-sized versions of UE subsystems: borrow boundaries first, scale
   only when real engine workflows require it.

## Layer Model

### 1. Build Gates

Add a small Core build-gate header:

- `engine/Runtime/Core/Public/Misc/Build.h`

Initial gates:

- `ANT_DO_CHECK`
- `ANT_DO_GUARD_SLOW`
- `ANT_DO_ENSURE`
- `ANT_NO_LOGGING`
- `ANT_LOG_INCLUDE_SOURCE_LOCATION`
- `ANT_LOG_COMPILED_IN_MINIMUM_VERBOSITY`

Default policy:

- Debug enables checks, slow guards, ensures, logging, and source locations.
- Release keeps normal checks and ensures enabled, disables slow guards, and
  keeps logging unless explicitly disabled.
- Shipping is not introduced in this pass. When a shipping profile exists, it
  should explicitly choose whether normal checks and ensures stay enabled.

### 2. Shared Formatting Boundary

Move assertion/log formatting helpers into:

- `engine/Runtime/Core/Public/Misc/Format.h`

`Assert.h` and `Log.h` include `Format.h`. `Log.h` no longer includes
`Assert.h`. `Log.cpp` may include `Assert.h` privately for fatal dispatch.

This allows `Assert.cpp` to emit log records without creating a public include
cycle.

### 3. Assert, Verify, Ensure, And Guards

Public macro surface:

- `ANT_CHECK`, `ANT_CHECKF`
- `ANT_VERIFY`, `ANT_VERIFYF`
- `ANT_CHECK_SLOW`, `ANT_CHECKF_SLOW`
- `ANT_VERIFY_SLOW`, `ANT_VERIFYF_SLOW`
- `ANT_ENSURE`, `ANT_ENSUREF`
- `ANT_ENSURE_ALWAYS`, `ANT_ENSURE_ALWAYSF`
- `ANT_CHECK_NO_ENTRY`
- `ANT_CHECK_NO_REENTRY`
- `ANT_CHECK_NO_RECURSION`
- `ANT_UNIMPLEMENTED`

Semantics:

- `ANT_CHECK` represents a fatal invariant.
- `ANT_VERIFY` preserves expression side effects even when normal checks are
  disabled by a future build profile.
- `ANT_CHECK_SLOW` and `ANT_VERIFY_SLOW` are controlled by
  `ANT_DO_GUARD_SLOW`.
- `ANT_ENSURE` is recoverable, returns false on failure, and reports once per
  callsite by default.
- `ANT_ENSURE_ALWAYS` is recoverable, returns false on failure, and reports
  every failure.
- no-entry, no-reentry, no-recursion, and unimplemented helpers are small
  semantic wrappers over check-style failures.

Fatal check failures emit a `LogCore` fatal record through a non-recursive
record-only path, flush sinks, then invoke the assert handler or abort. Ensure
failures emit a `LogCore` warning record and invoke the ensure handler.

### 4. Log Category Registry And Suppression

`LogRegistry` becomes a real category registry.

Required state:

- category name;
- category pointer;
- default verbosity;
- current verbosity;
- compile-time verbosity;
- runtime override source;
- break-on-log flag;
- registration sequence.

Required APIs:

- register and unregister category;
- enumerate category snapshots;
- resolve effective verbosity;
- set category verbosity;
- clear category override;
- reset one category;
- reset all categories;
- set and clear global verbosity override;
- query and set break-on-log flag.

Category macros continue to define `LogCategory` objects, but construction
registers them with `LogRegistry`.

### 5. Log Commands And Startup Configuration

Add a small command parser that understands:

- `list`
- `list <substring>`
- `reset`
- `global <verbosity>`
- `<category> <verbosity>`
- `<category> off`
- `<category> on`
- `<category> default`
- `<category> break`
- `<category> nobreak`

Command-line entry points:

- `--log-cmds="LogRenderer VeryVerbose, LogAsset Warning"`
- `--log-file=Saved/Logs/AntEditor.log`
- `--log-console`
- `--no-log-console`
- `--log-debugger`
- `--no-log-debugger`

The parser should live in Core. Sandbox and AntEditor only collect command-line
text and hand it to Core.

Config-file integration is a subsequent subphase of this same layer. The first
version only needs startup command-line control.

### 6. Output Redirector And Async Logging

Keep `ILogSink` as the sink interface, but add a redirector above it.

Proposed files:

- `engine/Runtime/Core/Public/Logging/LogRedirector.h`
- `engine/Runtime/Core/Private/Logging/LogRedirector.cpp`
- `engine/Runtime/Core/Public/Logging/AsyncLogQueue.h`
- `engine/Runtime/Core/Private/Logging/AsyncLogQueue.cpp`

Responsibilities:

- own sink list;
- add and remove sinks;
- replay backlog to new sinks;
- flush sinks;
- record fixed-size backlog;
- route log records directly or through async queue;
- flush fatal records synchronously;
- expose sink traits.

Initial sink traits:

- `CanUseDuringFatal`
- `RequiresMainThread`
- `SupportsStructuredRecord`

The first redirector implementation can remain mostly synchronous. The async
queue is added behind a setting and tested independently before becoming the
default for any executable.

### 7. Structured Log Records

Extend `LogRecord` with optional fields and contexts.

Proposed files:

- `engine/Runtime/Core/Public/Logging/LogField.h`
- `engine/Runtime/Core/Public/Logging/StructuredLog.h`

Public surface:

- `ANT_LOG_FIELD(Name, Value)`
- `ANT_LOG_CONTEXT(Name, Value)`
- `ANT_LOG_STRUCTURED(Category, Verbosity, Message, Fields)`

Output formats:

- compact text, current default;
- verbose text with source/thread/fields;
- JSON lines for tools.

The string-only `ANT_LOG` remains the primary call-site macro. Structured logs
are for asset loading, shader compilation, RHI validation, RenderGraph
validation, cook/stage tools, and editor diagnostics.

### 8. Fatal And Ensure Diagnostic Reports

Add local diagnostic reports without adding a remote crash reporter.

Proposed files:

- `engine/Runtime/Core/Public/Misc/DiagnosticsReport.h`
- `engine/Runtime/Core/Private/Misc/DiagnosticsReport.cpp`
- `engine/Runtime/Core/Public/Misc/StackTrace.h`
- `engine/Runtime/Core/Private/Misc/StackTrace.cpp`

Report contents:

- failure kind;
- expression;
- message;
- source file, line, and function;
- thread id;
- current app name if available;
- last N log records;
- optional stack trace;
- memory summary snapshot;
- renderer or RHI adapter summary when available through future hooks.

Default output path:

- `Saved/Diagnostics/<epoch-ms>-fatal-<sequence>.txt`
- `Saved/Diagnostics/<epoch-ms>-ensure-<sequence>.txt`

The first stack-trace implementation may be Windows-only and guarded by build
flags. If stack walking is unavailable, reports still include all other fields.

### 9. AntEditor Diagnostics Workbench

AntEditor should grow from a Log Console into a diagnostics workbench.

Panels:

- Log Console: text logs, fields, source, thread, category, verbosity.
- Log Categories: list registered categories, edit verbosity, reset, break flag.
- Ensures: handled ensure callsites, hit count, last message, source.
- Reports: recent fatal and ensure reports.
- Output Devices: active sinks, file sink path, debugger sink state, backlog.

The existing `EditorLogBuffer` remains the core editor sink, but it should store
enough data from `LogRecord` to support category and structured-field filtering.

### 10. Engine-Wide Migration

After the foundation lands, migrate call sites by intent:

- invariants use `ANT_CHECK` or `ANT_CHECKF`;
- side-effect operations that must run use `ANT_VERIFY` or `ANT_VERIFYF`;
- recoverable engine anomalies use `ANT_ENSURE` or `ANT_ENSUREF`;
- actionable user/tool errors use `ANT_LOG Error` or `Warning`;
- high-frequency debugging uses `Verbose` or `VeryVerbose`;
- structured fields are used when tools or editor panels benefit from querying
  data.

Migration order:

1. Core memory diagnostics.
2. Asset loader diagnostics.
3. RHI and renderer validation.
4. Scene/component lifetime invariants.
5. Reflection and serialization diagnostics.
6. Script runtime diagnostics.
7. Future shader, cook, project, and staging tools.

## Verification Strategy

Focused targets:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntCoreTests
& '.\out\build\windows-vs2026\tests\Debug\AntCoreTests.exe' "[Core][Assert]","[Core][Log]"
```

Full gate:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Smoke gates:

```powershell
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke
& '.\out\build\windows-vs2026\programs\Sandbox\Debug\AntSandbox.exe' --smoke-render --rhi=null
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke
& '.\out\build\windows-vs2026\programs\AntEditor\Debug\AntEditor.exe' --smoke-render --rhi=null
```

Each implementation plan should keep its own focused tests green before moving
to the next layer.

## Plan Set

This architecture is implemented through four plan files:

- `docs/superpowers/plans/2026-07-09-core-diagnostics-foundation-plan.md`
- `docs/superpowers/plans/2026-07-09-core-diagnostics-log-governance-plan.md`
- `docs/superpowers/plans/2026-07-09-core-diagnostics-output-structured-plan.md`
- `docs/superpowers/plans/2026-07-09-core-diagnostics-reports-editor-plan.md`

The plans are intentionally separate. The full alignment is large enough that a
single plan would hide sequencing risks and make review harder.
