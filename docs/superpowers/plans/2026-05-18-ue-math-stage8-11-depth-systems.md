# UE Math Stage 8-11 Depth Systems Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deepen AntEngine Math toward UE-style query, spatial, render-packing, LWC, platform, and SIMD foundations without destabilizing the existing scalar math surface.

**Architecture:** Keep the first pass header-only and tightly scoped. Existing geometry queries remain compatible, while new structured result types, a static AABB tree, render-relative matrix helpers, packed formats, and vector-register helpers fill the next UE Math gaps with focused tests.

**Tech Stack:** C++20, Ant::Math headers, Catch2, CMake 4.3.2 from `G:\cmake-4.3.2-windows-x86_64`, Visual Studio 2026 presets.

---

## Verification Commands

Run these from `G:\AntEngine\.worktrees\ue-math-stage8-11-depth-systems` after each implementation task:

```powershell
& G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --preset windows-vs2026
& G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug
& G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure
```

Expected: CMake configures with `Visual Studio 18 2026`, build exits 0, and CTest reports `100% tests passed`.

## File Structure

- Modify: `engine/Runtime/Math/include/Ant/Math/GeometryQueries.h`
  - Add `RaycastHit`, `DistanceQueryResult`, resultful raycasts, and closest-point helpers.
- Create: `engine/Runtime/Math/include/Ant/Math/StaticAABBTree.h`
  - Add a deterministic static broadphase tree with include/exclude query filters.
- Create: `engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h`
  - Add double-to-float render-relative matrix conversion helpers.
- Modify: `engine/Runtime/Math/include/Ant/Math/Color.h`
  - Add UE-style quantize and reinterpret helpers.
- Modify: `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`
  - Add `PackedRGBA16UNorm` and `PackedRGB10A2UNorm`.
- Modify: `engine/Runtime/Math/include/Ant/Math/PlatformMath.h`
  - Add `SinCos`, 64-bit bit helpers, log2 helpers, and power-of-two rounding.
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
  - Add scalar/public compare-select, multiply-add, cross/normalize helpers, and `ScalarVectorRegister4d`.
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
  - Include new public headers.
- Modify: `engine/Runtime/Math/CMakeLists.txt`
  - Register new public headers.
- Modify: `tests/CMakeLists.txt`
  - Register new Math tests.
- Modify: `tests/Math/GeometryQueriesTests.cpp`
- Create: `tests/Math/StaticAABBTreeTests.cpp`
- Modify: `tests/Math/ColorTests.cpp`
- Modify: `tests/Math/PackedTypesTests.cpp`
- Create: `tests/Math/RenderRelativeMatrixTests.cpp`
- Modify: `tests/Math/PlatformMathTests.cpp`
- Modify: `tests/Math/VectorRegisterTests.cpp`
- Create: `tests/Math/VectorRegisterDoubleTests.cpp`

---

### Task 1: Stage 8 Geometry Query Depth

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/GeometryQueries.h`
- Modify: `tests/Math/GeometryQueriesTests.cpp`

- [ ] **Step 1: Add failing tests for structured raycasts**

Add tests that call:

```cpp
RaycastSphere(Ray(Vector3(-5.0f, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f)), Sphere(Vector3::Zero(), 1.0f));
RaycastBox(Ray(Vector3(0.0f, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f)), Box(Vector3(-1.0f, -1.0f, -1.0f), Vector3(1.0f, 1.0f, 1.0f)));
RaycastPlane(Ray(Vector3(0.0f, 0.0f, 3.0f), Vector3(0.0f, 0.0f, -1.0f)), Plane(Vector3(0.0f, 0.0f, 1.0f), 0.0f));
RaycastTriangle(Ray(Vector3(0.25f, 0.25f, 2.0f), Vector3(0.0f, 0.0f, -1.0f)), a, b, c);
```

Expected fields:

```cpp
CHECK(hit.Hit);
CHECK(hit.Time == Catch::Approx(expectedTime));
CHECK(hit.Point.IsNearlyEqual(expectedPoint));
CHECK(hit.Normal.IsNearlyEqual(expectedNormal));
```

- [ ] **Step 2: Implement result types and raycasts**

Add to `GeometryQueries.h`:

```cpp
struct RaycastHit
{
    bool Hit = false;
    float Time = 0.0f;
    Vector3 Point = Vector3::Zero();
    Vector3 Normal = Vector3::Zero();
};

