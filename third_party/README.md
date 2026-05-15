# Third Party Dependencies

## Catch2

- dependency name: Catch2
- version: 3.4.0
- license: Boost Software License 1.0
- source URL: https://github.com/catchorg/Catch2
- integration method: vendored amalgamated source copied from the local UE 5.7 third-party tree
- modules that depend on it: tests only

Catch2 is built as `Ant::Catch2` and linked only by test executables.

## Dear ImGui

- dependency name: Dear ImGui
- version: 1.92.8-docking
- license: MIT License
- source URL: https://github.com/ocornut/imgui/tree/v1.92.8-docking
- integration method: vendored source with Win32 and DX12 backends
- modules that depend on it: Renderer

Dear ImGui is built as `Ant::ImGui` on Windows and linked privately by the renderer.
