# UE Color Packed LWC Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans before extending this plan. Track implementation with checkbox syntax.

**Goal:** Close the first Color/Packed/Render LWC gap against UE Math and RenderCore by adding UE-shaped color utilities, packed floating-point/vector encodings, richer CPU DoubleFloat render-relative helpers, and a shader-side DoubleFloat/LWC parity seed.

**Branch:** `codex/ue-color-packed-lwc-parity`

**Workspace:** `G:\AntEngine\.worktrees\ue-color-packed-lwc-parity`

**Build Tool:** `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` with `windows-vs2026` presets.

**Architecture:** Keep the new surface header-first in `engine/Runtime/Math` while the project is still converging UE Math parity. Mirror UE naming where it improves recognizability, but keep Ant's existing `Color`, `LinearColor`, `PackedTypes`, `DoubleFloat`, and `RenderRelativeMatrix` conventions intact.

**Tech Stack:** C++20 header-first Math APIs, Catch2 tests through `AntMathTests`, and Ant shader include seed files for future RenderCore/RHI integration.

**Ant Shader Source Convention:** Ant owns the persisted shader source suffixes instead of copying UE's `.ush` / `.usf` names. Use `.ash` for Ant Shader Header include/library files and `.asf` for Ant Shader File entry/source files. The engine-side shader compiler pipeline can read these files as strings, resolve virtual includes, assemble generated HLSL, and then submit the final HLSL string to DXC or another backend compiler.

---

## Gap Baseline

UE coverage found in this area:
- `FColorList` named colors and lookup APIs.
- `FColor` / `FLinearColor` helpers for HSV conversion, HSV interpolation, color temperature, RGBE, hex strings, random colors, and 10:10:10:2 requantization.
- `TFloatPacker`, `FFloat3Packed` R11G11B10, `FFloat3PackedSE` RGB9E5, and signed/normalized packed vector formats.
- RenderCore packed normal formats such as packed normal, RGB10A2N, and RGBA16N.
- CPU `FDFScalar`, `FDFVector2/3/4`, `FDFMatrix`, `FDFInverseMatrix`, and render-relative conversion helpers.
- Shader include surface: `DoubleFloat.ash`, `DoubleFloatOperations.ash`, `LargeWorldCoordinates.ash`, `LWCOperations.ash`, and `WorldSpaceMath.ash`.

Ant already has:
- Basic `Color` / `LinearColor` conversion, quantization, and sRGB support.
- Basic packed UNorm/SNorm, packed normal, RGBA16UNorm, RGB10A2UNorm, and float16 color.
- Basic `DoubleFloat`, `DoubleFloatVector3`, and render-relative CPU matrix helpers.
- No shader math include surface for DoubleFloat/LWC yet.

## Task 1: P0 ColorList and UE Color Utilities

**Files:**
- `engine/Runtime/Math/include/Ant/Math/Color.h`
- `engine/Runtime/Math/include/Ant/Math/ColorList.h`
- `engine/Runtime/Math/include/Ant/Math/Math.h`
- `engine/Runtime/Math/CMakeLists.txt`
- `tests/Math/ColorTests.cpp`
- `tests/Math/ColorListTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add `ColorList` with stable named color constants and lookup helpers: `GetColorByName`, `GetLinearColorByName`, `IsValidColorName`, `GetColorIndex`, `GetColorNameByIndex`, and `GetColorsNum`.
- [x] Keep lookups case-insensitive like UE's lowercase color map.
- [x] Add `LinearColor::MakeFromHSV8`, `LinearColor::LinearRGBToHSV`, `LinearColor::HSVToLinearRGB`, and `LinearColor::LerpUsingHSV`.
- [x] Add `LinearColor::MakeFromColorTemperature` and `LinearColor::ToRGBE`.
- [x] Add `Color::FromRGBE`, `Color::FromHex`, `Color::ToHex`, `Color::MakeRandomColor`, `Color::MakeRedToGreenColorFromScalar`, and `Color::MakeRequantizeFrom1010102`.
- [x] Add focused tests for named colors, lookup order, HSV round trip, hue wrap interpolation, temperature endpoints, RGBE round trip, hex parsing, deterministic random-color bounds, and 10:10:10:2 channel extraction.

## Task 2: P0 Generic Float Packing and UE Packed Float Types

**Files:**
- `engine/Runtime/Math/include/Ant/Math/FloatPacker.h`
- `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`
- `engine/Runtime/Math/include/Ant/Math/Math.h`
- `engine/Runtime/Math/CMakeLists.txt`
- `tests/Math/FloatPackerTests.cpp`
- `tests/Math/PackedTypesTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add `TFloatPacker<ExponentBits, MantissaBits, Round>` with finite positive float encode/decode behavior shaped after UE's `FloatPacker.h`.
- [x] Add reusable helpers for R11G11B10 and RGB9E5 shared-exponent packing.
- [x] Add `PackedFloat3R11G11B10`, `PackedFloat3RGB9E5`, and `PackedRGBA8SNorm`.
- [x] Preserve the existing packed type ABI and names by adding new types instead of rewriting old ones.
- [x] Add tests for zero, saturation, round-to-nearest behavior, representative HDR colors, shared exponent stability, signed normalized endpoints, and decode tolerances.

