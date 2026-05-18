# UE Math Stage 3 Platform Performance Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a UE-like platform math and vector-register layer to AntEngine Math while keeping scalar reference behavior testable and clean-room.

**Architecture:** Stage 3 keeps public Math headers dependency-light and portable. `PlatformMath.h` wraps common scalar operations behind a stable Ant namespace; `VectorRegister.h` exposes a 4-float register API with scalar reference semantics and a narrow SSE2 implementation when the compiler target supports it.

**Tech Stack:** C++20, AntEngine Runtime Math, MSVC/Windows preset, Catch2 `AntMathTests`.

---

## File Structure

- Create `engine/Runtime/Math/include/Ant/Math/PlatformMath.h`: scalar platform math facade for trig, sqrt, rounding, finite/NaN, and integer bit helpers.
- Create `tests/Math/PlatformMathTests.cpp`: wrapper behavior, edge cases, and integer helpers.
- Create `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`: `ScalarVectorRegister4f`, optional SSE2-backed `VectorRegister4f`, load/store, arithmetic, min/max, reciprocal, sqrt, dot, and backend reporting.
- Create `tests/Math/VectorRegisterTests.cpp`: scalar reference behavior and public backend output equivalence.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h`: include new headers.
- Modify `engine/Runtime/Math/CMakeLists.txt`: register new headers.
- Modify `tests/CMakeLists.txt`: register new tests.
- Modify `docs/architecture/math.md`: document Stage 3 additions and remaining gaps.

## Per-Task Verification

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\AntEngine\.worktrees\ue-math-stage3-platform-performance\out\build\windows-vs2026\tests\Debug\AntMathTests.exe'
```

## Final Verification

```powershell
git diff --check
rg -n "FVector|FQuat|FMatrix|FRotator|FTransform|UE::Math|CoreMinimal|UnrealMath|D:\\Epic|UE_5" engine\Runtime\Math tests\Math docs\architecture\math.md
rg -n "#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)" engine\Runtime\Math
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

### Task 1: PlatformMath Scalar Facade

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/PlatformMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/PlatformMathTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove:
- `PlatformMath::Sin`, `Cos`, `Tan`, `Atan2`, `Sqrt`, `InvSqrt`, and `Pow` match expected scalar behavior.
- `FloorToInt`, `CeilToInt`, `RoundToInt`, `TruncToInt`, `Fractional`, and `Modulo` cover positive and negative inputs.
- `IsFinite`, `IsNaN`, and `IsNearlyZero` expose predictable validity checks.
- `IsPowerOfTwo`, `RoundUpToPowerOfTwo`, `CountLeadingZeros32`, and `CountTrailingZeros32` cover integer helper behavior.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/PlatformMath.h` does not exist.

- [ ] **Step 3: Implement minimal facade**

Use standard C++ math functions and portable integer loops. Keep the API static and header-only.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add docs/superpowers/plans/2026-05-18-ue-math-stage3-platform-performance.md engine/Runtime/Math/include/Ant/Math/PlatformMath.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/PlatformMathTests.cpp
git commit -m "feat: add platform math facade"
```

### Task 2: VectorRegister4f Scalar Reference And SSE2 Pilot

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/VectorRegisterTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove:
- `ScalarVectorRegister4f::Make`, `Load`, `Store`, lane access, arithmetic, min/max, sqrt, reciprocal, and dot products.
- Public `VectorRegister4f` produces the same values as the scalar reference for deterministic inputs.
- `GetVectorRegisterBackend()` returns either `Scalar` or `Sse2`.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/VectorRegister.h` does not exist.

- [ ] **Step 3: Implement scalar reference and SSE2 pilot**

Keep scalar implementation first. When SSE2 is available on the compiler target, use intrinsics for public `VectorRegister4f`; otherwise alias to scalar.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/VectorRegister.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/VectorRegisterTests.cpp
git commit -m "feat: add vector register facade"
```

### Task 3: Stage 3 Docs And Final Verification

**Files:**
- Modify: `docs/architecture/math.md`

- [ ] **Step 1: Document Stage 3 additions**

Add the platform/performance layer to the Math policy and keep the UE gap list honest.

- [ ] **Step 2: Run final verification**

Run all final verification commands above.

- [ ] **Step 3: Commit docs if changed**

```powershell
git add docs/architecture/math.md
git commit -m "docs: update math stage 3 surface"
```
