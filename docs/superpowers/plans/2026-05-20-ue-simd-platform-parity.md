# UE SIMD Platform Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans before extending this plan. Track implementation with checkbox syntax.

**Goal:** Close the first SIMD/Platform gap against UE Math by turning Ant's current SSE2 pilot into a UE-shaped vector register layer with scalar reference parity, platform capability scaffolding, and clear follow-up hooks for vectorized Matrix/Quat/Transform and SoA/ISPC paths.

**Branch:** `codex/ue-simd-platform-parity`

**Workspace:** `G:\AntEngine\.worktrees\ue-simd-platform-parity`

**Build Tool:** `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` with `windows-vs2026` presets.

**Architecture:** Keep scalar implementations as the canonical behavior and make every SIMD backend prove lane-for-lane parity against scalar tests. Extend `VectorRegister.h` in small steps before splitting backend files, because the current Ant API is still compact and easy to validate. Do not introduce ISPC as a required build dependency in this stage; add SoA and ISPC-shaped headers as optional seeds only.

**Tech Stack:** C++20 header-first Runtime Math APIs, Catch2 tests through `AntMathTests`, optional compiler feature gates for SSE2/NEON, scalar/register-backed SoA seeds, and documentation-only ISPC planning until a later build-system stage.

---

## Gap Baseline

UE coverage found in this area:
- `Runtime/Core/Public/Math/VectorRegister.h` selects NEON, SSE, or FPU vector math headers and exposes float, double, integer, persistent, and mask-oriented register types.
- `UnrealMathSSE.h`, `UnrealMathNeon.h`, `UnrealMathFPU.h`, `UnrealMathVectorCommon.h.inl`, and `UnrealMathVectorConstants.h.inl` provide a broad register API: load/store variants, replicate, swizzle, shuffle, permute, comparisons, bitwise ops, dot/cross, matrix transpose helpers, and typed constants.
- `GenericPlatformMath.h` plus platform headers such as Windows, Android, iOS, Linux, Mac, and Clang layers provide platform math aliases and capability-specific overrides.
- `TransformVectorized.h/.cpp` stores transform data in persistent vector registers and implements transform multiply, inverse, relative transform, blend, and matrix conversion on top of register operations.
- `Math/*.isph`, `Aossoa.isph`, `Soaaos.isph`, and runtime `.ispc` files provide a second batch/SoA path used by animation, skinning, Chaos, and math-heavy systems.

Ant now has:
- `SimdDetection.h` with compile-time SSE2 and NEON feature gates, plus
  `PlatformMathCapabilities` reporting those gates through `PlatformMath`.
- `VectorRegister4f` selecting SSE2 on x86/x64 and scalar fallback otherwise;
  `VectorRegisterBackend` reports `Scalar`, `Sse2`, or `NeonScalar`.
- Scalar reference coverage for `VectorRegister4f`, `VectorRegister4d`, and
  `VectorRegister4i`, including load/store, load1/load2/load3/load3w1,
  replicate, swizzle, shuffle, arithmetic, min/max, multiply-add, compare,
  select, dot/cross/normalize where type-appropriate, and bitwise helpers for
  float/int lanes.
- Explicit `VectorMask4f` and `VectorMask4d` all-bits mask helpers.
- Focused tests for vector registers, masks, backend naming, platform
  capability reporting, vectorized matrix/quaternion helpers, vectorized
  transform helpers, and four-wide SoA helpers.
- `VectorizedMath.h`, `TransformVectorized.h`, and `SoAMath.h` as opt-in
  correctness seeds that bridge register data through the canonical scalar
  math types.

Current remaining pieces:
- NEON is detected but still scalar-backed through `NeonScalar`; there is no
  dedicated ARM intrinsic backend yet.
- SSE2 is the only real intrinsic backend. There are no SSE4/FMA/AVX
  specializations or runtime CPU feature dispatch layers.