## Task 3: P1 RenderCore Packed Normal Surface

**Files:**
- `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`
- `tests/Math/PackedTypesTests.cpp`

- [x] Add UE-shaped aliases/types for packed normals: `PackedNormal`, `PackedRGB10A2N`, and `PackedRGBA16N`.
- [x] Support vector encode/decode helpers for signed normalized `[-1, 1]` channels.
- [x] Add tests for axis normals, diagonal normalization tolerance, alpha preservation, signed endpoint clamping, and round-trip decode.

## Task 4: P1 CPU DoubleFloat and Render-Relative Matrix Parity

**Files:**
- `engine/Runtime/Math/include/Ant/Math/DoubleFloat.h`
- `engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h`
- `tests/Math/DoubleFloatTests.cpp`
- `tests/Math/RenderRelativeMatrixTests.cpp`

- [x] Extend CPU DoubleFloat coverage from scalar/vector3 to vector2, vector4, matrix, and inverse matrix value types.
- [x] Add promote/demote helpers between float, double, vector, matrix, and DoubleFloat representations.
- [x] Add operation helpers aligned with UE terminology: add, subtract, multiply, reciprocal estimate-safe path, dot, length, normalize, transform position, and transform vector.
- [x] Extend render-relative helpers to build translated world-to-render and render-to-world matrix pairs with explicit origin handling.
- [x] Add tests for high/low split preservation, large-world vector arithmetic, matrix transform/demote behavior, inverse transform round trips, and render-origin translation.

## Task 5: P2 Shader DoubleFloat/LWC Include Seed

**Files:**
- `engine/Shaders/Private/DoubleFloat.ash`
- `engine/Shaders/Private/DoubleFloatOperations.ash`
- `engine/Shaders/Private/LargeWorldCoordinates.ash`
- `engine/Shaders/Private/LWCOperations.ash`
- `engine/Shaders/Private/WorldSpaceMath.ash`
- `tests/Math/ShaderMathIncludeTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add shader include files with CPU-mirrored struct/function names for scalar, vector2, vector3, vector4, and matrix DoubleFloat operations.
- [x] Add LWC promote/demote and render-relative conversion helpers using explicit pre-translation/origin terms.
- [x] Keep shader files dependency-light and standalone so future RenderCore integration can include them without pulling unrelated engine modules.
- [x] Use Ant-owned `.ash` naming for shader include/library files; reserve `.asf` for future shader entry/source files.
- [x] Add static tests that verify expected shader files exist and expose the core function names.

## Task 6: Final Gap Review and Verification

**Files:**
- `docs/superpowers/plans/2026-05-20-ue-color-packed-lwc-parity.md`

- [x] Build `AntMathTests` with `windows-vs2026-debug`.
- [x] Run `ctest --test-dir out\build\windows-vs2026 -C Debug -R AntMathTests --output-on-failure`.
- [x] Run `git diff --check`.
- [x] Re-check this Color/Packed/Render LWC direction against UE and record remaining gaps below.

## Expected Remaining UE Gap After This Landing

- `ColorList` now has a useful stable subset, but UE's full named-color table, global `GColorList`, logging helpers, and complete editor/debug surface are still larger.
- Color utilities now cover HSV, HSV lerp, color temperature, RGBE, hex, random, red-to-green, and 10:10:10:2 requantization. UE still has more packed order helpers, gamma-space variants, `WithAlpha`, luminance/desaturate helpers, and string/export conveniences.
- Packed float/vector support now covers the first R11G11B10, RGB9E5, signed RGBA8, normal, RGB10A2N, and RGBA16N parity layer. UE still has exact serialization layout concerns, deprecated compatibility paths, and platform/RenderCore-specific aliases.
- CPU DoubleFloat now has scalar, vector2/3/4, matrix, inverse matrix, and render-relative pair seeds. UE's C++ `FDF*` is primarily a high/low float GPU upload representation, while Ant still keeps a double-double scalar core; a future pass should split or alias those surfaces more explicitly if renderer upload ABI requires it.
- Shader DoubleFloat/LWC files are now parity seeds with matching names and core operations. UE's full shader side still has many more fast/precise variants, FLWC/FWS backend switches, tile normalization, primitive/material integration, and renderer data plumbing.

## Verification Results

- `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests --config Debug` passed.
- `G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --test-dir out\build\windows-vs2026 -C Debug -R AntMathTests --output-on-failure` passed: 1/1 `AntMathTests`, 0 failures.
- `git diff --check` passed with only Git's existing CRLF conversion warnings for touched text files.
