# UE Math Template Type System Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace AntEngine Math's temporary float-plus-DoubleMath split with a UE-style template-first scalar family for core spatial math.

**Architecture:** Core math types become constrained templates over Ant-supported real scalars, with float/double aliases layered on top. Unsuffixed compatibility names stay float for this pass, while old hand-written `DoubleVector*` and `DoubleMatrix4x4` types are removed instead of preserved.

**Tech Stack:** C++20, MSVC 19.51 / VS2026, CMake preset `windows-vs2026`, Catch2 Math tests, `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe`.

---

## File Map

- Modify `engine/Runtime/Math/include/Ant/Math/RealTypes.h`: own `Real32`, `Real64`, float/double constants, traits, real concept, real-aware angle and tolerance helpers.
- Modify `engine/Runtime/Math/include/Ant/Math/Vector.h`: replace concrete vector classes with `TVector2<T>`, `TVector3<T>`, `TVector4<T>`, plus `TVector<T>` and aliases.
- Modify `engine/Runtime/Math/include/Ant/Math/Matrix.h`: replace concrete matrix classes with `TMatrix3x3<T>`, `TMatrix4x4<T>`, plus `TMatrix<T>` and aliases.
- Modify `engine/Runtime/Math/include/Ant/Math/Rotator.h`, `Quaternion.h`, `Transform.h`, `Geometry.h`: template the dependent spatial types and keep unsuffixed float aliases.
- Modify `engine/Runtime/Math/include/Ant/Math/MathFwd.h`, `Math.h`, `PrecisionCast.h`, `RenderRelativeMatrix.h`: point the public surface to template aliases and remove `DoubleMath.h`.
- Modify `engine/Runtime/Math/CMakeLists.txt`, `tests/CMakeLists.txt`: remove `DoubleMath.h` and replace `DoubleMathTests.cpp` with template type-system tests.
- Delete `engine/Runtime/Math/include/Ant/Math/DoubleMath.h`.
- Delete `tests/Math/DoubleMathTests.cpp`.
- Add `tests/Math/TemplateTypeSystemTests.cpp`.
- Modify `tests/Math/MathFwdTests.cpp`, `MathHeaderTests.cpp`, `PrecisionCastTests.cpp`, `RenderRelativeMatrixTests.cpp`: assert the new aliases and no old double API usage.
- Modify `docs/architecture/math.md`: document the new template-first math spine and remaining UE Math gap.

## Task 1: Red Tests For Template Type Surface

**Files:**
- Create: `tests/Math/TemplateTypeSystemTests.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `tests/Math/MathFwdTests.cpp`
- Modify: `tests/Math/MathHeaderTests.cpp`

- [ ] **Step 1: Add tests that express the desired public API**

Add compile-time checks for `TVector*`, `TMatrix*`, `TQuat`, `TRotator`, `TTransform`, `TRay`, `TPlane`, `TSphere`, `TBox`, `TVector<T>`, and `TMatrix<T>`. Add runtime checks showing double vector/matrix/quat/transform/geometry behavior without mentioning `DoubleVector*` or `DoubleMatrix4x4`.

- [ ] **Step 2: Run the focused test target and confirm RED**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: compile failure because the `T*` template types and new double aliases do not exist yet, and because old `DoubleMath` tests are being replaced.

- [ ] **Step 3: Commit the red test surface after implementation turns it green**

Run after green: `git add tests/CMakeLists.txt tests/Math/TemplateTypeSystemTests.cpp tests/Math/MathFwdTests.cpp tests/Math/MathHeaderTests.cpp && git commit -m "test: define ue math template type surface"`

## Task 2: Real Traits And Vector Templates

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/RealTypes.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Vector.h`
- Modify: `tests/Math/VectorTests.cpp`
- Modify: `tests/Math/TemplateTypeSystemTests.cpp`

- [ ] **Step 1: Watch vector/template tests fail**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: missing `TVector2`, `TVector3`, `TVector4`, `Vector*d`, and double real constants.

- [ ] **Step 2: Implement the real scalar layer**

