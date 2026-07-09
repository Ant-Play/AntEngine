# Coding Style

This document records the naming rules used by the current runtime foundation.

## Namespaces

Use the root namespace `Ant`.

Module namespaces use full names:

- `Ant::Core`
- `Ant::Math`
- `Ant::Application`

## Types

Types use `PascalCase`.

Examples:

- `Vector2`
- `Vector3`
- `Vector4`
- `WindowDesc`
- `EngineLoop`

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

## Boolean Variables

Boolean variables may use a `b` marker before the meaningful name. Combine it
with the normal scope prefix when one applies:

- local variables: `bIsVisible`
- member variables: `m_bInitialized`
- static variables: `s_bHasFocus`
- global variables: `g_bIsRunning`

Non-boolean variables keep the existing `camelCase`, `m_`, `s_`, and `g_`
rules.

## Log Categories

Log category names intentionally follow UE-style category names instead of
static/global variable prefixes. Use a `Log` prefix and define categories through
the logging macros:

- `LogCore`
- `LogWindow`
- `LogEngineLoop`
- `LogSandbox`

## Macros

Engine-wide macros use the `ANT_` prefix:

- `ANT_DO_CHECK`
- `ANT_DO_GUARD_SLOW`
- `ANT_DO_ENSURE`
- `ANT_NO_LOGGING`
- `ANT_CHECK`
- `ANT_CHECKF`
- `ANT_CHECK_SLOW`
- `ANT_CHECKF_SLOW`
- `ANT_VERIFY`
- `ANT_VERIFYF`
- `ANT_VERIFY_SLOW`
- `ANT_VERIFYF_SLOW`
- `ANT_ENSURE`
- `ANT_ENSUREF`
- `ANT_ENSURE_ALWAYS`
- `ANT_ENSURE_ALWAYSF`
- `ANT_CHECK_NO_ENTRY`
- `ANT_CHECK_NO_REENTRY`
- `ANT_CHECK_NO_RECURSION`
- `ANT_UNIMPLEMENTED`
- `ANT_LOG`
- `ANT_CLOG`
- `ANT_LOG_FIELD`
- `ANT_DECLARE_LOG_CATEGORY_EXTERN`
- `ANT_DEFINE_LOG_CATEGORY`
- `ANT_DEFINE_LOG_CATEGORY_STATIC`

Runtime log categories are registered with `LogRegistry` and can be inspected or
changed through Core log commands such as `list`, `reset`, `global Error`,
`LogRenderer Warning`, `LogRenderer default`, `LogRenderer break`, and
`LogRenderer nobreak`. Programs may pass startup command lists with
`--log-cmds`.

Use structured log fields when a tool or editor panel needs to query data
instead of parsing message text. Keep the primary message human-readable, and
attach named data through `ANT_LOG_FIELD` / `Logger::LogStructured`.

Handled ensures and fatal checks may create `DiagnosticsReport` snapshots.
Program entry points install their report writer once during startup and write
local text reports under `Saved/Diagnostics`; report handlers should avoid
calling back into the logging system.

## Files

File names match the primary concept in the file.

Examples:

- `Version.h`
- `Vector.h`
- `Main.cpp`
