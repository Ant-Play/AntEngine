# UE Math FMath Richness Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the current Ant-vs-UE FMath richness gap for interpolation/easing, angle wrapping, random sampling/noise, scalar integer/round/compare helpers, and broader low-discrepancy sampling.

**Architecture:** Keep the existing UE-like template/LWC type system intact and add focused, header-only utility surfaces. Put scalar interpolation and numeric helpers in `MathCommon.h`, angle helpers in a new `Angle.h`, Perlin noise in a new `Noise.h`, random geometry helpers in `Random.h`, and Sobol extensions in `LowDiscrepancy.h`.

**Tech Stack:** C++20, Ant Runtime Math static library, Catch2 tests, CMake preset `windows-vs2026`, CMake 4.3.2 from `G:\cmake-4.3.2-windows-x86_64\bin`.

---

## File Structure

- Modify `engine/Runtime/Math/include/Ant/Math/MathCommon.h`: UE-style range mapping, interpolation/easing, smoothing, rounding, GCD/LCM, ULP comparisons, scalar selectors.
- Create `engine/Runtime/Math/include/Ant/Math/Angle.h`: `Wrap`, `WrapExclusive`, `UnwindDegrees/Radians`, `FindDeltaAngleDegrees/Radians`, `ClampAngle`, `FixedTurn`.
- Modify `engine/Runtime/Math/include/Ant/Math/Rotator.h`: expose `ClampAxis`, `NormalizeAxis`, and `Normalized`.
- Modify `engine/Runtime/Math/include/Ant/Math/Random.h`: add deterministic stream aliases and vector sampling helpers: `FRand`, `RandRange`, `GetUnitVector`, `VRand`, `VRandCone`, `RandPointInCircle`, `RandPointInBox`.
- Create `engine/Runtime/Math/include/Ant/Math/Noise.h`: deterministic improved Perlin 1D/2D/3D.
- Modify `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`: add multi-dimensional Sobol evaluation and incremental helper.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h` and `engine/Runtime/Math/CMakeLists.txt`: include new headers.
- Modify `tests/CMakeLists.txt`: add new tests.
- Add tests:
  - `tests/Math/FMathInterpolationTests.cpp`
  - `tests/Math/AngleMathTests.cpp`
  - `tests/Math/RandomSamplingTests.cpp`
  - `tests/Math/NoiseTests.cpp`
  - `tests/Math/MathScalarUtilityTests.cpp`

---

### Task 1: Interpolation, Easing, And Range Mapping

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/MathCommon.h`
- Test: `tests/Math/FMathInterpolationTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `GetRangePct`, `GetRangePctClamped`
- `GetRangeValue`, `GetMappedRangeValueUnclamped`, `GetMappedRangeValueClamped`
- `LerpStable`, `BiLerp`, `CubicInterp`, `CubicInterpDerivative`, `CubicInterpSecondDerivative`
- `InterpEaseIn/Out/InOut`, `InterpStep`, `InterpSin*`, `InterpExpo*`, `InterpCircular*`
- `FInterpConstantTo`, `FInterpTo`, `SmoothStep`, `ExponentialSmoothingApprox`

- [x] **Step 2: Verify RED**

Run:
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug`

Expected: compile failure because the new APIs do not exist.

- [x] **Step 3: Implement**

Implement constexpr/template helpers in `MathCommon.h`, preserving existing names and behavior.

- [x] **Step 4: Verify GREEN**

Run:
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug`
`& 'G:\AntEngine\.worktrees\ue-math-fmath-richness\out\build\windows-vs2026\tests\Debug\AntMathTests.exe'`

- [x] **Step 5: Commit**

Commit message: `feat: add fmath interpolation utilities`

---

### Task 2: Angle Wrapping And Rotator Helpers

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/Angle.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Rotator.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Test: `tests/Math/AngleMathTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `Wrap` and `WrapExclusive`
- `UnwindDegrees`, `UnwindRadians`
- `FindDeltaAngleDegrees`, `FindDeltaAngleRadians`
- `ClampAngle`, `FixedTurn`
- `TRotator<T>::ClampAxis`, `NormalizeAxis`, `Normalized`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing `Angle.h` APIs and rotator methods.

- [x] **Step 3: Implement**

Use UE-compatible semantics where possible: degrees unwind to `[-180, 180]`, radians unwind to `[-Pi, Pi]`, axis normalization to `[0, 360)`, and `FixedTurn` moves along shortest angular delta.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add fmath angle helpers`

---

### Task 3: Random Geometry Sampling

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Random.h`
- Test: `tests/Math/RandomSamplingTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add deterministic tests for:
- `FRand`, `RandRange`, `FRandRange`, `RandBool`
- `GetUnitVector`, `VRand`
- `VRandCone(dir, halfAngle)`
- `VRandCone(dir, horizontalHalfAngle, verticalHalfAngle)`
- `RandPointInCircle`, `RandPointInBox`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing random sampling APIs.

- [x] **Step 3: Implement**

Extend `RandomStream` with UE-style names and helper methods. Use deterministic stream state; avoid global random state for this pass.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add fmath random sampling`

---

