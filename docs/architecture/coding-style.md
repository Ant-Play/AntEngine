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

- `ANT_CHECK`
- `ANT_VERIFY`
- `ANT_ENSURE`
- `ANT_LOG`
- `ANT_CLOG`
- `ANT_DECLARE_LOG_CATEGORY_EXTERN`
- `ANT_DEFINE_LOG_CATEGORY`
- `ANT_DEFINE_LOG_CATEGORY_STATIC`

## Files

File names match the primary concept in the file.

Examples:

- `Version.h`
- `Vector.h`
- `Main.cpp`