- `VectorRegister4d` and `VectorRegister4i` are scalar reference types, not
  production SIMD backends.
- Ant still lacks UE-like persistent aligned register wrappers,
  `VectorRegister2d`, `VectorRegister2i64`, `VectorRegister4x4f`,
  `TVectorRegisterType<T>`, broad constant sets, and a formal SIMD alignment
  policy surface.
- Vector register helpers remain narrower than UE for conversion loads/stores,
  streamed and partial stores, abs/negate/NMSUB variants, control-register and
  flush-to-zero helpers, richer compare/test APIs, vector trig/log/exp, and
  wider permute/shuffle families.
- `VectorizedMath.h` and `TransformVectorized.h` are correctness bridges, not
  hot-path replacements for scalar Matrix/Quaternion/Transform behavior.
- `SoAMath.h` is a four-wide C++ portability baseline, not a full UE-style ISPC
  AoS/SoA target-width system.
- Platform math still lacks UE's generic/platform/compiler override hierarchy.

## Subagent Review Notes

Two read-only review agents checked UE and Ant after this plan was opened:
- UE review confirmed that the highest-value next step is a public register API
  inventory/skeleton before wiring high-level Transform fast paths.
- Ant review confirmed that P0 should stay inside `PlatformMath` and
  `VectorRegister`; Matrix, Quaternion, and Transform should remain scalar until
  backend choice, masks, integer registers, and parity tests are stable.
- Both reviews called out platform/SIMD detection as an early extraction point,
  because the current SSE2 macro lives inside `VectorRegister.h` and would make
  NEON/SSE4/AVX growth messy.

## Task 0: P0 SIMD Detection and Backend Parity Harness

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/SimdDetection.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Create: `tests/Math/VectorRegisterBackendTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] Extract compile-time SIMD feature checks into `SimdDetection.h`:

```cpp
#pragma once

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    #define ANT_MATH_SIMD_HAS_SSE2 1
#else
    #define ANT_MATH_SIMD_HAS_SSE2 0
#endif

#if defined(__ARM_NEON) || defined(__ARM_NEON__) || defined(_M_ARM64)
    #define ANT_MATH_SIMD_HAS_NEON 1
#else
    #define ANT_MATH_SIMD_HAS_NEON 0
#endif

namespace Ant::Math
{
    struct SimdDetection
    {
        static constexpr bool HasSse2 = ANT_MATH_SIMD_HAS_SSE2 != 0;
        static constexpr bool HasNeon = ANT_MATH_SIMD_HAS_NEON != 0;
    };
}
```

- [x] Update `VectorRegister.h` to include `SimdDetection.h` and use
  `ANT_MATH_SIMD_HAS_SSE2` instead of a local macro.
- [x] Add `VectorRegisterBackend::NeonScalar` only if NEON is detected and SSE2
  is not selected; keep it mapped to scalar until the real NEON backend lands.
- [x] Add backend tests for compile-time detection, backend enum, and backend
  name. Accept `"SSE2"`, `"Scalar"`, or `"NEON-Scalar"`.
- [x] Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug`
- [x] Run: `G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure`
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/SimdDetection.h engine/Runtime/Math/include/Ant/Math/VectorRegister.h engine/Runtime/Math/CMakeLists.txt tests/Math/VectorRegisterBackendTests.cpp tests/CMakeLists.txt
git commit -m "feat: add simd detection harness"
```

## Task 1: P0 Scalar Register Taxonomy and Mask API

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Test: `tests/Math/VectorRegisterTests.cpp`
- Test: `tests/Math/VectorRegisterDoubleTests.cpp`

- [x] Add scalar-first public types for masks and integers:

```cpp
namespace Ant::Math
{
    class VectorMask4f;
    class VectorMask4d;
    class ScalarVectorRegister4i;

