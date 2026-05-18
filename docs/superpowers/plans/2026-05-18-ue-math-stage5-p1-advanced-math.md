# UE Math Stage 5 P1 Advanced Math Implementation Plan

Goal: implement the P1 post-P0 Math backlog as focused, clean-room,
header-only modules that remain independent from Application, RHI, RenderCore,
Renderer, scene, editor, and gameplay modules.

## Scope

- `Interval.h` and `RangeSet.h`: open/closed scalar intervals and normalized
  multi-range set operations.
- `PolynomialRootSolver.h`: sorted unique real roots for low-degree
  polynomials.
- `GuardedInt.h`: checked integer arithmetic for size/count/index boundaries.
- `SHMath.h`: low-order scalar spherical harmonic basis and coefficient helpers.
- `DualQuat.h`: rigid dual-quaternion transform helpers.

## Execution

- Use TDD per module: add focused Catch2 tests, verify red, implement minimal
  public header, verify green.
- Keep module implementations in `engine/Runtime/Math/include/Ant/Math`.
- Keep tests in `tests/Math`.
- Register all public headers in `engine/Runtime/Math/CMakeLists.txt`.
- Register all tests in `tests/CMakeLists.txt`.
- Add public includes to `engine/Runtime/Math/include/Ant/Math/Math.h`.
- Update `docs/architecture/math.md` after implementation to describe the Stage
  5 P1 surface and remaining UE Math gaps.

## Verification

```powershell
git diff --check
rg -n "FVector|FQuat|FMatrix|FRotator|FTransform|UE::Math|CoreMinimal|UnrealMath|D:\\Epic|UE_5" engine\Runtime\Math tests\Math docs\architecture\math.md
rg -n "#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)" engine\Runtime\Math
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```