Move `DoubleSmallNumber` and `DoubleKindaSmallNumber` into `RealTypes.h`, remove its dependency on `DoubleMath.h`, add `SupportedReal`, `RealTraits<T>`, `RealNearlyEqual`, `RealNearlyZero`, and templated `ToRadians`/`ToDegrees` overloads for real scalars.

- [ ] **Step 3: Implement vector templates**

Replace concrete vector class bodies with `TVector2<T>`, `TVector3<T>`, and `TVector4<T>` using `RealTraits<T>` tolerances and `T{}` literals. Add `Cast<U>()` for explicit cross-precision conversion. Add aliases: `Vector2/3/4`, `Vector2f/3f/4f`, `Vector2d/3d/4d`, and `template <SupportedReal T> using TVector = TVector3<T>`.

- [ ] **Step 4: Verify vector green**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: remaining compile failures are in matrix/quaternion/transform/geometry or old `DoubleMath` references, not vector template syntax.

- [ ] **Step 5: Commit**

Run: `git add engine/Runtime/Math/include/Ant/Math/RealTypes.h engine/Runtime/Math/include/Ant/Math/Vector.h tests/Math/VectorTests.cpp tests/Math/TemplateTypeSystemTests.cpp && git commit -m "feat: template math vectors"`

## Task 3: Matrix Templates And Precision Casts

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Matrix.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/PrecisionCast.h`
- Modify: `tests/Math/MatrixTests.cpp`
- Modify: `tests/Math/PrecisionCastTests.cpp`
- Modify: `tests/Math/TemplateTypeSystemTests.cpp`

- [ ] **Step 1: Watch matrix tests fail**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: missing `TMatrix3x3`, `TMatrix4x4`, `Matrix*d`, and old `DoubleMatrix4x4` conversion calls.

- [ ] **Step 2: Implement matrix templates**

Replace concrete matrix classes with `TMatrix3x3<T>` and `TMatrix4x4<T>`. Preserve row-vector semantics, projection factories, `LookAtLH`, `At`, `Set`, transpose, multiplication, point transform, and vector transform.

- [ ] **Step 3: Update precision casts**

Use `Cast<U>()` and explicit constructors to keep `ToVector*d/f` and `ToMatrix4x4d/f` as the sanctioned bridge, without old `Double*` types or `ToMatrix4x4()` members.

- [ ] **Step 4: Verify matrix green**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: remaining compile failures are in quaternion/rotator/transform/geometry or old `DoubleMath` references.

- [ ] **Step 5: Commit**

Run: `git add engine/Runtime/Math/include/Ant/Math/Matrix.h engine/Runtime/Math/include/Ant/Math/PrecisionCast.h tests/Math/MatrixTests.cpp tests/Math/PrecisionCastTests.cpp tests/Math/TemplateTypeSystemTests.cpp && git commit -m "feat: template math matrices"`

## Task 4: Quaternion, Rotator, Transform Templates

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Rotator.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Quaternion.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Transform.h`
- Modify: `tests/Math/QuaternionTests.cpp`
- Modify: `tests/Math/TransformTests.cpp`
- Modify: `tests/Math/TemplateTypeSystemTests.cpp`

- [ ] **Step 1: Watch dependent spatial tests fail**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: missing `TRotator`, `TQuat`, `TTransform`, `Quaterniond`, `Rotatord`, and `Transform3d`.

- [ ] **Step 2: Implement rotator and quaternion templates**

Make `TRotator<T>` store degree values with real-aware tolerances. Make `TQuat<T>` use `TVector3<T>` and `TRotator<T>`, preserving identity, axis-angle, rotator conversion, normalization, inverse, multiplication, rotate-vector, slerp, and sign-equivalent equality.

- [ ] **Step 3: Implement transform template**

Make `TTransform<T>` compose `TVector3<T>`, `TQuat<T>`, and `TMatrix4x4<T>`. Preserve matrix override behavior, row-vector composition, inverse affine matrix, and matrix-to-quaternion extraction.

