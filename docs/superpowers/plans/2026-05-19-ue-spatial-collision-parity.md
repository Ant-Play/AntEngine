# UE Spatial Collision Parity Landing Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans before extending this plan. Track implementation with checkbox syntax.

**Goal:** Close the first Spatial/Collision gap against UE GeometryCore and Chaos: mesh BVH traversal, visitor early-out APIs, dynamic/refit AABB seed, mesh winding occupancy seed, and broadphase/narrowphase collision seeds.

**Branch:** `codex/ue-spatial-collision-parity`

**Workspace:** `G:\AntEngine\.worktrees\ue-spatial-collision-parity`

**Build Tool:** `G:\cmake-4.3.2-windows-x86_64\bin\cmake.exe` with `windows-vs2026` presets.

## Scope

This landing intentionally favors small UE-shaped surfaces over a full GeometryCore/Chaos rewrite. The APIs are header-only and live in `engine/Runtime/Math` while the project is still focused on Math parity.

## Task 1: P0 Mesh BVH Backing

**Files:**
- `engine/Runtime/Math/include/Ant/Math/MeshSpatial.h`
- `tests/Math/GeometryCoreParityTests.cpp`

- [x] Replace the linear-only `TMeshAABBTree3` backing with `Entry` and `Node` arrays.
- [x] Build nodes top-down using largest-axis centroid split.
- [x] Preserve existing mesh spatial APIs: nearest triangle, nearest point, nearest ray hit, and all ray hits.
- [x] Prune nearest queries by point-to-AABB distance.
- [x] Prune ray queries by ray-vs-node AABB tests.
- [x] Expose BVH stats: triangle count, node count, leaf count, and max depth.
- [x] Add `DoTraversal(BoxType, Visitor)` and `DoTraversal(TRay, maxDistance, Visitor)` with visitor early-out.
- [x] Add tests for BVH construction stats, box traversal, and early-out.

## Task 2: P1 Generic Spatial Visitors

**Files:**
- `engine/Runtime/Math/include/Ant/Math/StaticAABBTree.h`
- `engine/Runtime/Math/include/Ant/Math/Octree.h`
- `engine/Runtime/Math/include/Ant/Math/SpatialQuery.h`
- `tests/Math/StaticAABBTreeTests.cpp`
- `tests/Math/OctreeTests.cpp`
- `tests/Math/SpatialQueryTests.cpp`

- [x] Add `Visit(Boxf, Visitor, QueryFilter)` and `Visit(Spheref, Visitor, QueryFilter)` to `StaticAABBTree`.
- [x] Add `Visit(Boxf, Visitor)` and `Visit(Spheref, Visitor)` to `Octree`.
- [x] Add `Visit(Boxf, Visitor)` and `Visit(Spheref, Visitor)` to `SpatialHashGrid`.
- [x] Keep existing vector-returning `Query` APIs as wrappers over visitor traversal.
- [x] Keep hash grid duplicate suppression for entries spanning multiple cells.
- [x] Add tests for early-out, filtered visits, and duplicate suppression.

## Task 3: P2 Dynamic/Rebuild AABB Tree Seed

**Files:**
- `engine/Runtime/Math/include/Ant/Math/DynamicAABBTree.h`
- `engine/Runtime/Math/CMakeLists.txt`
- `engine/Runtime/Math/include/Ant/Math/Math.h`
- `tests/Math/DynamicAABBTreeTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add `DynamicAABBTree` with stable `ElementId`.
- [x] Add `Add`, `Remove`, `Update`, `Refit`, `Clear`, `Count`, and `IsDirty`.
- [x] Lazily rebuild an internal `StaticAABBTree` on query or visit.
- [x] Add box/sphere `Query` and visitor APIs with `QueryFilter`.
- [x] Add tests for lazy rebuild, mask filtering, update/refit semantics, and early-out.

## Task 4: P2 Winding/Occupancy Seed

**Files:**
- `engine/Runtime/Math/include/Ant/Math/MeshOccupancy.h`
- `engine/Runtime/Math/CMakeLists.txt`
- `engine/Runtime/Math/include/Ant/Math/Math.h`
- `tests/Math/MeshOccupancyTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add `EMeshOccupancy`.
- [x] Add `TMeshOccupancyOptions<T>`.
- [x] Add `TMeshWindingQuery<TriangleMeshType>`.
- [x] Compute normalized closed-mesh winding by summing triangle solid angles.
- [x] Classify inside/outside/boundary by winding threshold and boundary distance tolerance.
- [x] Add tetrahedron tests for inside, outside, boundary, and `IsInside`.

## Task 5: P2 Broadphase/Narrowphase Seeds

**Files:**
- `engine/Runtime/Math/include/Ant/Math/Broadphase.h`
- `engine/Runtime/Math/include/Ant/Math/Narrowphase.h`
- `engine/Runtime/Math/CMakeLists.txt`
- `engine/Runtime/Math/include/Ant/Math/Math.h`
- `tests/Math/BroadphaseTests.cpp`
- `tests/Math/NarrowphaseTests.cpp`
- `tests/CMakeLists.txt`

- [x] Add `FBroadphasePair`.
- [x] Add `TBroadphaseEntry<T>`.
- [x] Add deterministic `TNaiveBroadphase<T>::FindPairs`.
- [x] Add `TCollisionContact<T>`.
- [x] Add narrowphase helpers for sphere-sphere and AABB-AABB overlap contacts.
- [x] Add tests for sorted pair output, broadphase filtering, contact normal, depth, and separated shapes.

## Verification

- [x] Red/green verified for P0, P1, and P2 API additions.
- [x] `AntMathTests` built with `windows-vs2026-debug`.
- [x] `AntMathTests` passed via `ctest --test-dir out\build\windows-vs2026 -C Debug -R AntMathTests --output-on-failure`.
- [x] Run final `git diff --check`.
- [x] Record final test command output in the handoff.

## Remaining UE Gap After This Landing

- `TMeshAABBTree3` now has a real BVH, but it still lacks UE-style configurable tree traversal objects, tree-vs-tree queries, fast winding-tree acceleration, and rich projection/intersection targets.
- `DynamicAABBTree` is a lazy rebuild/refit seed, not a true incremental dynamic tree with rotations, fat bounds, dirty leaf propagation, or broadphase pair cache.
- Winding support is direct solid-angle summation only; there is no `TFastWindingTree`, voxel occupancy grid, flood fill, winding grid cache, or mesh sampling acceleration yet.
- Broadphase/narrowphase seeds cover deterministic AABB pair generation plus sphere-sphere and AABB-AABB contacts; Chaos-style spatial acceleration collections, sweep/raycast visitors, capsules, convexes, manifolds, material/filter callbacks, and async broadphase are still absent.
- Visitor APIs are now present on Ant's static tree, octree, hash grid, and mesh BVH, but UE's broader `ISpatial`/`IMeshSpatial`/`IIntersectionTarget` interface taxonomy is still much richer.
