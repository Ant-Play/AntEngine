# UE Math Stage 7 Precision Type System Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a stable precision naming, scalar-traits, and explicit conversion bridge so future float/double math work can grow without breaking the current float-first API.

**Architecture:** Stage 7 is a bridge, not a wholesale template migration. It adds small public headers that name the current float and double surfaces consistently, centralize scalar tolerances, and make precision casts explicit while preserving existing `Vector3`, `Matrix4x4`, `Quaternion`, `Rotator`, and `Transform` source compatibility.

**Tech Stack:** C++20 headers in `engine/Runtime/Math`, Catch2 tests under `tests/Math`, CMake preset `windows-vs2026-debug`.

---

## File Structure

- Create `engine/Runtime/Math/include/Ant/Math/RealTypes.h`
  - owns `Real32`, `Real64`, `RealTraits<T>`, and precision-aware scalar helper wrappers.
- Create `engine/Runtime/Math/include/Ant/Math/MathFwd.h`
  - owns canonical float/double aliases for existing Ant Math types.
- Create `engine/Runtime/Math/include/Ant/Math/PrecisionCast.h`
  - owns explicit widening and narrowing helpers between current float and double vector/matrix types.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h`
  - includes the new bridge headers.
- Modify `engine/Runtime/Math/CMakeLists.txt`
  - registers the new public headers.
- Create `tests/Math/RealTypesTests.cpp`
  - verifies scalar traits and helper wrappers.
- Create `tests/Math/MathFwdTests.cpp`
  - verifies alias stability and header usability.
- Create `tests/Math/PrecisionCastTests.cpp`
  - verifies explicit vector and matrix widening/narrowing.
- Modify `tests/CMakeLists.txt`
  - registers the new test files.
- Modify `docs/architecture/math.md`
  - records Stage 7 as delivered after implementation.

## Task 1: Real Types And Traits

**Files:**

- Create: `engine/Runtime/Math/include/Ant/Math/RealTypes.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Test: `tests/Math/RealTypesTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

Add `tests/Math/RealTypesTests.cpp`:

```cpp
#include <Ant/Math/RealTypes.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("RealTypes defines canonical precision aliases", "[Math][RealTypes]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Real32, float>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Real64, double>);
    STATIC_CHECK(Ant::Math::IsSupportedRealV<float>);
    STATIC_CHECK(Ant::Math::IsSupportedRealV<double>);
    STATIC_CHECK_FALSE(Ant::Math::IsSupportedRealV<int>);
}

TEST_CASE("RealTraits exposes precision specific tolerances", "[Math][RealTypes]")
{
    CHECK(Ant::Math::RealTraits<float>::SmallNumber == Catch::Approx(Ant::Math::SmallNumber));
    CHECK(Ant::Math::RealTraits<float>::KindaSmallNumber == Catch::Approx(Ant::Math::KindaSmallNumber));
    CHECK(Ant::Math::RealTraits<double>::SmallNumber == Catch::Approx(Ant::Math::DoubleSmallNumber));
    CHECK(Ant::Math::RealTraits<double>::KindaSmallNumber == Catch::Approx(Ant::Math::DoubleKindaSmallNumber));
}

TEST_CASE("Real helper wrappers work for float and double", "[Math][RealTypes]")
{
    CHECK(Ant::Math::RealNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 0.5f)));
    CHECK_FALSE(Ant::Math::RealNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 4.0f)));

    CHECK(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 0.5)));
    CHECK_FALSE(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 4.0)));

    CHECK(Ant::Math::RealNearlyZero(Ant::Math::SmallNumber * 0.5f));
    CHECK(Ant::Math::RealNearlyZero(Ant::Math::DoubleSmallNumber * 0.5));
}
```

Register it in `tests/CMakeLists.txt` inside `AntMathTests`.

- [ ] **Step 2: Run test to verify it fails**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: compile failure because `Ant/Math/RealTypes.h` does not exist.

- [ ] **Step 3: Implement `RealTypes.h`**

Create `engine/Runtime/Math/include/Ant/Math/RealTypes.h`:

```cpp
#pragma once

