# UE Math Parity Next Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the next high-value UE 5.7 Math parity gaps in AntEngine without turning Core Math into an unused source-compatibility shell.

**Architecture:** Keep Core Math clean-room and dependency-light. Add UE-shaped public conveniences where they fit Ant's existing template-first math spine, move broader geometry work through GeometryCore, and defer serialization/editor/network hooks until real engine consumers need them.

**Tech Stack:** C++20, MSVC 19.51 / VS2026, Catch2 Math tests, CMake preset `windows-vs2026`, UE reference checkout at `D:\Epic\ue5\UE_5.7`.

---

## Current Baseline

- Ant Core Math public headers live in `engine/Runtime/Core/Public/Math`.
- `WorldReal` is `double` and `RenderReal` is `float`; unsuffixed core spatial aliases are double-backed.
- Core spatial math is template-first for `TVector*`, `TMatrix*`, `TQuat`, `TRotator`, `TTransform`, `TRay`, `TPlane`, `TSphere`, `TBox`, `TBox2`, and `TBoxSphereBounds`.
- Historical `DoubleMath.h`, `DoubleVector*`, and `DoubleMatrix*` compatibility types are gone from live engine and test code.
- UE 5.7 still has broader public shape around int aliases, 2D transform calculus, matrix-builder families, API synonyms/depth, platform SIMD, and serialization/editor/network integration.

## File Map

- Modify `engine/Runtime/Core/Public/Math/MathFwd.h`: include the Ant-owned integer vector surface without adding new `F*` aliases.
- Modify `engine/Runtime/Core/Public/Math/IntVector.h`: promote concrete int types to template-backed aliases and expose Ant-style fixed-width names.
- Modify `engine/Runtime/Core/Public/Math/Math.h`: include new public headers when added.
- Create `engine/Runtime/Core/Public/Math/TransformCalculus2D.h`: add 2D scale/shear/rotation/matrix/transform calculus.
- Modify `engine/Runtime/Core/Public/Math/MatrixTypes.h`: add missing named matrix builder families that fit current row-vector semantics.
- Modify `engine/Runtime/Core/Public/Math/Vector.h`, `Quaternion.h`, `Rotator.h`, `Transform.h`, `Geometry.h`, and `Bounds.h`: add UE-style API synonyms and depth in focused passes.
- Modify `docs/architecture/math.md`: keep the delivered-surface and known-gap sections current.
- Add or modify tests under `tests/Math`.

## Task 1: MathFwd Int Include Bridge And Doc Correction

**Files:**
- Modify: `tests/Math/MathFwdTests.cpp`
- Modify: `engine/Runtime/Core/Public/Math/MathFwd.h`
- Modify: `docs/architecture/math.md`

- [x] **Step 1: Write the failing alias test**

Add checks in `tests/Math/MathFwdTests.cpp` that `MathFwd.h` exposes Ant-style integer names through its public include set:

```cpp
TEST_CASE("MathFwd exposes Ant-style integer aliases", "[Math][MathFwd][Int]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Point, Ant::Math::IntPoint>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Rect, Ant::Math::IntRect>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Vector, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Vector2, Ant::Math::IntVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Vector3, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Vector4, Ant::Math::IntVector4>);
}
```

- [x] **Step 2: Verify RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: compile fails because `Int32Point`, `Int32Rect`, and `Int32Vector*` are not declared in `Ant::Math`.

- [x] **Step 3: Add the minimal include bridge**

Update `engine/Runtime/Core/Public/Math/MathFwd.h` so it includes `Math/IntVector.h`. Define the fixed-width integer aliases in `IntVector.h`, not as new `F*` aliases:

```cpp
using Int32Point = TIntPoint<std::int32_t>;
using Int32Rect = TIntRect<std::int32_t>;
using Int32Vector2 = TIntVector2<std::int32_t>;
using Int32Vector3 = TIntVector3<std::int32_t>;
using Int32Vector4 = TIntVector4<std::int32_t>;
using Int32Vector = Int32Vector3;
```

Do not add new `FInt*` or `FUint*` aliases. Existing older `FVector`-style aliases remain compatibility surface, but new Ant-owned types should follow the `PascalCase` style from `docs/architecture/coding-style.md`.

- [x] **Step 4: Correct the stale architecture wording**

In `docs/architecture/math.md`, replace the sentence that says unsuffixed public names remain float aliases with wording that matches live code:

```markdown
Unsuffixed public names now follow the large-world default: `Vector3`,
`Matrix4x4`, `Quaternion`, `Rotator`, `Transform`, `Ray`, `Plane`,
`Sphere`, and `Box` are `WorldReal` aliases, and `WorldReal` is currently
`double`. Precision-specific aliases remain available for both float and
double, such as `Vector3f`, `Vector3d`, `Matrix4x4f`, `Matrix4x4d`,
`Quaternionf`, `Quaterniond`, `Transform3f`, and `Transform3d`.
```

- [x] **Step 5: Verify GREEN**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Expected: build succeeds and `AntMathTests` passes.

- [x] **Step 6: Commit**

