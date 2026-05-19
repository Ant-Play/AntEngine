# UE Math Deep Core Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Close the current UE Math depth gap for Vector, Quat, Rotator, Matrix, projection/frustum, and Transform relative/blend behavior in one continuous implementation route.

**Architecture:** Build from the lowest-level dependencies upward: `Matrix` determinant/inverse/scaling/axis APIs first, then projection/frustum/clip matrices, then `Transform` relative and negative-scale behavior, then Vector/Quat/Rotator convenience and interpolation surfaces. Keep the current template-first, header-only Math style and add focused Catch2 coverage before each production change.

**Tech Stack:** C++20, Ant Runtime Math static library, Catch2 tests, CMake preset `windows-vs2026`, CMake 4.3.2 from `G:\cmake-4.3.2-windows-x86_64\bin`.

---

## Continuous Route

1. **P0 Matrix Foundation:** make `TMatrix4x4<T>` a real UE-like matrix primitive instead of only a transform helper.
2. **P0 Projection And Frustum:** add reversed-Z projection, clip projection, and matrix frustum plane extraction.
3. **P0 Transform Relative Core:** add matrix-with-scale, negative-scale fallback, and UE-like relative transform APIs.
4. **P1 Vector And Rotator Surface:** add projection helpers, constants, NaN checks, orthonormal basis, and missing rotator helpers.
5. **P1 Quaternion Advanced Surface:** add find-between, log/exp, squad, swing-twist, angular distance, and NaN checks.
6. **P1 Transform Animation Surface:** add blend, accumulate, normalize rotation, and transform validity checks.
7. **P2 Polish And Gap Review:** align naming aliases, expand parity tests, and record the remaining UE gap.

## File Structure

- Modify `engine/Runtime/Math/include/Ant/Math/Matrix.h`: determinant, inverse, scaling extraction, axis helpers, matrix NaN checks, mirror-axis operation, frustum plane extraction.
- Modify `engine/Runtime/Math/include/Ant/Math/MatrixTypes.h`: reversed-Z perspective/ortho wrappers, clip projection wrapper, look-from/basis wrappers where useful.
- Modify `engine/Runtime/Math/include/Ant/Math/Transform.h`: matrix-with-scale, relative transform, negative-scale path, blend/accumulate/validity APIs.
- Modify `engine/Runtime/Math/include/Ant/Math/Vector.h`: projection helpers, constants, finite checks, basis helpers, mirror-by-plane.
- Modify `engine/Runtime/Math/include/Ant/Math/Geometry.h`: define Vector plane overloads that require complete `TPlane<T>` type.
- Modify `engine/Runtime/Math/include/Ant/Math/Quaternion.h`: advanced quaternion interpolation/conversion APIs and rotator-dependent definitions.
- Modify `engine/Runtime/Math/include/Ant/Math/Rotator.h`: UE-like rotator helpers that do not depend on quaternion implementation internals.
- Modify `engine/Runtime/Math/include/Ant/Math/MathInterpolation.h`: add missing typed lerp/custom lerp glue only after core types expose required APIs.
- Modify `engine/Runtime/Math/CMakeLists.txt` and `tests/CMakeLists.txt` only if new headers or tests require explicit registration.
- Add tests:
  - `tests/Math/MatrixDeepParityTests.cpp`
  - `tests/Math/ProjectionFrustumTests.cpp`
  - `tests/Math/TransformRelativeTests.cpp`
  - `tests/Math/VectorDeepParityTests.cpp`
  - `tests/Math/QuaternionDeepParityTests.cpp`
  - `tests/Math/RotatorDeepParityTests.cpp`
  - `tests/Math/TransformBlendTests.cpp`

---

### Task 1: P0 Matrix Determinant, Inverse, Scaling, Axis, And NaN Foundation

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Matrix.h`
- Test: `tests/Math/MatrixDeepParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests that exercise the desired public API:

```cpp
TEST_CASE("Matrix determinant and inverse match UE-style safe behavior", "[Math][Matrix][DeepParity]")
{
    const Ant::Math::Matrix4x4 matrix(
        2.0, 0.0, 0.0, 0.0,
        0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 4.0, 0.0,
        5.0, 6.0, 7.0, 1.0);

    CHECK(matrix.RotDeterminant() == Catch::Approx(24.0));
    CHECK(matrix.Determinant() == Catch::Approx(24.0));

    const Ant::Math::Matrix4x4 inverse = matrix.Inverse();
    const Ant::Math::Matrix4x4 identity = matrix * inverse;
    CHECK(identity.IsNearlyEqual(Ant::Math::Matrix4x4::Identity(), 1.0e-9));

    const Ant::Math::Matrix4x4 singular(
        1.0, 0.0, 0.0, 0.0,
        1.0, 0.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0);
    CHECK(singular.Inverse().IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
}
```

Also test:
- `ContainsNaN()`
- `GetScaledAxis(MatrixAxis::X/Y/Z)`, `GetUnitAxis(...)`, `SetAxis(...)`
- `ExtractScaling()` returns row scale and removes it from the matrix
- `RemoveScaling()` mutates in place
- `GetScaleVector()`, `GetMaximumAxisScale()`, `GetMinimumAxisScale()`
- `Mirror(MatrixAxis mirrorAxis, MatrixAxis flipAxis)`