struct DistanceQueryResult
{
    float DistanceSquared = 0.0f;
    Vector3 ClosestPointA = Vector3::Zero();
    Vector3 ClosestPointB = Vector3::Zero();
};
```

Implement `RaycastPlane`, `RaycastSphere`, `RaycastBox`, `RaycastTriangle`, `ClosestPointOnBox`, and `PointDistToBoxSquared`. Raycasts return a miss for zero-direction rays, negative max distance, and degenerate triangles; rays starting inside a primitive return `Time == 0.0f` with a stable outward normal.

- [ ] **Step 3: Verify Stage 8**

Run the three verification commands. Expected: all existing and new Math tests pass.

- [ ] **Step 4: Commit Stage 8**

```powershell
git add engine/Runtime/Math/include/Ant/Math/GeometryQueries.h tests/Math/GeometryQueriesTests.cpp
git commit -m "feat: deepen math geometry queries"
```

---

### Task 2: Stage 9 Spatial And Collision Query Foundations

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/StaticAABBTree.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Create: `tests/Math/StaticAABBTreeTests.cpp`

- [ ] **Step 1: Add failing static tree tests**

Cover deterministic behavior:

```cpp
Ant::Math::StaticAABBTree tree;
tree.Build({
    { 1, Box(Vector3(-1.0f), Vector3(1.0f)), 0x1u },
    { 2, Box(Vector3(4.0f), Vector3(6.0f)), 0x2u },
});
CHECK(tree.Query(Box(Vector3(-2.0f), Vector3(2.0f))) == std::vector<std::uint64_t>{ 1 });
CHECK(tree.Query(Sphere(Vector3(5.0f, 5.0f, 5.0f), 0.5f)) == std::vector<std::uint64_t>{ 2 });
CHECK(tree.Query(Box(Vector3(-2.0f), Vector3(7.0f)), QueryFilter{ 0x2u, 0u }) == std::vector<std::uint64_t>{ 2 });
CHECK(tree.Query(Box(Vector3(-2.0f), Vector3(7.0f)), QueryFilter{ 0xffffffffu, 0x2u }) == std::vector<std::uint64_t>{ 1 });
```

Also test `Clear`, empty query, rebuild replacing entries, duplicate-free results, inverted input bounds normalization, and zero-size boxes.

- [ ] **Step 2: Implement `StaticAABBTree`**

Public API:

```cpp
struct QueryFilter
{
    std::uint32_t IncludeMask = 0xffffffffu;
    std::uint32_t ExcludeMask = 0u;
    constexpr bool Allows(std::uint32_t mask) const noexcept;
};

class StaticAABBTree
{
public:
    using ElementId = std::uint64_t;
    struct Entry { ElementId Id; Box Bounds; std::uint32_t FilterMask = 0xffffffffu; };