```powershell
git add tests/Math/MathFwdTests.cpp engine/Runtime/Core/Public/Math/MathFwd.h docs/architecture/math.md docs/superpowers/plans/2026-05-21-ue-math-parity-next.md
git commit -m "feat: add math fwd int aliases"
```

## Task 2: Template-Backed Integer Coordinate Types

**Files:**
- Modify: `engine/Runtime/Core/Public/Math/IntVector.h`
- Modify: `engine/Runtime/Core/Public/Math/MathFwd.h`
- Modify: `tests/Math/IntVectorTests.cpp`
- Modify: `tests/Math/MathFwdTests.cpp`

- [x] **Step 1: Write failing type-surface tests**

Add compile-time checks for the UE-style template names and Ant-style signed/unsigned aliases:

```cpp
STATIC_CHECK(std::is_same_v<Ant::Math::TIntPoint<std::int32_t>, Ant::Math::IntPoint>);
STATIC_CHECK(std::is_same_v<Ant::Math::TIntRect<std::int32_t>, Ant::Math::IntRect>);
STATIC_CHECK(std::is_same_v<Ant::Math::TIntVector3<std::int32_t>, Ant::Math::IntVector3>);
STATIC_CHECK(std::is_same_v<Ant::Math::Int64Vector3, Ant::Math::TIntVector3<std::int64_t>>);
STATIC_CHECK(std::is_same_v<Ant::Math::Uint32Vector3, Ant::Math::TIntVector3<std::uint32_t>>);
STATIC_CHECK(std::is_same_v<Ant::Math::Uint64Vector3, Ant::Math::TIntVector3<std::uint64_t>>);
```

- [x] **Step 2: Verify RED**

Run the `AntMathTests` build target. Expected: compile fails on missing `TInt*`, `Int64*`, and `Uint*` names.

- [x] **Step 3: Promote concrete int types to templates**

Refactor `IntPoint`, `IntRect`, and `IntVector2/3/4` so the implementation classes are `TIntPoint<IntType>`, `TIntRect<IntType>`, and `TIntVector2/3/4<IntType>`. Keep current `int` aliases:

```cpp
using IntPoint = TIntPoint<std::int32_t>;
using IntRect = TIntRect<std::int32_t>;
using IntVector2 = TIntVector2<std::int32_t>;
using IntVector3 = TIntVector3<std::int32_t>;
using IntVector4 = TIntVector4<std::int32_t>;
```

Use `std::numeric_limits<IntType>` inside the saturation helpers and constrain helper arithmetic to integral types.

- [x] **Step 4: Add full fixed-width integer aliases**

Expose `Int64Point`, `Uint32Point`, `Uint64Point`, `Int64Rect`, `Uint32Rect`, `Uint64Rect`, and the matching vector aliases in `IntVector.h`. Keep `MathFwd.h` as an include bridge for those names.

- [x] **Step 5: Verify GREEN**

Build and run `AntMathTests`. Expected: all existing integer tests still pass, and the new template alias tests pass.

- [x] **Step 6: Commit**

Commit only the int-template and alias changes.

## Task 3: 2D Transform Calculus Core

**Files:**
- Create: `engine/Runtime/Core/Public/Math/TransformCalculus2D.h`
- Modify: `engine/Runtime/Core/Public/Math/Math.h`
- Modify: `tests/CMakeLists.txt`
- Create: `tests/Math/TransformCalculus2DTests.cpp`

- [x] **Step 1: Write failing tests for the 2D public surface**

Cover `TScale2<T>`, `TShear2<T>`, `TQuat2<T>`, `TMatrix2x2<T>`, and `TTransform2<T>` with float/double aliases. Tests should assert scale, shear, rotation, matrix transform, inverse, and transform composition on `TVector2<T>`.

- [x] **Step 2: Verify RED**

Build `AntMathTests`. Expected: compile fails because `Math/TransformCalculus2D.h` and the `T*2` types do not exist.

- [x] **Step 3: Implement the minimal 2D calculus header**

Implement row-vector semantics to match the existing matrix/transform style. Keep the first pass small:

```cpp
template <SupportedReal T> class TScale2;
template <SupportedReal T> class TShear2;
template <SupportedReal T> class TQuat2;
template <SupportedReal T> class TMatrix2x2;
template <SupportedReal T> class TTransform2;
```

Aliases:

```cpp
using Scale2 = TScale2<WorldReal>;
using Scale2f = TScale2<RenderReal>;
using Scale2d = TScale2<double>;
using Transform2 = TTransform2<WorldReal>;
using Transform2f = TTransform2<RenderReal>;
using Transform2d = TTransform2<double>;
```

- [x] **Step 4: Add umbrella include and test list entry**

Include `Math/TransformCalculus2D.h` from `Math.h` and add `Math/TransformCalculus2DTests.cpp` to `AntMathTests`.

- [x] **Step 5: Verify GREEN and commit**

Build and run `AntMathTests`, then commit the 2D calculus slice.

## Task 4: Missing Matrix Builder Families

**Files:**
- Modify: `engine/Runtime/Core/Public/Math/MatrixTypes.h`
- Modify: `tests/Math/MatrixTypesTests.cpp`

