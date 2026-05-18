# UE Math Stage 1 API Breadth Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Expand AntEngine Math v1 toward the common UE Math type surface while keeping scalar, clean-room, and test-first implementation discipline.

**Architecture:** Stage 1 adds small focused headers beside the existing Math v1 files and keeps each API family independently testable. The stage starts with integer coordinate types, then precision aliases/types, then bounds and matrix wrappers, then packed color/numeric formats.

**Tech Stack:** C++20, CMake Visual Studio 2026 presets, Catch2 tests through `AntMathTests`, clean-room AntEngine Runtime Math headers.

---

## File Structure

- Create `engine/Runtime/Math/include/Ant/Math/IntVector.h`: `IntPoint`, `IntVector2`, `IntVector3`, `IntVector4`, and `IntRect`.
- Create `tests/Math/IntVectorTests.cpp`: constructor, arithmetic, clamp, containment, intersection, and extreme-value behavior.
- Create `engine/Runtime/Math/include/Ant/Math/DoubleMath.h`: double precision vector aliases or double-backed vector classes, with conversion bridges to float vectors.
- Create `tests/Math/DoubleMathTests.cpp`: double vector construction, arithmetic, precision preservation, and float conversion.
- Create `engine/Runtime/Math/include/Ant/Math/Bounds.h`: `Box2D`, `BoxSphereBounds`, and bounds helper construction.
- Create `tests/Math/BoundsTests.cpp`: 2D box and box/sphere bounds behavior.
- Create `engine/Runtime/Math/include/Ant/Math/MatrixTypes.h`: wrapper constructors for translation, scale, rotation, perspective, orthographic, and mirror matrices.
- Create `tests/Math/MatrixTypesTests.cpp`: wrapper parity against `Matrix4x4` factories and mirror behavior.
- Create `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`: `Float16Color` and small normalized packed channel/vector formats.
- Create `tests/Math/PackedTypesTests.cpp`: pack/unpack, clamping, and half-color round trips.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h`: include new public headers.
- Modify `engine/Runtime/Math/CMakeLists.txt`: register new headers.
- Modify `tests/CMakeLists.txt`: register new test files.
- Modify `docs/architecture/math.md`: update Stage 1 surface and remaining UE gaps.

## Verification Commands

Use these after every task:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

Use these before Stage 1 completion:

```powershell
git diff --check
rg -n "FVector|FQuat|FMatrix|FRotator|FTransform|UE::Math|CoreMinimal|UnrealMath|D:\\Epic|UE_5" engine\Runtime\Math tests\Math docs\architecture\math.md
rg -n "#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)" engine\Runtime\Math
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

### Task 1: Integer Coordinate Types

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/IntVector.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/IntVectorTests.cpp`

- [ ] **Step 1: Write failing tests**

Add tests covering:

```cpp
const Ant::Math::IntPoint point(3, -4);
CHECK(point.X() == 3);
CHECK(point.Y() == -4);
CHECK((Ant::Math::IntPoint(1, 2) + Ant::Math::IntPoint(3, 4)).X() == 4);
CHECK(Ant::Math::IntPoint(10, -10).Clamp(Ant::Math::IntPoint(0, 0), Ant::Math::IntPoint(5, 5)).Y() == 0);

const Ant::Math::IntVector3 a(1, 2, 3);
const Ant::Math::IntVector3 b(4, -5, 6);
CHECK(a.Dot(b) == 12);
CHECK(a.Cross(b).X() == 27);

const Ant::Math::IntRect rect(Ant::Math::IntPoint(0, 0), Ant::Math::IntPoint(10, 20));
CHECK(rect.Contains(Ant::Math::IntPoint(10, 20)));
CHECK(rect.Intersected(Ant::Math::IntRect(Ant::Math::IntPoint(5, -5), Ant::Math::IntPoint(15, 5))).Max().Y() == 5);
CHECK(Ant::Math::IntRect::Empty().IsEmpty());
```

- [ ] **Step 2: Run red test**

Run:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
```

Expected: fail because `Ant/Math/IntVector.h` does not exist.

- [ ] **Step 3: Implement minimal integer types**

Add constexpr value types with getters, arithmetic, `Dot`, `Cross` for 3D, `Zero`, component clamp, normalized rectangle endpoints, inclusive `Contains`, `Intersects`, `Intersected`, `Unioned`, `Width`, `Height`, and `Size`.

