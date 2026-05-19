# UE Math FMath Gap Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the remaining UE Math gaps recorded after the FMath richness pass, with priority on UE-like RandomStream, Sobol spatial sampling, scalar utilities, typed interpolation, Rotator helpers, and common vector-adjacent utilities.

**Architecture:** Continue the existing header-only Math style. Keep scalar helpers in `MathCommon.h`, stream random helpers in `Random.h`, Sobol helpers in `LowDiscrepancy.h`, Rotator declarations in `Rotator.h` with quaternion-dependent definitions in `Quaternion.h`, and typed interpolation in a new `MathInterpolation.h` included by `Math.h`.

**Tech Stack:** C++20, Ant Runtime Math static library, Catch2 tests, CMake preset `windows-vs2026`, CMake 4.3.2 from `G:\cmake-4.3.2-windows-x86_64\bin`.

---

## File Structure

- Modify `engine/Runtime/Math/include/Ant/Math/Random.h`: add UE-style `Initialize`, `Reset`, seed accessors, `RandHelper64`, and free global random wrappers.
- Modify `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`: add Sobol cell-aware 2D/3D helpers and GPU spatial seed helper.
- Modify `engine/Runtime/Math/include/Ant/Math/MathCommon.h`: add `GridSnap`, `IsPowerOfTwo`, `SinCos`, `FastAsin`, `Log2`, quantize helpers, infinity-direction rounding, weighted moving averages, and spring damper smoothing.
- Create `engine/Runtime/Math/include/Ant/Math/MathInterpolation.h`: add UE-style typed interpolation helpers for vectors, rotators, quaternions, and colors.
- Modify `engine/Runtime/Math/include/Ant/Math/Rotator.h` and `Quaternion.h`: add UE-style Rotator normalization, orientation, vector, quaternion, Euler, rotate/unrotate, NaN, MakeFromEuler, and SetClosestToMe helpers.
- Modify `engine/Runtime/Math/include/Ant/Math/Vector.h`: add common vector-adjacent helpers for grid snap, cube bounds, reciprocal, mirror, spherical, heading, and orientation conversion.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h` and `engine/Runtime/Math/CMakeLists.txt`: expose new interpolation header.
- Modify `tests/CMakeLists.txt`: add new test files.

---

### Task 1: RandomStream UE-Like Surface

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Random.h`
- Test: `tests/Math/RandomStreamParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `Initialize`, `Reset`, `GetInitialSeed`, `GetCurrentSeed`
- `RandHelper64`
- free `Rand`, `FRand`, `RandRange`, `FRandRange`, `RandBool`, `VRand`, `VRandCone`, `RandPointInCircle`, `RandPointInBox`

- [x] **Step 2: Verify RED**

Run: `& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug`
Expected: missing random parity APIs.

- [x] **Step 3: Implement**

Use deterministic `RandomStream` state for member APIs. Free global wrappers use a namespace-local thread-local stream.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add ue-style random stream parity`

---

### Task 2: Sobol Spatial Cell Helpers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/LowDiscrepancy.h`
- Test: `tests/Math/SobolSpatialTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `SobolCell2D(index, cellBits, IntPoint cell, IntPoint seed)`
- `NextSobolCell2D(index, cellBits, previousValue)`
- `SobolCell3D(index, cellBits, IntVector3 cell, IntVector3 seed)`
- `NextSobolCell3D(index, cellBits, previousValue)`
- `ComputeSobolGPUSpatialSeed(x, y, index)`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing Sobol spatial APIs.

- [x] **Step 3: Implement**

Use existing Sobol direction generation plus cell/seed scrambling. Clamp `cellBits` to `MaxSobolCell2DBits`/`MaxSobolCell3DBits` and keep results in `[0, 1)`.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add sobol spatial helpers`

---

### Task 3: Broader Scalar Utility Helpers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/MathCommon.h`
- Test: `tests/Math/MathScalarParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `GridSnap`, `IsPowerOfTwo`, `SinCos`, `FastAsin`, `Log2`
- `Quantize8UnsignedByte`, `Quantize8SignedByte`
- `RoundToNegativeInfinity`, `RoundToPositiveInfinity`
- `WeightedMovingAverage`, `DynamicWeightedMovingAverage`, `SpringDamper`, `SpringDamperSmoothing`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing scalar parity APIs.

- [x] **Step 3: Implement**

Keep helpers template-friendly and constexpr where possible. Use `std::sin`, `std::cos`, `std::asin`, `std::log`, `std::exp`, `std::floor`, and `std::ceil`.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add fmath scalar parity helpers`

---

