# UE GeometryCore Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add the first Ant Math geometry layer that looks and feels like UE `GeometryCore`, covering primitive distance/intersection taxonomy, mesh spatial queries, exact-predicate wrappers, and small computational-geometry entry points.

**Architecture:** Keep this pass inside `engine/Runtime/Math` while the project is still Math-focused. Add header-only GeometryCore-style components with narrow responsibilities, wire them through `Math.h`, and back them with focused Catch tests.

**Tech Stack:** C++20, Ant Runtime Math templates, Catch2, CMake `windows-vs2026` presets.

---

### Task 1: Distance Pair Taxonomy

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/GeometryDistance.h`
- Test: `tests/Math/GeometryCoreParityTests.cpp`

- [x] Add `TDistPoint3Triangle3<T>`, `TDistSegment3Triangle3<T>`, and `TDistTriangle3Triangle3<T>`.
- [x] Follow the UE-style constructor + `Get()` + `GetSquared()` pattern.
- [x] Expose closest points, barycentric coordinates, and segment parameters where applicable.
- [x] Verify point-triangle, crossing segment-triangle, and separated triangle-triangle cases.

### Task 2: Primitive Intersection Taxonomy

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/GeometryIntersection.h`
- Test: `tests/Math/GeometryCoreParityTests.cpp`

- [x] Add triangle-triangle intersection result helpers.
- [x] Add ray-vs-oriented-box query using local-space AABB raycast.
- [x] Add halfspace/plane-vs-sphere/capsule/OBB tests for convex-volume style culling.
- [x] Verify hit points, normals, and overlap booleans.

### Task 3: Mesh Spatial Query Surface

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/MeshSpatial.h`
- Test: `tests/Math/GeometryCoreParityTests.cpp`

- [x] Add UE-like `IMeshSpatial`, `TMeshQueryOptions<T>`, `TMeshHitResult<T>`, and `TMeshAABBTree3<TriangleMeshType>`.
- [x] Add `TStaticTriangleMesh<T>` as a small mesh adapter seed.
- [x] Implement linear first-pass nearest triangle, nearest point, ray nearest/all hits, and distance threshold queries.
- [x] Keep the class named AABB tree even if the first implementation uses linear traversal internally, so future acceleration can replace internals without API churn.

### Task 4: Robust Predicate and CompGeom Seeds

**Files:**
- Create: `engine/Runtime/Math/include/Ant/Math/ExactPredicates.h`
- Create: `engine/Runtime/Math/include/Ant/Math/ConvexHull3.h`
- Create: `engine/Runtime/Math/include/Ant/Math/Delaunay3.h`
- Test: `tests/Math/GeometryCoreParityTests.cpp`

- [x] Add `ExactPredicates::Initialize`, `Orient2`, `Orient3`, `InCircle2`, and `InSphere3`.
- [x] Add small `TConvexHull3<T>` public surface with `Solve`, `GetTriangles`, `GetNumHullPoints`, and `ComputeVolume`.
- [x] Add small `FDelaunay3` public surface with `Triangulate`, `GetTetrahedra`, and `IsDelaunay`.
- [x] Use straightforward deterministic algorithms suitable for early Math parity tests; reserve heavy production algorithms for a later GeometryCore acceleration pass.

### Task 5: Wiring and Verification

**Files:**
- Modify: `engine/Runtime/Math/CMakeLists.txt`
- Modify: `engine/Runtime/Math/include/Ant/Math/Math.h`
- Modify: `tests/CMakeLists.txt`

- [x] Add new headers and tests to CMake.
- [x] Include new headers in the aggregate Math header.
- [x] Run `cmake --build --preset windows-vs2026-debug`.
- [x] Run `ctest --preset windows-vs2026-debug --output-on-failure`.
- [x] Run `git diff --check`.