- [ ] **Step 4: Run green verification**

Run the two per-task verification commands above. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/IntVector.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/IntVectorTests.cpp docs/superpowers/plans/2026-05-18-ue-math-stage1-api-breadth.md
git commit -m "feat: add integer math types"
```

### Task 2: Double Precision Surface

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/DoubleMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/DoubleMathTests.cpp`

- [ ] **Step 1: Write failing tests**

Add tests for `DoubleVector2`, `DoubleVector3`, `DoubleVector4`, `DoubleMatrix4x4::Identity`, and explicit conversion to float `Vector*`.

- [ ] **Step 2: Run red test**

Expected: fail because `Ant/Math/DoubleMath.h` does not exist.

- [ ] **Step 3: Implement double classes**

Mirror the existing float vector API where it matters for Stage 1: construction, getters, `+`, `-`, scalar `*`/`/`, `Dot`, length, normalization, near equality with double tolerance, and conversion helpers.

- [ ] **Step 4: Run green verification**

Run the two per-task verification commands above. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/DoubleMath.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/DoubleMathTests.cpp
git commit -m "feat: add double precision math surface"
```

### Task 3: 2D And Bounds Types

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/Bounds.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/BoundsTests.cpp`

- [ ] **Step 1: Write failing tests**

Add tests for `Box2D`, `BoxSphereBounds`, containment, intersection, expansion, include point, and construction from `Box`/`Sphere`.

- [ ] **Step 2: Run red test**

Expected: fail because `Ant/Math/Bounds.h` does not exist.

- [ ] **Step 3: Implement bounds types**

Keep behavior scalar and explicit: inclusive 2D boxes, 3D box/sphere combined bounds, and no hidden engine dependencies.

- [ ] **Step 4: Run green verification**

Run the two per-task verification commands above. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Bounds.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/BoundsTests.cpp
git commit -m "feat: add math bounds types"
```

### Task 4: Matrix Family Wrappers

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/MatrixTypes.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/MatrixTypesTests.cpp`

- [ ] **Step 1: Write failing tests**

Add tests for translation, scale, rotation, perspective, orthographic, and mirror matrix wrapper parity.

- [ ] **Step 2: Run red test**

Expected: fail because `Ant/Math/MatrixTypes.h` does not exist.

- [ ] **Step 3: Implement wrapper classes/functions**

Provide small named wrappers that derive no behavior from UE source and delegate to existing `Matrix4x4` semantics.

- [ ] **Step 4: Run green verification**

Run the two per-task verification commands above. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/MatrixTypes.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/MatrixTypesTests.cpp
git commit -m "feat: add matrix family wrappers"
```

### Task 5: Packed Color And Numeric Types

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Modify: `docs/architecture/math.md`
- Test: `tests/Math/PackedTypesTests.cpp`

- [ ] **Step 1: Write failing tests**

Add tests for `Float16Color`, `PackedNormal8`, and normalized unsigned/signed channel packing.

- [ ] **Step 2: Run red test**

Expected: fail because `Ant/Math/PackedTypes.h` does not exist.

- [ ] **Step 3: Implement packed types**

Use existing `Float16`, `Color`, and clamp helpers. Sanitize non-finite inputs before packing. Avoid image-module dependencies.

- [ ] **Step 4: Run green verification**

Run the two per-task verification commands above. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/PackedTypes.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/PackedTypesTests.cpp docs/architecture/math.md
git commit -m "feat: add packed math types"
```

### Task 6: Stage 1 Final Verification

**Files:**
- Modify: `docs/architecture/math.md`

- [ ] **Step 1: Re-read roadmap and update docs**

Ensure `docs/architecture/math.md` lists Stage 1 additions and keeps the remaining UE Math gaps honest.

- [ ] **Step 2: Run clean-room and dependency scans**

Run the final verification commands above. Expected: clean-room and dependency scans return no matches.

- [ ] **Step 3: Run full build and CTest**

Run the final build and CTest commands. Expected: all configured tests pass.

- [ ] **Step 4: Commit final doc touch if needed**

```powershell
git add docs/architecture/math.md
git commit -m "docs: update math stage 1 surface"
```

Skip this commit if Task 5 already updated the docs and no final diff remains.
