# Third Party Dependencies

## Jolt Physics

- Version 5.3.0, MIT, [license](JoltPhysics/v5.3.0/LICENSE).
- The unmodified `Jolt/` library and license come from the [upstream tag](https://github.com/jrouwe/JoltPhysics/tree/v5.3.0).
- The SHA-256 of the GitHub codeload tar.gz for that tag was `e7f9621e480646c434150e1fbe3a9410f4ec4b04ffe54791e0678326b741b918`.
- Ant builds the static library offline with double-precision positions. Native physics types stay behind the engine's physics interface.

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
