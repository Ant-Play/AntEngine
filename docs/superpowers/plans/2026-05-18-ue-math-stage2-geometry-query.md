# UE Math Stage 2 Geometry Query Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add UE-like geometry primitives, query helpers, spatial broadphase, and interpolation curve utilities to AntEngine Math.

**Architecture:** Stage 2 keeps geometry as header-only Runtime Math code with no renderer, RHI, scene, editor, or gameplay dependencies. New primitives live separately from Stage 0 `Geometry.h`, query algorithms live in their own header, and broadphase/curve helpers are small first-pass utilities rather than GeometryCore-scale systems.

**Tech Stack:** C++20, AntEngine Runtime Math, CMake Visual Studio 2026 presets, Catch2 `AntMathTests`.

---

## File Structure

- Create `engine/Runtime/Math/include/Ant/Math/AdvancedGeometry.h`: `LineSegment`, `Triangle`, `Capsule`, `OrientedBox`, and `Frustum`.
- Create `tests/Math/AdvancedGeometryTests.cpp`: primitive construction, containment, bounds, and plane/frustum checks.
- Create `engine/Runtime/Math/include/Ant/Math/GeometryQueries.h`: closest-point, distance, raycast, and overlap helpers.
- Create `tests/Math/GeometryQueriesTests.cpp`: ray/plane, ray/sphere, ray/box, ray/capsule, point/segment, sphere/box, and OBB checks.
- Create `engine/Runtime/Math/include/Ant/Math/SpatialQuery.h`: simple 3D spatial hash for integer IDs and AABB bounds.
- Create `tests/Math/SpatialQueryTests.cpp`: insert/remove/query/update/clear behavior.
- Create `engine/Runtime/Math/include/Ant/Math/InterpCurve.h`: curve points, linear curve evaluation, and easing helpers.
- Create `tests/Math/InterpCurveTests.cpp`: curve sort/evaluate/clamp and easing behavior.
- Modify `engine/Runtime/Math/include/Ant/Math/Math.h`: include new public headers.
- Modify `engine/Runtime/Math/CMakeLists.txt`: register new headers.
- Modify `tests/CMakeLists.txt`: register new tests.
- Modify `docs/architecture/math.md`: document Stage 2 additions and remaining gaps.

## Per-Task Verification

```powershell
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug --target AntMathTests
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug -R AntMathTests --output-on-failure
```

## Final Verification

```powershell
git diff --check
rg -n "FVector|FQuat|FMatrix|FRotator|FTransform|UE::Math|CoreMinimal|UnrealMath|D:\\Epic|UE_5" engine\Runtime\Math tests\Math docs\architecture\math.md
rg -n "#include <Ant/(Application|RHI|RenderCore|Renderer|D3D12RHI)" engine\Runtime\Math
& 'G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe' --build --preset windows-vs2026-debug
& 'G:\cmake-4.3.2-windows-x86_64\bin\ctest.exe' --preset windows-vs2026-debug --output-on-failure
```

### Task 1: Advanced Geometry Primitives

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/AdvancedGeometry.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/AdvancedGeometryTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove:
- `LineSegment` reports direction, length, midpoint, and AABB bounds.
- `Triangle` reports normal, area, plane, and bounds.
- `Capsule` clamps negative radius, contains points, and creates conservative AABB.
- `OrientedBox` contains rotated points and creates conservative AABB.
- `Frustum` built from planes contains points and intersects spheres.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/AdvancedGeometry.h` does not exist.

- [ ] **Step 3: Implement minimal primitives**

Keep all math scalar and clean-room. Use existing `Vector`, `Quaternion`, `Geometry`, and `Bounds` types.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add docs/superpowers/plans/2026-05-18-ue-math-stage2-geometry-query.md engine/Runtime/Math/include/Ant/Math/AdvancedGeometry.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/AdvancedGeometryTests.cpp
git commit -m "feat: add advanced geometry primitives"
```

### Task 2: Geometry Query Helpers

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/GeometryQueries.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/GeometryQueriesTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove closest point on segment, point-segment distance, ray-plane hit, ray-sphere hit, ray-box hit, ray-capsule hit, sphere-box overlap, and OBB point distance.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/GeometryQueries.h` does not exist.

- [ ] **Step 3: Implement query helpers**

Expose simple structs/functions such as `RayHit`, `ClosestPointOnSegment`, `DistancePointSegment`, `IntersectRayPlane`, `IntersectRaySphere`, `IntersectRayBox`, `IntersectRayCapsule`, `IntersectsSphereBox`, and `DistancePointOrientedBox`.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/GeometryQueries.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/GeometryQueriesTests.cpp
git commit -m "feat: add geometry query helpers"
```

### Task 3: Spatial Query Broadphase

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/SpatialQuery.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Test: `tests/Math/SpatialQueryTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove insert, query AABB, update, remove, duplicate-free results, and clear behavior.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/SpatialQuery.h` does not exist.

- [ ] **Step 3: Implement `SpatialHash3D`**

Use integer IDs and `Box` bounds. This is a small broadphase utility, not a full scene graph.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add engine/Runtime/Math/include/Ant/Math/SpatialQuery.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/SpatialQueryTests.cpp
git commit -m "feat: add spatial query hash"
```

### Task 4: Interpolation Curves And Easing

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/InterpCurve.h`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `tests/CMakeLists.txt`
- Modify: `docs/architecture/math.md`
- Test: `tests/Math/InterpCurveTests.cpp`

- [ ] **Step 1: Write failing tests**

Tests should prove sorted insertion, empty/single/multi-point evaluation, clamped evaluation outside the range, and easing helpers.

- [ ] **Step 2: Run red test**

Expected: build fails because `Ant/Math/InterpCurve.h` does not exist.

- [ ] **Step 3: Implement curve helpers**

Support linear interpolation for `float`, `Vector2`, `Vector3`, and `LinearColor` through existing arithmetic and `LinearColor::Lerp`.

- [ ] **Step 4: Run green verification**

Run the per-task verification commands. Expected: `AntMathTests` passes.

- [ ] **Step 5: Commit**

```powershell
git add docs/architecture/math.md engine/Runtime/Math/include/Ant/Math/InterpCurve.h engine/Runtime/Math/include/Ant/Math/Math.h engine/Runtime/Math/CMakeLists.txt tests/CMakeLists.txt tests/Math/InterpCurveTests.cpp
git commit -m "feat: add interpolation curves"
```

### Task 5: Stage 2 Final Verification

**Files:**
- Modify: `docs/architecture/math.md`

- [ ] **Step 1: Check docs and roadmap coverage**

Ensure Stage 2 additions are documented and remaining UE gaps are still honest.

- [ ] **Step 2: Run final verification**

Run all final verification commands above.

- [ ] **Step 3: Commit doc-only cleanup if needed**

```powershell
git add docs/architecture/math.md
git commit -m "docs: update math stage 2 surface"
```

Skip this commit if no final doc diff remains.