#include <Ant/Math/DoubleMath.h>
#include <Ant/Math/MathCommon.h>

#include <type_traits>

namespace Ant::Math
{
    using Real32 = float;
    using Real64 = double;

    template <typename T>
    struct IsSupportedReal : std::false_type
    {
    };

    template <>
    struct IsSupportedReal<float> : std::true_type
    {
    };

    template <>
    struct IsSupportedReal<double> : std::true_type
    {
    };

    template <typename T>
    inline constexpr bool IsSupportedRealV = IsSupportedReal<T>::value;

    template <typename T>
    struct RealTraits;

    template <>
    struct RealTraits<float>
    {
        using ValueType = float;

        static constexpr float SmallNumber = Ant::Math::SmallNumber;
        static constexpr float KindaSmallNumber = Ant::Math::KindaSmallNumber;
        static constexpr float Pi = Ant::Math::Pi;
    };

    template <>
    struct RealTraits<double>
    {
        using ValueType = double;

        static constexpr double SmallNumber = Ant::Math::DoubleSmallNumber;
        static constexpr double KindaSmallNumber = Ant::Math::DoubleKindaSmallNumber;
        static constexpr double Pi = 3.141592653589793238462643383279502884;
    };

    template <typename T>
    constexpr bool RealNearlyEqual(
        T a,
        T b,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        static_assert(IsSupportedRealV<T>, "RealNearlyEqual supports float and double only.");
        return Ant::Math::Abs(a - b) <= tolerance;
    }

    template <typename T>
    constexpr bool RealNearlyZero(
        T value,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        static_assert(IsSupportedRealV<T>, "RealNearlyZero supports float and double only.");
        return Ant::Math::Abs(value) <= tolerance;
    }
}
```

Add `include/Ant/Math/RealTypes.h` to `engine/Runtime/Math/CMakeLists.txt`.
Add `#include <Ant/Math/RealTypes.h>` to `engine/Runtime/Math/include/Ant/Math/Math.h`.

- [ ] **Step 4: Run test to verify it passes**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/RealTypes.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/RealTypesTests.cpp tests/CMakeLists.txt
git commit -m "feat: add math real precision traits"
```

## Task 2: Math Forward Alias Layer

**Files:**

- Create: `engine/Runtime/Math/include/Ant/Math/MathFwd.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Test: `tests/Math/MathFwdTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

Add `tests/Math/MathFwdTests.cpp`:

```cpp
#include <Ant/Math/MathFwd.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("MathFwd exposes canonical float aliases", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2f, Ant::Math::Vector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::Vector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4f, Ant::Math::Vector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4f, Ant::Math::Matrix4x4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternionf, Ant::Math::Quaternion>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatorf, Ant::Math::Rotator>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3f, Ant::Math::Transform>);
}

TEST_CASE("MathFwd exposes canonical double aliases for existing double types", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2d, Ant::Math::DoubleVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::DoubleVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4d, Ant::Math::DoubleVector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4d, Ant::Math::DoubleMatrix4x4>);

    const Ant::Math::Vector3f floatValue(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3d doubleValue(1.0, 2.0, 3.0);

    CHECK(floatValue.Z() == Catch::Approx(3.0f));
    CHECK(doubleValue.Z() == Catch::Approx(3.0));
}
```

Register it in `tests/CMakeLists.txt` inside `AntMathTests`.

- [ ] **Step 2: Run test to verify it fails**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: compile failure because `Ant/Math/MathFwd.h` does not exist.

- [ ] **Step 3: Implement `MathFwd.h`**

Create `engine/Runtime/Math/include/Ant/Math/MathFwd.h`:

```cpp
#pragma once