### Task 4: Typed Interpolation Helpers

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/MathInterpolation.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Test: `tests/Math/TypedInterpolationTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `CubicCRSplineInterp` and `CubicCRSplineInterpSafe`
- `VInterpTo`, `VInterpConstantTo`
- `Vector2DInterpTo`, `Vector2DInterpConstantTo`
- `RInterpTo`, `RInterpConstantTo`
- `QInterpTo`, `QInterpConstantTo`
- `CInterpTo`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing typed interpolation APIs.

- [x] **Step 3: Implement**

Use existing scalar `FInterpTo`/`FInterpConstantTo`, angle helpers, vector arithmetic, quaternion `Slerp`, and `LinearColor::Lerp`.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add typed fmath interpolation helpers`

---

### Task 5: Rotator And Vector Adjacent Helpers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Rotator.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Quaternion.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Vector.h`
- Test: `tests/Math/RotatorParityTests.cpp`
- Test: `tests/Math/VectorParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- Rotator: `GetNormalized`, `GetDenormalized`, `Normalize`, `Equals`, `EqualsOrientation`, `Quaternion`, `Vector`, `Euler`, `RotateVector`, `UnrotateVector`, `ContainsNaN`, `MakeFromEuler`, `SetClosestToMe`
- Vector: `GridSnap`, `BoundToCube`, `Reciprocal`, `MirrorByVector`, `CosineAngle2D`, `UnitCartesianToSpherical`, `HeadingAngle`, `ToOrientationRotator`, `ToOrientationQuat`

- [x] **Step 2: Verify RED**

Run the Debug build. Expected: missing rotator/vector parity APIs.

- [x] **Step 3: Implement**

Avoid broad rewrites. Add methods directly to the template classes and define quaternion-dependent Rotator methods after `TQuat<T>` is defined.

- [x] **Step 4: Verify GREEN**

Run the Debug build and `AntMathTests.exe`.

- [x] **Step 5: Commit**

Commit message: `feat: add rotator and vector parity helpers`

---

### Task 6: Final Verification And Gap Review

**Files:**
- Modify: `docs/superpowers/plans/2026-05-19-ue-math-fmath-gap-parity.md`

- [x] **Step 1: Run full verification**

Run:
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026`
`& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug`
`& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure`
`git diff --check`

- [x] **Step 2: Re-check UE/Ant gap**

Compare against UE `UnrealMathUtility.h`, `RandomStream.h`, `Sobol.h`, `Rotator.h`, `Vector.h`, `Quat.h`, and Ant headers.

- [x] **Step 3: Commit notes**

Commit message: `docs: record fmath gap parity review`

---

## Baseline

- Configure passed in `G:\AntEngine\.worktrees\ue-math-fmath-gap-parity`.
- Build passed with existing C4244 warnings in ConvexHull/SH/Quaternion tests.
- `ctest --preset windows-vs2026-debug --output-on-failure` passed `8/8`.

## Final Gap Notes

- [x] This pass closes the planned 1-5 FMath richness gaps at API-contract level:
  - Random stream lifecycle/global wrappers and vector/box/circle random helpers.
  - Sobol cell-aware 2D/3D helpers plus UE GPU spatial seed constants.
  - Scalar helpers for grid snap, power-of-two checks, trigonometry/log, quantization, infinity-direction rounding, moving averages, and spring damping.
  - Typed interpolation for scalar spline, vectors, rotators, quaternions, and linear colors.
  - Rotator and vector adjacent helpers for orientation, Euler conversion, mirror, spherical, heading, snapping, cube bounds, and reciprocal.
- Remaining UE Math differences after this pass:
  - Sobol sequences are not bit-exact with UE tables except the GPU spatial seed constants. Ant still uses generated/hash-based direction numbers instead of UE's full direction/gray/cell tables.
  - RandomStream is API-compatible at lifecycle/range level, but not bit-exact with UE's `FRandomStream` algorithm or signed 32-bit seed model. Ant keeps its PCG-style 64-bit stream.
  - `GenerateNewSeed` is deterministic from the stream state, while UE sources from global random state.
  - Spring damper helpers are scalar/arithmetic-first. UE's templates also work naturally with math types that support scalar-left multiplication; Ant vector operators are still narrower.
  - Vector parity is still partial: no plane mirror, projection helpers, axis creation, basis builders, `Rotation()` alias, or full `FVector` static utility surface.
  - Rotator parity is still partial: no full UE serialization/string/compact axis APIs, no matrix-based construction family, and orientation equality is quaternion-tolerance based rather than UE's exact diagnostic surface.
  - Quaternion parity remains a broader future area: no `FindBetween*`, log/exp, squad, error metrics, shortest-arc enforcement, swing/twist, or full UE construction/interpolation set.
  - FMath still has long-tail helpers outside this pass, including formatting, CRC/hash utilities, full trig approximation variants, additional curve/easing helpers, and platform-specific integer/bit operations.