    using VectorRegister4i = ScalarVectorRegister4i;
}
```

- [x] Implement `VectorMask4f` and `VectorMask4d` as explicit lane masks with all-bits true/zero false storage. Keep conversion between mask and register explicit so old compare/select behavior remains readable.

```cpp
class VectorMask4f
{
public:
    static constexpr VectorMask4f Make(bool x, bool y, bool z, bool w) noexcept;
    static constexpr VectorMask4f AllTrue() noexcept;
    static constexpr VectorMask4f AllFalse() noexcept;
    constexpr bool Lane(std::size_t index) const noexcept;
    constexpr std::uint32_t Bits(std::size_t index) const noexcept;
};
```

- [x] Implement `ScalarVectorRegister4i` with `Make`, `Load`, `Store`, `Lane`, `Min`, `Max`, `And`, `Or`, `Xor`, `AndNot`, `CompareEqual`, `CompareGreater`, `Select`, `operator+`, `operator-`, and `operator*`.
- [x] Add tests that assert mask bit layout is stable: false lanes store `0x00000000`, true lanes store `0xffffffff` for float masks and `0xffffffffffffffff` for double masks.
- [x] Add tests that `VectorRegister4i` arithmetic, bitwise operations, compare, and select match expected per-lane integer results.
- [x] Run: `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug`
- [x] Run: `G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure`
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/Math/VectorRegisterTests.cpp tests/Math/VectorRegisterDoubleTests.cpp
git commit -m "feat: add scalar vector mask and integer registers"
```

## Task 2: P0 Load Store Replicate Swizzle Shuffle

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Test: `tests/Math/VectorRegisterTests.cpp`
- Test: `tests/Math/VectorRegisterDoubleTests.cpp`

- [x] Add scalar reference APIs to `ScalarVectorRegister4f`, `ScalarVectorRegister4d`, and `ScalarVectorRegister4i`:

```cpp
static RegisterT LoadAligned(const LaneT* values) noexcept;
static RegisterT Load1(const LaneT* value) noexcept;
static RegisterT Load2(const LaneT* values) noexcept;
static RegisterT Load3(const LaneT* values) noexcept;
static RegisterT Load3W1(const LaneT* values) noexcept;
static RegisterT Replicate(LaneT value) noexcept;
template <std::size_t X, std::size_t Y, std::size_t Z, std::size_t W>
static RegisterT Swizzle(const RegisterT& value) noexcept;
template <std::size_t AX, std::size_t AY, std::size_t BZ, std::size_t BW>
static RegisterT Shuffle(const RegisterT& a, const RegisterT& b) noexcept;
```

- [x] Keep lane indexes compile-time checked with `static_assert(index < 4)` inside each template.
- [x] Add tests for `Load1`, `Load2`, `Load3`, `Load3W1`, `Replicate`, `Swizzle<2, 1, 0, 3>`, and `Shuffle<0, 3, 1, 2>` on float, double, and integer registers.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/Math/VectorRegisterTests.cpp tests/Math/VectorRegisterDoubleTests.cpp
git commit -m "feat: add vector register load and shuffle helpers"
```

## Task 3: P0 Double Register Compare Select and Vector Helpers

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Test: `tests/Math/VectorRegisterDoubleTests.cpp`

- [x] Add `CompareGreater`, `CompareGreaterEqual`, `CompareLess`, `CompareLessEqual`, `CompareEqual`, `CompareNotEqual`, and `Select` to `ScalarVectorRegister4d`.
- [x] Add `Cross3` and `Normalize3` to `ScalarVectorRegister4d` so the double path matches the float path.
- [x] Add tests for double compare/select mask behavior, cross product, zero-vector normalize, and non-zero normalize.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/Math/VectorRegisterDoubleTests.cpp
git commit -m "feat: complete scalar double vector register helpers"
```

## Task 4: P1 SSE2 Backend Parity for the New API

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Test: `tests/Math/VectorRegisterTests.cpp`