#include <Ant/Math/DoubleMath.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Rotator.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    using Vector2f = Vector2;
    using Vector3f = Vector3;
    using Vector4f = Vector4;

    using Vector2d = DoubleVector2;
    using Vector3d = DoubleVector3;
    using Vector4d = DoubleVector4;

    using Matrix3x3f = Matrix3x3;
    using Matrix4x4f = Matrix4x4;
    using Matrix4x4d = DoubleMatrix4x4;

    using Quaternionf = Quaternion;
    using Rotatorf = Rotator;
    using Transform3f = Transform;
}
```

Add `include/Ant/Math/MathFwd.h` to `engine/Runtime/Math/CMakeLists.txt`.
Add `#include <Ant/Math/MathFwd.h>` to `engine/Runtime/Math/include/Ant/Math/Math.h` after `RealTypes.h`.

- [ ] **Step 4: Run test to verify it passes**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/MathFwd.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/MathFwdTests.cpp tests/CMakeLists.txt
git commit -m "feat: add math precision aliases"
```

## Task 3: Explicit Precision Cast Helpers

**Files:**

- Create: `engine/Runtime/Math/include/Ant/Math/PrecisionCast.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Test: `tests/Math/PrecisionCastTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [ ] **Step 1: Write the failing tests**

Add `tests/Math/PrecisionCastTests.cpp`:

```cpp
#include <Ant/Math/PrecisionCast.h>

#include <catch_amalgamated.hpp>

TEST_CASE("PrecisionCast widens float vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector3f value(1.25f, -2.5f, 3.75f);
    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(value);

    CHECK(widened.X() == Catch::Approx(1.25));
    CHECK(widened.Y() == Catch::Approx(-2.5));
    CHECK(widened.Z() == Catch::Approx(3.75));
}

TEST_CASE("PrecisionCast narrows double vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector4d value(1.25, -2.5, 3.75, -4.5);
    const Ant::Math::Vector4f narrowed = Ant::Math::ToVector4f(value);

    CHECK(narrowed.X() == Catch::Approx(1.25f));
    CHECK(narrowed.Y() == Catch::Approx(-2.5f));
    CHECK(narrowed.Z() == Catch::Approx(3.75f));
    CHECK(narrowed.W() == Catch::Approx(-4.5f));
}

TEST_CASE("PrecisionCast narrows double matrices explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix4x4d matrix(
        1.0, 2.0, 3.0, 4.0,
        5.0, 6.0, 7.0, 8.0,
        9.0, 10.0, 11.0, 12.0,
        13.0, 14.0, 15.0, 16.0);
    const Ant::Math::Matrix4x4f narrowed = Ant::Math::ToMatrix4x4f(matrix);

    CHECK(narrowed.At(0, 0) == Catch::Approx(1.0f));
    CHECK(narrowed.At(2, 3) == Catch::Approx(12.0f));
    CHECK(narrowed.At(3, 2) == Catch::Approx(15.0f));
}
```

Register it in `tests/CMakeLists.txt` inside `AntMathTests`.

- [ ] **Step 2: Run test to verify it fails**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: compile failure because `Ant/Math/PrecisionCast.h` does not exist.

- [ ] **Step 3: Implement `PrecisionCast.h`**

Create `engine/Runtime/Math/include/Ant/Math/PrecisionCast.h`:

```cpp
#pragma once

#include <Ant/Math/MathFwd.h>

namespace Ant::Math
{
    constexpr Vector2d ToVector2d(const Vector2f& value) noexcept
    {
        return Vector2d::FromVector2(value);
    }

    constexpr Vector3d ToVector3d(const Vector3f& value) noexcept
    {
        return Vector3d::FromVector3(value);
    }

    constexpr Vector4d ToVector4d(const Vector4f& value) noexcept
    {
        return Vector4d::FromVector4(value);
    }

    constexpr Vector2f ToVector2f(const Vector2d& value) noexcept
    {
        return value.ToVector2();
    }

    constexpr Vector3f ToVector3f(const Vector3d& value) noexcept
    {
        return value.ToVector3();
    }

    constexpr Vector4f ToVector4f(const Vector4d& value) noexcept
    {
        return value.ToVector4();
    }