- [ ] **Step 4: Verify dependent spatial green**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: remaining compile failures are geometry or old `DoubleMath` references.

- [ ] **Step 5: Commit**

Run: `git add engine/Runtime/Math/include/Ant/Math/Rotator.h engine/Runtime/Math/include/Ant/Math/Quaternion.h engine/Runtime/Math/include/Ant/Math/Transform.h tests/Math/QuaternionTests.cpp tests/Math/TransformTests.cpp tests/Math/TemplateTypeSystemTests.cpp && git commit -m "feat: template rotation and transform math"`

## Task 5: Geometry Templates And Render Relative Bridge

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Geometry.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h`
- Modify: `tests/Math/GeometryTests.cpp`
- Modify: `tests/Math/RenderRelativeMatrixTests.cpp`
- Modify: `tests/Math/TemplateTypeSystemTests.cpp`

- [ ] **Step 1: Watch geometry/render-relative tests fail**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: missing `TRay`, `TPlane`, `TSphere`, `TBox`, `Rayd`, `Planed`, `Sphered`, `Boxd`, and old render-relative `Double*` names.

- [ ] **Step 2: Implement geometry templates**

Make `TRay<T>`, `TPlane<T>`, `TSphere<T>`, and `TBox<T>` use `TVector3<T>` and real-aware tolerances. Add unsuffixed float aliases and `f/d` aliases.

- [ ] **Step 3: Update render-relative matrix helpers**

Replace `DoubleMatrix4x4` and `DoubleVector3` signatures with `Matrix4x4d` and `Vector3d`. Keep safe finite/max-absolute checks before narrowing to `Matrix4x4f`.

- [ ] **Step 4: Verify geometry green**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug --target AntMathTests`

Expected: only old `DoubleMath.h` include/list references remain.

- [ ] **Step 5: Commit**

Run: `git add engine/Runtime/Math/include/Ant/Math/Geometry.h engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h tests/Math/GeometryTests.cpp tests/Math/RenderRelativeMatrixTests.cpp tests/Math/TemplateTypeSystemTests.cpp && git commit -m "feat: template geometry math"`

## Task 6: Remove DoubleMath And Refresh Public Docs

**Files:**
- Delete: `engine/Runtime/Math/include/Ant/Math/DoubleMath.h`
- Delete: `tests/Math/DoubleMathTests.cpp`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MathFwd.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Modify: `docs/architecture/math.md`

- [ ] **Step 1: Remove old includes and build-list entries**

Remove `DoubleMath.h` from umbrella headers and CMake lists. Remove `DoubleMathTests.cpp` from the test target and ensure `TemplateTypeSystemTests.cpp` is listed.

- [ ] **Step 2: Update docs**

Document the template-first API surface, aliases, explicit precision cast policy, and the fact that remaining UE gaps are advanced algorithms, vectorized backends, serialization/reflection, and broad container interoperability.

- [ ] **Step 3: Verify no old names remain in live source/tests**

Run: `Get-ChildItem -Path engine,tests -Recurse -File -Include *.h,*.cpp | Select-String -Pattern 'DoubleMath|DoubleVector|DoubleMatrix'`

Expected: no output.

- [ ] **Step 4: Commit**

Run: `git add engine/Runtime/Math/include/Ant/Math tests docs/architecture/math.md engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt && git commit -m "refactor: remove double math compatibility layer"`

## Task 7: Full Verification And UE Gap Summary

**Files:**
- No planned source changes unless verification finds a defect.

- [ ] **Step 1: Configure**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --preset windows-vs2026`

Expected: configure exits 0.

- [ ] **Step 2: Build**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug`

Expected: build exits 0.

- [ ] **Step 3: Test**

Run: `G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure`

Expected: all registered tests pass.

- [ ] **Step 4: Review UE Math gap**

Summarize that Gap 1 is closed for the core scalar type family, while remaining gaps are API breadth, SIMD/vector-register parity, numeric algorithms, geometry query breadth, serialization/reflection traits, and UE-specific integration macros.