- [x] Mirror the new `Load*`, `Replicate`, `Swizzle`, `Shuffle`, mask, bitwise, compare-not-equal, and compare-less-equal APIs on `Sse2VectorRegister4f`.
- [x] Implement float swizzle/shuffle with `_mm_shuffle_ps` where possible and keep a scalar-store fallback only for cases SSE2 cannot express cleanly.
- [x] Add tests that compare public `VectorRegister4f` against `ScalarVectorRegister4f` for every new API.
- [x] Keep `VectorRegister4d` scalar in this task; do not fake an SSE2 double backend until the API is proven.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/Math/VectorRegisterTests.cpp
git commit -m "feat: extend sse2 vector register parity"
```

## Task 5: P1 Platform Capability and NEON Scaffold

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/PlatformMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Test: `tests/Math/PlatformMathTests.cpp`
- Test: `tests/Math/VectorRegisterTests.cpp`

- [x] Add platform capability constants without changing public math behavior:

```cpp
struct PlatformMathCapabilities
{
    bool HasSse2;
    bool HasNeon;
    bool HasVectorRegister4f;
    bool HasVectorRegister4d;
};
```

- [x] Add `PlatformMath::GetCapabilities()` and test that the returned flags match compile-time backend selection.
- [x] Add `VectorRegisterBackend::NeonScalar` and `ANT_MATH_SIMD_HAS_NEON` detection for ARM/ARM64 compilers, but keep NEON mapped to scalar until a dedicated backend is implemented.
- [x] Add a `GetVectorRegisterBackendName()` test that accepts `"Scalar"`, `"SSE2"`, or `"NEON-Scalar"` depending on compile-time gates.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/PlatformMath.h engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/Math/PlatformMathTests.cpp tests/Math/VectorRegisterTests.cpp
git commit -m "feat: add simd platform capability scaffold"
```

## Task 6: P2 Matrix and Quaternion Register Helper Seed

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/VectorizedMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Test: `tests/Math/VectorizedMathTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] Add a header-only helper surface that uses `VectorRegister4f` but does not replace existing `Matrix` or `Quaternion` storage.
- [x] Implement focused helpers:

```cpp
namespace Ant::Math::Vectorized
{
    Matrix4x4 MakeMatrixFromRows(VectorRegister4f row0, VectorRegister4f row1, VectorRegister4f row2, VectorRegister4f row3) noexcept;
    void LoadMatrixRows(const Matrix4x4& matrix, VectorRegister4f& row0, VectorRegister4f& row1, VectorRegister4f& row2, VectorRegister4f& row3) noexcept;
    Quaternion NormalizeQuaternion(VectorRegister4f quat) noexcept;
    VectorRegister4f MultiplyQuaternion(VectorRegister4f a, VectorRegister4f b) noexcept;
}
```

- [x] Add tests comparing matrix row load/store and quaternion multiply/normalize against existing scalar `Matrix4x4` and `Quaternion` behavior.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/VectorizedMath.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/VectorizedMathTests.cpp tests/CMakeLists.txt
git commit -m "feat: add vectorized matrix quaternion helper seed"
```

## Task 7: P2 Transform Vectorized Seed

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/TransformVectorized.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Test: `tests/Math/TransformVectorizedTests.cpp`
- Modify: `tests/CMakeLists.txt`

