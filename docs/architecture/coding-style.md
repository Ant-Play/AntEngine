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