    constexpr Matrix4x4f ToMatrix4x4f(const Matrix4x4d& value) noexcept
    {
        return value.ToMatrix4x4();
    }
}
```

Add `include/Ant/Math/PrecisionCast.h` to `engine/Runtime/Math/CMakeLists.txt`.
Add `#include <Ant/Math/PrecisionCast.h>` to `engine/Runtime/Math/include/Ant/Math/Math.h`.

- [ ] **Step 4: Run test to verify it passes**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/PrecisionCast.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/PrecisionCastTests.cpp tests/CMakeLists.txt
git commit -m "feat: add explicit math precision casts"
```

## Task 4: Stage 7 Documentation And Umbrella Coverage

**Files:**

- Modify: `docs/architecture/math.md`
- Modify: `docs/superpowers/specs/2026-05-18-ue-math-convergence-roadmap.md`
- Test: `tests/Math/MathHeaderTests.cpp`

- [ ] **Step 1: Extend umbrella header tests**

Update `tests/Math/MathHeaderTests.cpp` so it proves the Stage 7 headers are reachable through `Math.h`:

```cpp
#include <Ant/Math/Math.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("Math umbrella header exposes public math surface", "[Math][Header]")
{
    const Ant::Math::Vector3 value(1.0f, 2.0f, 3.0f);
    CHECK(value.Z() == Catch::Approx(3.0f));
}

TEST_CASE("Math umbrella header exposes precision bridge surface", "[Math][Header]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::Vector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::DoubleVector3>);

    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f));
    CHECK(widened.Z() == Catch::Approx(3.0));
    CHECK(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 0.5)));
}
```

If `MathHeaderTests.cpp` already contains the first test, keep it and add only
the second test.

- [ ] **Step 2: Update design docs**

In `docs/architecture/math.md`, move Stage 7 from "Next Route" to "Delivered
Surface" after implementation and add this delivered summary:

```markdown
### Stage 7: Precision Type System Bridge

Stage 7 added a stable precision naming and conversion bridge:

- `RealTypes.h`: `Real32`, `Real64`, real traits, and scalar helper wrappers.
- `MathFwd.h`: canonical float and double aliases for existing Ant Math types.
- `PrecisionCast.h`: explicit widening and narrowing helpers for vector and
  matrix families.
```

In `docs/superpowers/specs/2026-05-18-ue-math-convergence-roadmap.md`, move
Stage 7 to the completed list and keep Stage 8 as the next open stage.

- [ ] **Step 3: Run focused verification**

Run:

```powershell
git diff --check
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Expected: whitespace check passes, build succeeds, and `AntMathTests` passes.

- [ ] **Step 4: Run clean-room and dependency scans**

Run:

```powershell
Get-ChildItem -Path engine\Runtime\Math,tests\Math -Recurse -File | Select-String -SimpleMatch -Pattern 'FVector','FQuat','FMatrix','FRotator','FTransform','UE::Math','CoreMinimal','UnrealMath','D:\Epic','UE_5'
Get-ChildItem -Path engine\Runtime\Math -Recurse -File | Select-String -Pattern '#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)'
```

Expected: no matches.

- [ ] **Step 5: Commit**

```powershell
git add docs/architecture/math.md docs/superpowers/specs/2026-05-18-ue-math-convergence-roadmap.md tests/Math/MathHeaderTests.cpp
git commit -m "docs: record math stage 7 precision bridge"
```

## Final Stage Verification

Run before merging Stage 7:

```powershell
git diff --check
Get-ChildItem -Path engine\Runtime\Math,tests\Math -Recurse -File | Select-String -SimpleMatch -Pattern 'FVector','FQuat','FMatrix','FRotator','FTransform','UE::Math','CoreMinimal','UnrealMath','D:\Epic','UE_5'
Get-ChildItem -Path engine\Runtime\Math -Recurse -File | Select-String -Pattern '#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)'
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

Expected: whitespace check passes, clean-room scans return no matches, build
succeeds, and all CTest tests pass.