### Task 4: Noise And Scalar Utility Completion

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/Noise.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `engine/Runtime/Math/include/Ant/Math/MathCommon.h`
- Test: `tests/Math/NoiseTests.cpp`
- Test: `tests/Math/MathScalarUtilityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `PerlinNoise1D`, `PerlinNoise2D`, `PerlinNoise3D`
- repeatability and `[-1, 1]` range
- `GreatestCommonDivisor`, `LeastCommonMultiplier`
- `Square`, `Cube`, `DivideAndRoundUp/Down/Nearest`
- `RoundHalfToEven`, `RoundHalfFromZero`, `RoundHalfToZero`, `RoundFromZero`, `RoundToZero`
- `IsWithin`, `IsWithinInclusive`, `IsNearlyEqualByULP`, `FloatSelect`, `Sign`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing noise and scalar utility APIs.

- [x] **Step 3: Implement**

Implement deterministic improved Perlin noise and scalar helpers in the existing header-only style.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add noise and scalar utility helpers`

---

### Task 5: Broader Low-Discrepancy Sampling

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`
- Test: `tests/Math/LowDiscrepancyTests.cpp`

- [x] **Step 1: Write failing tests**

Extend tests for:
- `Sobol(index, dimension)` for dimensions 0-15
- `Sobol2D(index, seedX, seedY)`
- `Sobol3D(index, seedX, seedY, seedZ)`
- `NextSobol(index, dimension, previousValue)`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing new Sobol APIs.

- [x] **Step 3: Implement**

Add compact direction-number support for dimensions 0-15 and seeded 2D/3D helpers.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: expand fmath low discrepancy sampling`

---

### Task 6: Final Verification And Gap Re-Research

**Files:**
- Modify: `docs/superpowers/plans/2026-05-19-ue-math-fmath-richness.md`

- [x] **Step 1: Run full verification**

Run:
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026`
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug`
`& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure`

- [x] **Step 2: Re-research UE/Ant gap**

Compare the implemented API against UE `UnrealMathUtility.h`, `RandomStream.h`, `Halton.h`, `Sobol.h`, and Ant headers. Record remaining gaps in this plan under "Post-Implementation Gap Notes".

- [x] **Step 3: Commit notes if changed**

Commit message: `docs: record fmath richness gap review`

---

## Post-Implementation Gap Notes

- [x] Full verification passed after Tasks 1-5:
  - Configure: `cmake --preset windows-vs2026`
  - Build: `cmake --build --preset windows-vs2026-debug`
  - Tests: `ctest --preset windows-vs2026-debug --output-on-failure` reported `100% tests passed, 0 tests failed out of 8`
  - Hygiene: `git diff --check` passed

### Closed In This Pass

- Scalar interpolation/easing/range mapping now covers the planned FMath-style `GetRangePct*`, mapped ranges, stable lerp, bilerp, cubic Hermite and derivatives, easing families, step interpolation, `FInterpTo`, `FInterpConstantTo`, `SmoothStep`, and exponential smoothing.
- Angle wrapping now covers generic wrap helpers, degree/radian unwind, delta angle, clamp angle, fixed turn, and `TRotator<T>` axis normalization helpers.
- Deterministic random streams now expose UE-style scalar aliases and geometry sampling for unit vectors, cone vectors, circle points, and box points.
- Noise and scalar utilities now cover Perlin 1D/2D/3D, GCD/LCM, square/cube, integer divide-and-round helpers, explicit half rounding modes, range predicates, ULP comparisons, float select, and sign.
- Low-discrepancy helpers now cover `Sobol(index, dimension)` for dimensions 0-15, seeded 2D/3D wrappers, and `NextSobol`.

### Remaining Gaps Against UE Math

**P0**
- `RandomStream` still lacks UE naming/behavior parity for `Initialize`, `Reset`, `GenerateNewSeed`, `GetInitialSeed`, `GetCurrentSeed`, and `RandHelper64`. Ant has nearby `Seed`, `InitialSeed`, and `State`, but the UE-like surface is incomplete.
- Sobol support still lacks UE's cell-aware `FSobol::Evaluate/Next` overloads for 2D/3D cells and `ComputeGPUSpatialSeed`. Ant now has dimensional/seeded Sobol, but not UE's full spatial cell tables.
- Some new helpers are semantic equivalents rather than bit-for-bit UE implementations: `PerlinNoise*` is deterministic and bounded but not proven UE-identical, and Sobol dimensions above the existing 2D base use compact generated direction bits instead of UE's table data.

**P1**
- Typed interpolation remains shallow compared with UE: missing `CubicCRSplineInterp`, `CubicCRSplineInterpSafe`, `VInterpTo/ConstantTo`, `Vector2DInterpTo/ConstantTo`, `RInterpTo/ConstantTo`, `QInterpTo/ConstantTo`, `CInterpTo`, and rotator/vector/color-specific overload behavior.
- `TRotator<T>` still lacks several UE-style convenience and equivalence APIs: `GetNormalized`, `GetDenormalized`, mutating `Normalize`, angular-equivalence `Equals`, `EqualsOrientation`, `Quaternion`, `Vector`, `Euler`, `RotateVector`, `UnrotateVector`, `ContainsNaN`, `MakeFromEuler`, and `SetClosestToMe`.

**P2**
- Broader `UnrealMathUtility.h` scalar coverage is still incomplete: `GridSnap`, `IsPowerOfTwo`, `SinCos`, `FastAsin`, `Log2`, `Quantize8UnsignedByte`, `Quantize8SignedByte`, `RoundToNegativeInfinity/PositiveInfinity`, moving averages, and spring damping helpers are not yet in Ant's FMath-like surface.
- Global `FMath` random functions remain intentionally absent; this pass focused on deterministic `RandomStream`.
- Vector-adjacent utility parity remains a later area: UE has helpers such as vector grid snap, cube bounds, reciprocals, mirror-by-vector/plane, orientation conversion, spherical conversion, and heading helpers outside this pass's FMath richness scope.