    void Build(const std::vector<Entry>& entries);
    void Clear() noexcept;
    std::size_t Count() const noexcept;
    std::vector<ElementId> Query(const Box& bounds, QueryFilter filter = {}) const;
    std::vector<ElementId> Query(const Sphere& sphere, QueryFilter filter = {}) const;
};
```

Implementation rules: normalize all boxes, split nodes by largest center-axis median, leaf size 4, preserve deterministic ascending element order, and OR child masks for cheap filter culling.

- [ ] **Step 3: Wire public header and tests**

Include `StaticAABBTree.h` from `Math.h`, add the header to `engine/Runtime/Math/CMakeLists.txt`, and add `Math/StaticAABBTreeTests.cpp` to `AntMathTests`.

- [ ] **Step 4: Verify Stage 9**

Run the three verification commands. Expected: all tests pass.

- [ ] **Step 5: Commit Stage 9**

```powershell
git add engine/Runtime/Math/include/Ant/Math/StaticAABBTree.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/StaticAABBTreeTests.cpp
git commit -m "feat: add static math aabb tree"
```

---

### Task 3: Stage 10 Packed, Color, And LWC Render Math

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/Color.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/PackedTypes.h`
- Create: `engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Modify: `tests/Math/ColorTests.cpp`
- Modify: `tests/Math/PackedTypesTests.cpp`
- Create: `tests/Math/RenderRelativeMatrixTests.cpp`

- [ ] **Step 1: Add failing color and packed tests**

Cover:

```cpp
CHECK(LinearColor(0.5f, 0.0f, 1.0f, 1.0f).QuantizeRound().R() == 128);
CHECK(LinearColor(0.5f, 0.0f, 1.0f, 1.0f).QuantizeFloor().R() == 127);
CHECK(Color(128, 0, 255, 255).ReinterpretAsLinear().R() == Catch::Approx(128.0f / 255.0f));
CHECK(PackedRGBA16UNorm(LinearColor(0.5f, 1.0f, 0.0f, 1.0f)).R() == 32768);
CHECK(PackedRGB10A2UNorm(LinearColor(1.0f, 0.5f, 0.0f, 1.0f)).Bits() == expectedBits);
```

- [ ] **Step 2: Add failing render-relative matrix tests**

Cover a large world origin plus meter-scale offsets:

```cpp
const DoubleVector3 origin(100000000.0, -50000000.0, 25000000.0);
const DoubleMatrix4x4 world = DoubleMatrix4x4::Translation(DoubleVector3(100000012.5, -49999996.0, 25000003.0));
const Matrix4x4 relative = MakeRenderRelativeMatrix(world, origin);
CHECK(relative.At(3, 0) == Catch::Approx(12.5f));
CHECK(relative.At(3, 1) == Catch::Approx(4.0f));
CHECK(relative.At(3, 2) == Catch::Approx(3.0f));
```

- [ ] **Step 3: Implement color and packed helpers**

Add `LinearColor::QuantizeRound`, `LinearColor::QuantizeFloor`, `LinearColor::ToColor(bool bSRGB)`, `Color::ReinterpretAsLinear`, `QuantizeUNormFloatTo8`, `QuantizeUNormFloatTo16`, `DequantizeUNorm8`, and `DequantizeUNorm16`.

Add `PackedRGBA16UNorm` with 16-bit channel accessors and `ToLinearColor`. Add `PackedRGB10A2UNorm` with raw `Bits`, channel accessors, and `ToLinearColor`.

- [ ] **Step 4: Implement render-relative helpers**

Create `RenderRelativeMatrix.h` with:

```cpp
Matrix4x4 MakeRenderRelativeMatrix(const DoubleMatrix4x4& world, const DoubleVector3& origin) noexcept;
Matrix4x4 MakeRenderRelativeInverseMatrix(const DoubleMatrix4x4& inverseWorld, const DoubleVector3& origin) noexcept;
bool TrySafeCastMatrix(const DoubleMatrix4x4& source, Matrix4x4& outMatrix, double maxAbsValue = 16777216.0) noexcept;
```

`MakeRenderRelativeMatrix` subtracts the origin from the translation row before float demotion. `MakeRenderRelativeInverseMatrix` adds the origin contribution for inverse world matrices using row-vector semantics.

- [ ] **Step 5: Wire public header and tests**

Include `RenderRelativeMatrix.h` from `Math.h`, add it to `engine/Runtime/Math/CMakeLists.txt`, and add `Math/RenderRelativeMatrixTests.cpp` to `AntMathTests`.

- [ ] **Step 6: Verify Stage 10**

Run the three verification commands. Expected: all tests pass.

- [ ] **Step 7: Commit Stage 10**

```powershell
git add engine/Runtime/Math/include/Ant/Math/Color.h engine/Runtime/Math/include/Ant/Math/PackedTypes.h engine/Runtime/Math/include/Ant/Math/RenderRelativeMatrix.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/ColorTests.cpp tests/Math/PackedTypesTests.cpp tests/Math/RenderRelativeMatrixTests.cpp
git commit -m "feat: add render math packing helpers"
```

---

### Task 4: Stage 11 Platform And SIMD Depth

**Files:**
- Modify: `engine/Runtime/Math/include/Ant/Math/PlatformMath.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/VectorRegister.h`
- Modify: `tests/CMakeLists.txt`
- Modify: `tests/Math/PlatformMathTests.cpp`
- Modify: `tests/Math/VectorRegisterTests.cpp`
- Create: `tests/Math/VectorRegisterDoubleTests.cpp`

- [ ] **Step 1: Add failing platform tests**

Cover:

```cpp
float s = 0.0f;
float c = 0.0f;
PlatformMath::SinCos(0.5f, s, c);
CHECK(s == Catch::Approx(std::sin(0.5f)));
CHECK(c == Catch::Approx(std::cos(0.5f)));
CHECK(PlatformMath::CountLeadingZeros64(0x10ull) == 59);
CHECK(PlatformMath::CountTrailingZeros64(0x10ull) == 4);
CHECK(PlatformMath::FloorLog2(16u) == 4);
CHECK(PlatformMath::CeilLogTwo(17u) == 5);
CHECK(PlatformMath::RoundUpToPowerOfTwo64(65ull) == 128ull);
```

- [ ] **Step 2: Add failing vector-register tests**

Extend `VectorRegisterTests.cpp` for `MultiplyAdd`, `CompareGreater`, `Select`, `Cross3`, `Normalize3`, and `ReciprocalSqrt`. Add `VectorRegisterDoubleTests.cpp` covering `ScalarVectorRegister4d` arithmetic, load/store, sqrt, reciprocal, min/max, dot, and `VectorRegister4d` alias behavior.

- [ ] **Step 3: Implement platform helpers**

Add constexpr-safe 64-bit bit helpers, 32/64-bit floor/ceil log2 helpers, and `SinCos`.

- [ ] **Step 4: Implement vector-register helpers**

For `ScalarVectorRegister4f` and `Sse2VectorRegister4f`, add:

```cpp
ReciprocalSqrt()
MultiplyAdd(a, b, c)
CompareGreater(a, b)
CompareGreaterEqual(a, b)
CompareLess(a, b)
CompareEqual(a, b)
Select(mask, trueValue, falseValue)
Cross3(a, b)
Normalize3(value)
```

Masks use all-ones lane values for true and zero for false. Add `ScalarVectorRegister4d` and `using VectorRegister4d = ScalarVectorRegister4d` for a scalar reference double path.

- [ ] **Step 5: Wire tests**

Add `Math/VectorRegisterDoubleTests.cpp` to `AntMathTests`.

- [ ] **Step 6: Verify Stage 11**

Run the three verification commands. Expected: all tests pass.

- [ ] **Step 7: Commit Stage 11**

```powershell
git add engine/Runtime/Math/include/Ant/Math/PlatformMath.h engine/Runtime/Math/include/Ant/Math/VectorRegister.h tests/CMakeLists.txt tests/Math/PlatformMathTests.cpp tests/Math/VectorRegisterTests.cpp tests/Math/VectorRegisterDoubleTests.cpp
git commit -m "feat: deepen platform and vector register math"
```

---

### Task 5: Final Review And Gap Summary

**Files:**
- Inspect: `git diff master...HEAD`
- Inspect: `docs/architecture/math.md`

- [ ] **Step 1: Run final verification**

Run:

```powershell
& G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --preset windows-vs2026
& G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe --build --preset windows-vs2026-debug
& G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe --preset windows-vs2026-debug --output-on-failure
git status --short --branch
```

- [ ] **Step 2: Summarize UE Math gaps**

Report remaining gaps by area:

- Geometry: sweeps, manifold contacts, barycentric feature IDs, OBB/capsule depth, robust tolerances.
- Spatial/collision: dynamic broadphase, persistent handles, visitor early-out, frustum/ray queries, narrowphase integration.
- Render/LWC: shader-side DoubleFloat parity, packed float formats, RGBE/R11G11B10/R9G9B9E5, color management, matrix pair APIs.
- Platform/SIMD: integer registers, NEON, shuffle/swizzle family, matrix/quaternion vector ops, platform-tuned approximations.

- [ ] **Step 3: Leave branch ready for review**

Do not merge automatically. Keep branch `codex/ue-math-stage8-11-depth-systems` with all commits and clean status.