- [x] **Step 1: Write failing tests**

Add tests for `TRotationTranslationMatrix<T>`, `TScaleRotationTranslationMatrix<T>`, `TQuatRotationTranslationMatrix<T>`, `TQuatRotationMatrix<T>`, `TInverseRotationMatrix<T>`, and `TRotationAboutPointMatrix<T>`.

- [x] **Step 2: Verify RED**

Build `AntMathTests`. Expected: compile fails on missing matrix builder names.

- [x] **Step 3: Implement builders as thin wrappers around existing `TMatrix4x4<T>` factories**

Use the same row-vector multiplication order as `TTransform<T>::ToMatrixWithScale()` and existing `TMatrix4x4<T>` helpers. Do not add UE-only memory layout promises.

- [x] **Step 4: Add aliases**

Add world/render/double aliases for each builder, such as `RotationTranslationMatrix`, `RotationTranslationMatrixf`, and `RotationTranslationMatrixd`.

- [x] **Step 5: Verify GREEN and commit**

Build and run `AntMathTests`, then commit the matrix builder slice.

## Task 5: Core Spatial API Synonym Depth

**Files:**
- Modify: `engine/Runtime/Core/Public/Math/Vector.h`
- Modify: `engine/Runtime/Core/Public/Math/Quaternion.h`
- Modify: `engine/Runtime/Core/Public/Math/Rotator.h`
- Modify: `engine/Runtime/Core/Public/Math/Transform.h`
- Modify: `engine/Runtime/Core/Public/Math/Geometry.h`
- Modify: `tests/Math/VectorParityTests.cpp`
- Modify: `tests/Math/QuaternionDeepParityTests.cpp`
- Modify: `tests/Math/RotatorDeepParityTests.cpp`
- Modify: `tests/Math/TransformTests.cpp`

- [x] **Step 1: Write failing synonym tests**

Add tests for UE-style synonyms where Ant already has equivalent semantics: `Size`, `SizeSquared`, `GetSafeNormal`, `Normalize`, `IsZero`, `IsUnit`, `Dist`, `DistSquared`, `Equals`, and `AllComponentsEqual` for vectors; equivalent low-risk synonyms for quat/rotator/transform.

- [x] **Step 2: Verify RED**

Build `AntMathTests`. Expected: compile fails on missing synonym methods.

- [x] **Step 3: Add thin synonyms only**

Each new method should call an existing Ant method or a tiny local equivalent. Avoid new behavior in this task.

- [x] **Step 4: Verify GREEN and commit**

Build and run `AntMathTests`, then commit the synonym-depth slice.

## Task 6: Bounds And Lightweight Geometry Shape Surface

**Files:**
- Modify: `engine/Runtime/Core/Public/Math/Bounds.h`
- Modify: `engine/Runtime/Core/Public/Math/Geometry.h`
- Modify: `engine/Runtime/Core/Public/Math/MathFwd.h`
- Modify: `tests/Math/BoundsTests.cpp`
- Modify: `tests/Math/GeometryTests.cpp`

- [x] **Step 1: Write failing tests**

Add tests for `TBounds<T>` as a compact center/extent-style helper and for lightweight UE-shaped aliases that do not duplicate GeometryCore primitives.
Also add compile-time checks that the existing `TRay<T>`, `TPlane<T>`, `TSphere<T>`, and `TBox<T>` geometry aliases follow the world/render/double scalar policy.

- [x] **Step 2: Verify RED**

Build `AntMathTests`. Expected: compile fails on missing `TBounds` and aliases.

- [x] **Step 3: Implement Core-only shape helpers**

Keep Core Math free of GeometryCore dependencies. If a shape already belongs in GeometryCore, add only a forward alias or documentation; do not move broad query code into Core.
For this pass, keep the existing Core geometry primitives as the shape surface and add only the missing `TBounds<T, TExtent>` alias family.

- [x] **Step 4: Verify GREEN and commit**

Build and run `AntMathTests`, then commit the bounds/shape slice.

## Task 7: Platform SIMD And Vectorized Transform Follow-Up Plan

**Files:**
- Modify: `docs/superpowers/plans/2026-05-20-ue-simd-platform-parity.md`
- Modify: `docs/architecture/math.md`

- [x] **Step 1: Review the existing SIMD plan against current code**

Confirm what is already covered by `VectorRegister4f`, `VectorRegister4d`, `VectorRegister4i`, `TransformVectorized`, and `VectorizedMath`.

- [x] **Step 2: Write the next SIMD-specific task plan**

Keep this as a separate plan because it touches backend behavior, platform dispatch, and performance-sensitive code.

- [x] **Step 3: Commit the SIMD follow-up plan**

Commit the plan update separately from behavior changes.

## Final Verification

After each implementation slice:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
git diff --check
```

Before merging the branch:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

## Out Of Scope For This Plan

- UE source compatibility as a standalone goal.
- Direct copied UE source.
- UE archive, reflection, editor, localization, and network serialization hooks without a concrete Ant consumer.
- Full SIMD/vectorized transform parity in the same branch as public API shape work.
