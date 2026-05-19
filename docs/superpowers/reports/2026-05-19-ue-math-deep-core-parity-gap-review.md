# UE Math Deep Core Parity Gap Review

Date: 2026-05-19
Branch: `codex/ue-math-deep-core-parity`

## Covered In This Branch

- `TMatrix4x4<T>` now has determinant, safe inverse, fast inverse alias, NaN/non-finite checks, near-equality, scaled/unit axis access, axis mutation, scaling extraction/removal, scale-vector queries, max/min axis scale, and mirror-axis mutation.
- Projection and frustum matrix coverage now includes reversed-Z perspective/orthographic factories, off-center reversed-Z orthographic, clip projection wrapper, and near/far/left/right/top/bottom frustum plane extraction.
- `TTransform<T>` now has matrix-with-scale helpers, inverse matrix-with-scale, relative transform and reverse-relative APIs, matrix-path negative-scale helpers, TRS validity checks, rotation normalization, blend, weighted accumulate, shortest-rotation accumulate, additive-scale accumulate, and identity-blend accumulation.
- `TVector2<T>`, `TVector3<T>`, and `TVector4<T>` now report non-finite values through `ContainsNaN()`. `TVector3<T>` now has UE-style axis constants, projection helpers, plane projection helpers, plane mirror, best-axis generation, and orthonormal-basis construction.
- `TQuat<T>` now has non-finite checks, unrotate, angular distance, find-between helpers, log/exp, squad and squad full-path helpers, tangent calculation, swing/twist decomposition, and twist-angle extraction.
- `TRotator<T>` now has grid snap, orientation-correct inverse, winding/remainder split, raw additive angle helper, zero check through clamped axes, MatrixAxis component get/set, byte/short axis compression, and range lerp that preserves winding instead of using shortest path.

## Still Intentionally Absent

- SIMD/vector-register parity for the new high-level APIs. The current branch keeps scalar template implementations.
- UE serialization, text import/export, string parsing, network quantization wrappers, and archive integration for Vector/Quat/Rotator/Transform.
- Exact UE memory-layout compatibility, platform intrinsic specializations, and vectorized transform paths.
- Full matrix family parity beyond the active `TMatrix4x4<T>` surface, such as specialized clip/mirror matrices for every UE constructor variant.
- Direct VQS fast paths for `TTransform<T>` relative composition when scale is non-negative. Ant currently uses matrix-with-scale for exact row-vector consistency in the new relative helpers.
- Exhaustive edge-case parity for degenerate projection/frustum matrices, antipodal quaternion squad paths, and handedness/sign choices in generated orthonormal bases.
- UE's broader animation compression and additive animation ecosystem around transform blending.

## High-Risk Areas

- Negative scale and shear: `TTransform<T>::FromMatrix()` preserves the original matrix through an override, while new blend/accumulate APIs intentionally return to TRS component semantics. This is appropriate for animation-style APIs but is not a promise of preserving arbitrary shear.
- Quaternion interpolation: `Slerp()` remains shortest-path, while `SquadFullPath()` uses a no-flip helper. Ant now exposes both surfaces, but long-arc edge cases around nearly antipodal quaternions should receive more tests before animation systems rely on them.
- Rotator inverse and range behavior: `GetInverse()` is orientation-correct through quaternion conversion, while `LerpRange()` preserves winding by direct component lerp. These are deliberately different tools and should stay documented.
- Header dependencies: `Rotator.h` now depends on `MatrixAxis` from `Matrix.h`, and Vector plane overload definitions live in `Geometry.h` to avoid incomplete `TPlane<T>` use. Future header reshuffles should preserve those boundaries.
- Precision drift: `WorldReal` is currently `double`, and many tests use tight tolerances. Future float-oriented aliases should keep dedicated coverage rather than assuming the double path proves float behavior.

## Verification

Fresh Task 8 verification:

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --preset windows-vs2026
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
git diff --check
```

Result: configure succeeded, Debug build succeeded, CTest passed `8/8`, and `git diff --check` reported no whitespace errors.
