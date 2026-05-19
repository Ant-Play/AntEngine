# UE Math LWC Ecosystem Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Move Ant Math from a template core with float defaults to a UE-like LWC ecosystem with double world-space defaults, explicit float render-space aliases, templated bounds/geometry wrappers, centralized precision casts, and render-relative/DoubleFloat integration.

**Architecture:** Keep `T*<T>` types as the single implementation path. Public unsuffixed math aliases become world-space double aliases, while `*f` names mark render-space float explicitly. All double-to-float paths must use centralized narrowing helpers instead of scattered `static_cast<float>`.

**Tech Stack:** C++20 headers in `engine/Runtime/Math`, Catch2 tests under `tests/Math`, CMake preset `windows-vs2026`, CMake executable `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe`.

---

## File Structure

- Modify `engine/Runtime/Math/include/Ant/Math/RealTypes.h` for `WorldReal`, `RenderReal`, and finite/range scalar helpers.
- Modify `engine/Runtime/Math/include/Ant/Math/MathFwd.h` to be the central UE-style public alias surface.
- Modify `Vector.h`, `Matrix.h`, `Quaternion.h`, `Rotator.h`, `Transform.h`, and `Geometry.h` so unsuffixed aliases are double and explicit `*f`/`*d` aliases remain available.
- Modify `Bounds.h` to add `TBox2<T>` and `TBoxSphereBounds<T, TExtent>`.
- Modify `AdvancedGeometry.h`, `GeometryQueries.h`, `MatrixTypes.h`, and `TransformCalculus.h` so their public types and helpers are scalar-parametric.
- Modify `PrecisionCast.h` to cover all scalar-parametric math families and checked/clamped real-to-float narrowing.
- Modify `DoubleFloat.h` and `RenderRelativeMatrix.h` to use explicit world/render aliases and propagate narrowing failures.
- Update existing tests and add focused tests in `tests/Math`.

---

### Task 1: LWC Alias And Default Precision

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/RealTypes.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MathFwd.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Vector.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Matrix.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Quaternion.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Rotator.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Transform.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Geometry.h`
- Test: `tests/Math/TemplateTypeSystemTests.cpp`
- Test: `tests/Math/MathFwdTests.cpp`

- [x] **Step 1: Update tests for double defaults**

Assert that `Vector3`, `Matrix4x4`, `Quaternion`, `Rotator`, `Transform`, `Ray`, `Plane`, `Sphere`, and `Box` expose `FReal = double`, while their `*f` aliases expose `float`.

- [x] **Step 2: Add LWC scalar aliases**

Add `using WorldReal = double;` and `using RenderReal = float;` in `RealTypes.h`.

- [x] **Step 3: Flip unsuffixed aliases to world defaults**

Change unsuffixed aliases from `float` to `WorldReal`. Keep `Vector3f`, `Vector3d`, `Matrix4x4f`, `Matrix4x4d`, `Quaternionf`, `Quaterniond`, `Transform3f`, `Transform3d`, and matching geometry aliases.

- [x] **Step 4: Add UE-style compatibility aliases**

In `MathFwd.h`, expose `FVector`, `FVector2D`, `FVector4`, `FQuat`, `FMatrix`, `FPlane`, `FTransform`, `FSphere`, `FBox`, `FRotator`, `FRay`, plus explicit `FVector3f/FVector3d`, `FMatrix44f/FMatrix44d`, `FTransform3f/FTransform3d`, `FBox3f/FBox3d`, `FSphere3f/FSphere3d`, `FPlane4f/FPlane4d`, and `FRay3f/FRay3d`.

- [x] **Step 5: Verify**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: build succeeds and 8/8 tests pass.

### Task 2: Templated Bounds

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Bounds.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MathFwd.h`
- Test: `tests/Math/BoundsTests.cpp`

- [x] **Step 1: Add failing bounds tests**

Add tests for `TBox2<double>`, `TBox2<float>`, `TBoxSphereBounds<double>`, `TBoxSphereBounds<float>`, and `TBoxSphereBounds<double, float>`.

- [x] **Step 2: Implement `TBox2<T>`**

Replace the fixed `Box2D` implementation with `template <SupportedReal T> class TBox2` using `TVector2<T>` and `T` for expansion amount.

- [x] **Step 3: Implement `TBoxSphereBounds<T, TExtent>`**

Represent origin as `TVector3<T>`, box extent as `TVector3<TExtent>`, and sphere radius as `TExtent`. Provide constructors from origin/extent/radius, `TBox<T>`, and `TSphere<T>`.

