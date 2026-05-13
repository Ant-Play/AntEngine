# AntEngine

AntEngine is a personal C++20 game engine. The first direction is:

1. B: Build a small usable game engine.
2. A: Grow into a modern renderer with a proper RHI.
3. C: Add UE-style architecture where it provides long-term value.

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