- [x] **Step 2: Run test to verify RED**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
```

Expected: compile fails because the matrix APIs and test file registration do not exist.

- [x] **Step 3: Implement minimal matrix foundation**

Add a small scoped enum near `TMatrix4x4<T>`:

```cpp
enum class MatrixAxis
{
    None,
    X,
    Y,
    Z,
};
```

Add public `TMatrix4x4<T>` APIs:

```cpp
constexpr bool IsNearlyEqual(const TMatrix4x4& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept;
bool ContainsNaN() const noexcept;
T RotDeterminant() const noexcept;
T Determinant() const noexcept;
TMatrix4x4 InverseFast() const noexcept;
TMatrix4x4 Inverse() const noexcept;
TVector3<T> GetScaledAxis(MatrixAxis axis) const noexcept;
TVector3<T> GetUnitAxis(MatrixAxis axis) const noexcept;
void SetAxis(MatrixAxis axis, const TVector3<T>& value) noexcept;
void RemoveScaling(T tolerance = RealTraits<T>::SmallNumber) noexcept;
TVector3<T> ExtractScaling(T tolerance = RealTraits<T>::SmallNumber) noexcept;
TVector3<T> GetScaleVector(T tolerance = RealTraits<T>::SmallNumber) const noexcept;
T GetMaximumAxisScale() const noexcept;
T GetMinimumAxisScale() const noexcept;
void Mirror(MatrixAxis mirrorAxis, MatrixAxis flipAxis) noexcept;
```

Implement `InverseFast()` with a general 4x4 adjugate/determinant path and let `Inverse()` return identity for zero, NaN, or non-invertible matrices.

- [x] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Matrix][DeepParity]"
```

Expected: the new matrix deep parity tests pass.

- [x] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Matrix.h tests/Math/MatrixDeepParityTests.cpp tests/CMakeLists.txt
git commit -m "feat: add matrix deep parity foundation"
```

---

### Task 2: P0 Projection, Reversed-Z, Clip Projection, And Frustum Planes

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Matrix.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MatrixTypes.h`
- Test: `tests/Math/ProjectionFrustumTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `TMatrix4x4<T>::PerspectiveFovLH(...)` current behavior remains stable
- `TMatrix4x4<T>::ReversedZPerspectiveFovLH(...)`
- `TMatrix4x4<T>::OrthographicLH(...)` current behavior remains stable
- `TMatrix4x4<T>::ReversedZOrthographicLH(...)`
- off-center orthographic reversed-Z wrapper
- `TClipProjectionMatrix<T>`
- `GetFrustumNearPlane`, `GetFrustumFarPlane`, `GetFrustumLeftPlane`, `GetFrustumRightPlane`, `GetFrustumTopPlane`, `GetFrustumBottomPlane`

- [x] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing projection/frustum APIs.

- [x] **Step 3: Implement projection and frustum surface**

Add public matrix factories:

```cpp
static TMatrix4x4 ReversedZPerspectiveFovLH(T fovYDegrees, T aspectRatio, T nearPlane, T farPlane) noexcept;
static constexpr TMatrix4x4 ReversedZOrthographicLH(T width, T height, T nearPlane, T farPlane) noexcept;
static constexpr TMatrix4x4 ReversedZOrthographicOffCenterLH(T left, T right, T bottom, T top, T nearPlane, T farPlane) noexcept;
bool GetFrustumNearPlane(TPlane<T>& outPlane) const noexcept;
bool GetFrustumFarPlane(TPlane<T>& outPlane) const noexcept;
bool GetFrustumLeftPlane(TPlane<T>& outPlane) const noexcept;
bool GetFrustumRightPlane(TPlane<T>& outPlane) const noexcept;
bool GetFrustumTopPlane(TPlane<T>& outPlane) const noexcept;
bool GetFrustumBottomPlane(TPlane<T>& outPlane) const noexcept;
```

Add wrappers in `MatrixTypes.h`:

```cpp
template <SupportedReal T> class TReversedZPerspectiveMatrix;
template <SupportedReal T> class TReversedZOrthoMatrix;
template <SupportedReal T> class TClipProjectionMatrix;
```

Use Ant plane convention consistently: `N dot X + D = 0`.

- [x] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Projection]"
```

- [x] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Matrix.h engine/Runtime/Math/include/Ant/Math/MatrixTypes.h tests/Math/ProjectionFrustumTests.cpp tests/CMakeLists.txt
git commit -m "feat: add projection and frustum matrix parity"
```

---

### Task 3: P0 Transform Relative And Negative-Scale Core

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Transform.h`
- Test: `tests/Math/TransformRelativeTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `ToMatrixWithScale()` equals current `ToMatrix()` for non-overridden transforms
- `ToInverseMatrixWithScale()` round-trips points
- `AnyHasNegativeScale(aScale, bScale)`
- `GetRelativeTransform(parent)`, `GetRelativeTransformReverse(child)`, and `SetToRelativeTransform(parent)`
- negative-scale relative transform falls back to matrix-with-scale path

- [x] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing transform relative APIs.

- [x] **Step 3: Implement relative transform core**

Add public APIs:

```cpp
TMatrix4x4<T> ToMatrixWithScale() const noexcept;
TMatrix4x4<T> ToInverseMatrixWithScale() const noexcept;
TTransform GetRelativeTransform(const TTransform& other) const noexcept;
TTransform GetRelativeTransformReverse(const TTransform& other) const noexcept;
void SetToRelativeTransform(const TTransform& parentTransform) noexcept;
static bool AnyHasNegativeScale(const TVector3<T>& scaleA, const TVector3<T>& scaleB) noexcept;
static void MultiplyUsingMatrixWithScale(TTransform* outTransform, const TTransform* a, const TTransform* b) noexcept;
static void GetRelativeTransformUsingMatrixWithScale(TTransform* outTransform, const TTransform* base, const TTransform* relative) noexcept;
```

Use matrix-with-scale conversion for this first P0 core so Ant keeps exact row-vector composition semantics, including negative scale. Direct VQS fast paths remain a follow-up parity/performance gap.

- [x] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Transform][Relative]"
```

- [x] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Transform.h tests/Math/TransformRelativeTests.cpp tests/CMakeLists.txt
git commit -m "feat: add transform relative parity"
```

---

### Task 4: P1 Vector Projection, Constants, NaN, And Basis Helpers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Vector.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Geometry.h`
- Test: `tests/Math/VectorDeepParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] **Step 1: Write failing tests**

Add tests for:
- `ZeroVector`, `OneVector`, `UpVector`, `DownVector`, `ForwardVector`, `BackwardVector`, `RightVector`, `LeftVector`, `XAxisVector`, `YAxisVector`, `ZAxisVector`, `UnitX`, `UnitY`, `UnitZ`
- `ContainsNaN()` on `TVector2`, `TVector3`, and `TVector4`
- `Projection()`, `ProjectOnTo`, `ProjectOnToNormal`
- `PointPlaneProject` overloads and `VectorPlaneProject`
- `MirrorByPlane`
- `FindBestAxisVectors` and `CreateOrthonormalBasis`

- [x] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing vector APIs.

- [x] **Step 3: Implement vector parity surface**

Add static constexpr methods instead of inline static data members to keep header-only template code simple:

```cpp
static constexpr TVector3 One() noexcept;
static constexpr TVector3 UpVector() noexcept;
static constexpr TVector3 DownVector() noexcept;
static constexpr TVector3 ForwardVector() noexcept;
static constexpr TVector3 BackwardVector() noexcept;
static constexpr TVector3 RightVector() noexcept;
static constexpr TVector3 LeftVector() noexcept;
static constexpr TVector3 XAxisVector() noexcept;
static constexpr TVector3 YAxisVector() noexcept;
static constexpr TVector3 ZAxisVector() noexcept;
static constexpr TVector3 UnitX() noexcept;
static constexpr TVector3 UnitY() noexcept;
static constexpr TVector3 UnitZ() noexcept;
```

Use Ant's current coordinate convention from `TRotator::Vector()`: forward is `+X`, right is `+Y`, up is `+Z`.

- [x] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Vector][DeepParity]"
```

- [x] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Vector.h tests/Math/VectorDeepParityTests.cpp tests/CMakeLists.txt
git commit -m "feat: add vector deep parity helpers"
```

---

### Task 5: P1 Quaternion Find-Between, Log/Exp, Squad, Swing-Twist, And NaN

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Quaternion.h`
- Test: `tests/Math/QuaternionDeepParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing tests**

Add tests for:
- `ContainsNaN()`
- `UnrotateVector()`
- `AngularDistance()`
- `FindBetween`, `FindBetweenVectors`, `FindBetweenNormals`
- opposite-vector fallback produces a 180-degree rotation around a stable perpendicular axis
- `Log()` and `Exp()` round-trip through `Exp(Log(q))`
- `Squad`, `SquadFullPath`, `CalcTangents`
- `ToSwingTwist(axis, swing, twist)` and `GetTwistAngle(axis)`

- [ ] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing quaternion APIs.

- [ ] **Step 3: Implement quaternion advanced surface**

Add public APIs:

```cpp
bool ContainsNaN() const noexcept;
TVector3<T> UnrotateVector(const TVector3<T>& vector) const noexcept;
T AngularDistance(const TQuat& other) const noexcept;
TQuat Log() const noexcept;
TQuat Exp() const noexcept;
void ToSwingTwist(const TVector3<T>& twistAxis, TQuat& outSwing, TQuat& outTwist) const noexcept;
T GetTwistAngle(const TVector3<T>& twistAxis) const noexcept;
static TQuat FindBetween(const TVector3<T>& vector1, const TVector3<T>& vector2) noexcept;
static TQuat FindBetweenVectors(const TVector3<T>& vector1, const TVector3<T>& vector2) noexcept;
static TQuat FindBetweenNormals(const TVector3<T>& normal1, const TVector3<T>& normal2) noexcept;
static TQuat Squad(const TQuat& quat1, const TQuat& tang1, const TQuat& quat2, const TQuat& tang2, T alpha) noexcept;
static TQuat SquadFullPath(const TQuat& quat1, const TQuat& tang1, const TQuat& quat2, const TQuat& tang2, T alpha) noexcept;
static void CalcTangents(const TQuat& prev, const TQuat& current, const TQuat& next, T tension, TQuat& outTan) noexcept;
```

Keep `Slerp` shortest-path behavior and add a full-path helper only where Squad requires it.

- [ ] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Quat][DeepParity]"
```

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Quaternion.h tests/Math/QuaternionDeepParityTests.cpp tests/CMakeLists.txt
git commit -m "feat: add quaternion deep parity helpers"
```

---

### Task 6: P1 Transform Blend, Accumulate, Normalize, And Validity Surface

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Transform.h`
- Test: `tests/Math/TransformBlendTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing tests**

Add tests for:
- `ContainsNaN()`
- `IsValid()`
- `NormalizeRotation()`
- `Blend(a, b, alpha)`
- `BlendWith(other, alpha)`
- `Accumulate(source)`, `Accumulate(source, weight)`
- `AccumulateWithShortestRotation(delta, weight)`
- `AccumulateWithAdditiveScale(atom, weight)`
- `BlendFromIdentityAndAccumulate(finalAtom, sourceAtom, blendWeight)`

- [ ] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing transform animation APIs.

- [ ] **Step 3: Implement transform animation surface**

Use existing `TQuat::Slerp` for normal blend paths. Keep additive scale behavior explicit: regular accumulate multiplies scale; additive-scale accumulate multiplies by `(1 + weightedScale)`.

- [ ] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Transform][Blend]"
```

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Transform.h tests/Math/TransformBlendTests.cpp tests/CMakeLists.txt
git commit -m "feat: add transform blend parity"
```

---

### Task 7: P1 Rotator Helper Parity

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Rotator.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Quaternion.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/MathInterpolation.h`
- Test: `tests/Math/RotatorDeepParityTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write failing tests**

Add tests for:
- `GridSnap(rotGrid)`
- `GetInverse()`
- `GetWindingAndRemainder(winding, remainder)`
- `Add(deltaPitch, deltaYaw, deltaRoll)`
- `IsZero()`
- `GetComponentForAxis(MatrixAxis axis)`
- `CompressAxisToByte`, `DecompressAxisFromByte`, `CompressAxisToShort`, `DecompressAxisFromShort`
- `LerpRange` or custom lerp behavior if the existing interpolation helper needs UE-style rotator-specific treatment

- [ ] **Step 2: Run test to verify RED**

Run the Debug build. Expected: missing rotator helper APIs.

- [ ] **Step 3: Implement rotator helper surface**

Keep rotator angle math in degrees and route wrapping through `Angle.h` helpers. Avoid adding SIMD/vector-register paths in this pass.

- [ ] **Step 4: Run focused verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\AntEngine\.worktrees\ue-math-deep-core-parity\out\build\windows-vs2026\tests\Debug\AntMathTests.exe' "[Math][Rotator][DeepParity]"
```

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Rotator.h engine/Runtime/Math/include/Ant/Math/Quaternion.h engine/Runtime/Math/include/Ant/Math/MathInterpolation.h tests/Math/RotatorDeepParityTests.cpp tests/CMakeLists.txt
git commit -m "feat: add rotator deep parity helpers"
```

---

### Task 8: P2 Polish, Full Verification, And Gap Review

**Files:**
- Modify: `docs/superpowers/plans/2026-05-19-ue-math-deep-core-parity.md`
- Create: `docs/superpowers/reports/2026-05-19-ue-math-deep-core-parity-gap-review.md`
- Test: existing Math tests

- [ ] **Step 1: Mark completed tasks in this plan**

Change each implemented task checkbox to `[x]` only after its commit and verification pass.

- [ ] **Step 2: Run full verification**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Expected: configure succeeds, Debug build succeeds, CTest reports all tests passing, and `git diff --check` has no output.

- [ ] **Step 3: Write final gap review**

Create a report that lists:
- UE APIs now covered by this branch
- UE APIs still intentionally absent
- Remaining high-risk areas, especially SIMD/vector-register parity, serialization/string parsing, and edge-case differences around negative scale

- [ ] **Step 4: Commit**

```powershell
git add docs/superpowers/plans/2026-05-19-ue-math-deep-core-parity.md docs/superpowers/reports/2026-05-19-ue-math-deep-core-parity-gap-review.md
git commit -m "docs: record ue math deep parity review"
```

---

## Verification Policy

Each implementation task must use Red-Green TDD:

1. Add the focused test.
2. Run the Debug build and confirm the test fails because the API or behavior is missing.
3. Implement the smallest production change that satisfies the test.
4. Run the focused test.
5. Run the full Debug build before committing.

Before merging the branch, run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```
