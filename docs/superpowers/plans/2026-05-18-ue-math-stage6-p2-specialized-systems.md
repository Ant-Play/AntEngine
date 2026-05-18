# UE Math Stage 6 P2 Specialized Systems Implementation Plan

Goal: implement a first clean-room P2 Math pass that adds specialized systems
called out by the UE Math convergence roadmap while keeping each module focused,
testable, and independent from Application, RHI, RenderCore, Renderer, scene,
editor, and gameplay modules.

## Scope

- `TransformCalculus.h`: typed transform algebra helpers for translation,
  rotation, scale, and rigid transforms.
- `BasicMathExpressionEvaluator.h`: a small deterministic math expression
  parser/evaluator for console/editor-style numeric input.
- `Int128.h` and `BigInt.h`: MSVC-compatible larger integer utilities beyond
  checked native integer arithmetic.
- `DoubleFloat.h`: split high/low precision scalar and vector helpers for
  large-coordinate math experiments.

## Execution

- Use TDD per module: add focused Catch2 tests, verify red, implement minimal
  public header, verify green.
- Keep implementations header-only under `engine/Runtime/Math/include/Ant/Math`.
- Keep tests in `tests/Math`.
- Register all public headers in `engine/Runtime/Math/CMakeLists.txt`.
- Register all tests in `tests/CMakeLists.txt`.
- Add public includes to `engine/Runtime/Math/include/Ant/Math/Math.h`.
- Update `docs/architecture/math.md` and the convergence roadmap after
  implementation.

## Verification

```powershell
git diff --check
Get-ChildItem -Path engine\Runtime\Math,tests\Math -Recurse -File | Select-String -SimpleMatch -Pattern 'FVector','FQuat','FMatrix','FRotator','FTransform','UE::Math','CoreMinimal','UnrealMath','D:\Epic','UE_5'
Select-String -Path docs\architecture\math.md -SimpleMatch -Pattern 'FVector','FQuat','FMatrix','FRotator','FTransform','UE::Math','CoreMinimal','UnrealMath','D:\Epic','UE_5'
Get-ChildItem -Path engine\Runtime\Math -Recurse -File | Select-String -Pattern '#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)'
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```