- [x] **Step 4: Add aliases**

Expose `Box2D`, `Box2Df`, `Box2Dd`, `BoxSphereBounds`, `BoxSphereBounds3f`, `BoxSphereBounds3d`, and `CompactBoxSphereBounds3d`.

- [x] **Step 5: Verify**

Run `AntMathTests.exe` through ctest and ensure all bounds tests pass.

### Task 3: Geometry, Query, Matrix, And Transform Wrappers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/AdvancedGeometry.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/GeometryQueries.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MatrixTypes.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/TransformCalculus.h`
- Test: `tests/Math/AdvancedGeometryTests.cpp`
- Test: `tests/Math/GeometryQueriesTests.cpp`
- Test: `tests/Math/MatrixTypesTests.cpp`
- Test: `tests/Math/TransformCalculusTests.cpp`

- [x] **Step 1: Template advanced geometry types**

Add `TLineSegment<T>`, `TTriangle<T>`, `TCapsule<T>`, and `TOrientedBox<T>`. Keep unsuffixed aliases as double and add `*f`/`*d`.

- [x] **Step 2: Template query results and helpers**

Convert distance/time/point result values from fixed `float`/`Vector3` to `T`/`TVector3<T>` while keeping current function names usable through aliases or template deduction.

- [x] **Step 3: Template matrix wrappers**

Convert translation/scale/rotation/projection matrix wrapper classes to `T*Matrix<T>` with double defaults and explicit float aliases.

- [x] **Step 4: Template transform calculus wrappers**

Convert transform calculus wrappers to `T*Transform3<T>` using `TVector3<T>`, `TQuat<T>`, and `TTransform<T>`.

- [x] **Step 5: Verify**

Run `AntMathTests.exe` and then full ctest. Existing float tests should continue through explicit `*f` aliases; new double tests should cover the default aliases.

### Task 4: PrecisionCast And Narrowing

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/PrecisionCast.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/RealTypes.h`
- Test: `tests/Math/PrecisionCastTests.cpp`

- [x] **Step 1: Add narrowing tests**

Cover successful scalar narrowing, out-of-range failure, clamping to float max, NaN/Inf failure, and object casts for vectors, matrices, quats, rotators, transforms, rays, planes, spheres, boxes, 2D boxes, and box-sphere bounds.

- [x] **Step 2: Add scalar narrowing helpers**

Implement `TryRealToFloat(double, float&)`, `RealToFloatChecked(double)`, and `RealToFloatClamped(double)`.

- [x] **Step 3: Extend object cast helpers**

Add `CastMatrix3x3`, `CastQuat`, `CastRotator`, `CastTransform`, `CastRay`, `CastPlane`, `CastSphere`, `CastBox`, `CastBox2`, and `CastBoxSphereBounds`.

- [x] **Step 4: Update convenience names**

Add `To*D` and `To*F` helpers for every covered public math family.

- [x] **Step 5: Verify**

Run `AntMathTests.exe` and full ctest.

### Task 5: DoubleFloat And RenderRelative Integration

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/DoubleFloat.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h`
- Test: `tests/Math/DoubleFloatTests.cpp`
- Test: `tests/Math/RenderRelativeMatrixTests.cpp`

- [ ] **Step 1: Add DoubleFloat interop tests**

Cover `FromVector3d`, `ToVector3d`, and explicit `ToVector3f` behavior.

- [ ] **Step 2: Add render-relative vector/transform tests**

Cover `TryMakeRenderRelativeVector`, `TryMakeRenderRelativeMatrix`, and `TryMakeRenderRelativeTransform`, including a value that cannot be narrowed safely.

- [ ] **Step 3: Implement DoubleFloat world/render interop**

Use `Vector3d` for world-space methods and `Vector3f` for explicit render-space methods.

- [ ] **Step 4: Implement render-relative helpers**

Return `bool` from `Try*` helpers and route all narrowing through `PrecisionCast`.

- [ ] **Step 5: Verify final branch**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: configure succeeds, build succeeds, and 8/8 tests pass.

---

## Final Review Checklist

- [ ] Unsuffixed public math aliases are double world-space aliases.
- [ ] Float render-space paths use explicit `*f` aliases.
- [ ] Bounds, advanced geometry, queries, matrix wrappers, and transform calculus are scalar-parametric.
- [ ] Double-to-float conversion is searchable through `PrecisionCast.h`.
- [ ] DoubleFloat and render-relative helpers use explicit world/render naming.
- [ ] `ctest --preset windows-vs2026-debug --output-on-failure` passes.