- [x] Add `TransformVectorized` as an opt-in helper object with `VectorRegister4f` storage for rotation, translation, and scale. Keep existing `Transform` as the canonical public value type.
- [x] Implement `FromTransform`, `ToTransform`, `Blend`, `Multiply`, `TransformPosition`, and `TransformVector`.
- [x] Add tests comparing every helper against existing scalar `Transform` behavior with translation, non-uniform scale, rotation, and identity cases.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/TransformVectorized.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/TransformVectorizedTests.cpp tests/CMakeLists.txt
git commit -m "feat: add transform vectorized seed"
```

## Task 8: P2 SoA and ISPC Direction Record

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/SoAMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Test: `tests/Math/SoAMathTests.cpp`
- Modify: `tests/CMakeLists.txt`
- Modify: `docs/architecture/math.md`

- [x] Add `SoAFloat3x4` and `SoAQuat4` helpers for four-wide batch loads/stores from AoS arrays.
- [x] Implement only scalar/register-backed four-lane conversions in this stage. Do not add an ISPC compiler requirement.
- [x] Add tests for AoS-to-SoA-to-AoS round trips and four-wide vector add/multiply operations.
- [x] Update the Math architecture document to state that ISPC remains optional future acceleration and the scalar/register SoA path is the current portability baseline.
- [x] Run the same build and `ctest` commands from Task 1.
- [x] Commit:

```bash
git add engine/Runtime/Math/include/Ant/Math/SoAMath.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/Math/SoAMathTests.cpp tests/CMakeLists.txt docs/architecture/math.md
git commit -m "feat: add soa math parity seed"
```

## Task 9: Final Verification and Gap Refresh

**Files:**
- Modify: `docs/architecture/math.md`
- Modify: `docs/superpowers/plans/2026-05-20-ue-simd-platform-parity.md`

- [x] Run full verification:

```bash
G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --preset windows-vs2026
G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug
G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure
git diff --check
```

- [x] Re-scan UE files listed in the gap baseline and update this section with the remaining gaps.
- [x] Expected remaining gaps after this plan: real NEON intrinsics, SSE4/FMA/AVX specializations, full double SIMD backend, complete UE-style vector constants, production ISPC build integration, and broad adoption by animation/physics/render systems.

Remaining SIMD/Platform gaps after this pass:

- Ant has scalar reference behavior plus an SSE2 float pilot; UE has broader FPU/SSE/NEON platform layers and higher instruction-set specialization families.
- NEON is detected but still scalar-backed.
- `VectorRegister4d` and `VectorRegister4i` remain scalar reference types; Ant still lacks UE-like 2-wide double, int64, 4x4 register block, persistent aligned register, and explicit SIMD alignment policy surfaces.
- `PlatformMath` still lacks UE-style platform override layers, runtime CPU feature dispatch, half-float vector load/store helpers, and broad intrinsic-specialized math coverage.
- Vector register helpers remain partial versus UE: constants, abs/negate/NMSUB-style operations, streamed/partial stores, float/double conversion stores, control-register/FTZ helpers, vector trig/log/exp, richer compare/test helpers, and more permute/shuffle variants are still missing.
- `VectorizedMath.h` and `TransformVectorized.h` are bridges through canonical scalar types, not true vectorized hot paths. `TransformVectorized` stores TRS only and does not preserve scalar `Transform` matrix override/shear state.
- `SoAMath.h` is a four-wide C++ portability baseline, not a full UE-style ISPC AoS/SoA target-width system.

Recommended next SIMD-specific implementation order:

1. Build a real NEON `VectorRegister4f` backend behind the existing
   `ANT_MATH_SIMD_HAS_NEON` gate and run the existing scalar parity tests
   against it before adding new API.
2. Add the missing register taxonomy and constants: persistent aligned
   registers, `VectorRegister2d`, `VectorRegister2i64`, `VectorRegister4x4f`,
   `TVectorRegisterType<T>`, and typed constant families.
3. Expand the register API in parity-tested slices: conversion stores,
   streamed/partial stores, abs/negate/NMSUB helpers, richer compare/test
   helpers, and vector trig/log/exp wrappers.
4. Turn the Matrix/Quaternion/Transform helpers into real hot-path candidates
   only after a consumer appears. The first consumer-driven pass should cover
   transform inverse, relative transform, matrix conversion, and matrix
   override/shear preservation.
5. Introduce ISPC build integration only with a concrete animation, physics, or
   renderer consumer and matching scalar/register behavior tests.

- [x] Commit:

```bash
git add docs/architecture/math.md docs/superpowers/plans/2026-05-20-ue-simd-platform-parity.md
git commit -m "docs: refresh simd platform parity gap"
```
