# UE Math Convergence Roadmap

## Goal

Move AntEngine Math closer to UE Math in ordered stages while preserving a
clean-room implementation boundary. Each stage must produce testable engine
value on its own instead of building a large unused compatibility shell.

## Vocabulary

- **Stage**: a mergeable milestone with fresh build/test verification.
- **Track**: a topic lane, such as geometry depth or large-world rendering math.
- **Task**: a concrete step inside an implementation plan.
- **Priority labels**: historical `P0`, `P1`, and `P2` labels are archived.

Historical mapping:

- `P0` became Stage 4, Runtime Algorithms.
- `P1` became Stage 5, Core Infrastructure And Advanced Math.
- `P2` became Stage 6, Specialized Systems.

Future roadmap entries should use stage numbers and track names.

## Completed Stages

### Stage 0: Freeze Math v0 Baseline

Commit and merge the initial math foundation so future work builds on a real
baseline. This stage includes fresh build/test verification, clean-room keyword
scans, and dependency-boundary checks for `engine/Runtime/Math`.

### Stage 1: API Breadth

Fill out the common UE-style type surface before deeper systems depend on it:

- integer coordinate types: `IntPoint`, `IntVector2`, `IntVector3`,
  `IntVector4`, and `IntRect`.
- double vector/matrix types with explicit float conversion bridges.
- 2D and bounds types: `Box2D`, `BoxSphereBounds`, and reusable bounds helpers.
- matrix family wrappers: translation, scale, rotation, perspective,
  orthographic, mirror, and related construction helpers.
- color and packed numeric formats: `Float16Color` and small normalized packed
  channel/vector formats needed by rendering data paths.

### Stage 2: Geometry And Query Capability

Add the geometry primitives and algorithms that make Math useful to gameplay,
rendering, and future editor systems:

- primitives: `Capsule`, `OrientedBox`, `Frustum`, `LineSegment`, and
  `Triangle`.
- intersection, closest-point, distance, and first query helpers across the
  initial primitive set.
- a small spatial query structure.
- interpolation curve primitives and easing helpers for runtime workflows.

### Stage 3: Platform And Performance Layer

Introduce a UE-like organization for platform math and vector-register work only
after the scalar API is stable:

- `PlatformMath` wrappers for scalar operations such as trig, sqrt, rounding,
  finite checks, and NaN checks.
- scalar fallback `VectorRegister4f` API with tests.
- one narrow SIMD backend pilot, guarded by scalar reference tests.

### Stage 4: Runtime Algorithms

Implement the archived `P0` backlog:

- `LowDiscrepancy.h`: Halton, Van der Corput, and Sobol sequence helpers.
- `Statistics.h`: running statistics and fixed-window moving averages.
- `ConvexHull2D.h`: deterministic 2D convex hull construction.
- `Octree.h`: hierarchical AABB broadphase for integer IDs.

### Stage 5: Core Infrastructure And Advanced Math

Implement the archived `P1` backlog:

- `Interval.h` and `RangeSet.h` for open/closed bounds and normalized
  multi-range operations.
- `PolynomialRootSolver.h` for curve, geometry, and motion-analysis roots.
- `GuardedInt.h` for checked integer arithmetic around asset, allocation,
  index, and serialization boundaries.
- `SHMath.h` for low-order spherical harmonic lighting and probe data.
- `DualQuat.h` for animation and rigid transform blending.

### Stage 6: Specialized Systems

Implement the archived `P2` backlog:

- `TransformCalculus.h` for first-pass typed transform algebra.
- `BasicMathExpressionEvaluator.h` for console/editor-style expression input.
- `Int128.h` and `BigInt.h` for larger integer use cases.
- `DoubleFloat.h` for large-world or high-precision rendering experiments.

## Current Gap Summary

After Stage 6, Ant Math has broad first-pass coverage but remains much smaller
than UE Math. The largest gap is no longer whether a category exists; it is
depth, consistency, platform breadth, and integration with real engine
consumers.

High-impact missing areas:

- coherent precision naming and float/double type policy.
- templated or alias-backed type breadth that can grow toward UE's float/double
  split without breaking current Ant code.
- richer geometry distance/intersection/sweep result types.
- dynamic spatial structures and collision query foundations.
- packed render formats, color management, and large-world rendering math.
- broader SIMD and platform math backends.

## Next Stages

### Stage 7: Precision Type System Bridge

Add a stable precision vocabulary before attempting large template refactors.

Scope:

- `RealTypes.h`: `Real32`, `Real64`, real traits, tolerances, and scalar helper
  wrappers for `float` and `double`.
- `MathFwd.h`: canonical aliases for current float and double-backed types,
  such as `Vector3f`, `Vector3d`, `Matrix4x4f`, and `Matrix4x4d`.
- `PrecisionCast.h`: explicit widening and narrowing helpers for current vector
  and matrix families.
- tests for alias stability, precision traits, conversions, and umbrella
  include coverage.

Non-goals:

- no wholesale `Vector`, `Matrix`, `Quaternion`, or `Transform` template
  migration in this stage.
- no renderer, physics, scene, or editor dependency.

### Stage 8: Geometry Query Depth

Deepen the runtime geometry query layer.

Scope:

- structured result types for raycast, sweep, overlap, closest-point, and
  distance queries.
- expanded primitive pairs for segment, ray, triangle, box, sphere, capsule,
  and oriented-box workflows.
- robust tests for degeneracy, tangency, parallelism, and zero-size bounds.

### Stage 9: Spatial And Collision Query Foundations

Improve broadphase depth while keeping Math independent from physics and scene
modules.

Scope:

- stable handles and update/remove behavior for dynamic broadphase data.
- visitor/filter-based query APIs.
- AABB tree or BVH-style static query structure.
- filter objects that can later map to scene or physics collision filters.

### Stage 10: Packed, Color, And LWC Render Math

Build the CPU-side math that future renderer and RHI paths can consume.

Scope:

- packed normal and packed color formats.
- color spaces and transfer functions beyond basic sRGB conversion.
- large-world CPU helpers that pair with shader-side `DoubleFloat` and
  render-relative matrices.
- checked narrowing from double/double-float to float.

### Stage 11: Platform And SIMD Depth

Expand the Stage 3 vector-register pilot after scalar behavior is locked down.

Scope:

- `VectorRegister4d` and integer/mask helpers.
- load/store, swizzle, select, comparison, dot, cross, reciprocal, and estimate
  helpers.
- scalar reference parity tests for every backend.

## Gates

- Preserve clean-room implementation: no copied UE source and no Unreal type
  references in AntEngine Math code or tests.
- Keep Runtime Math independent from Application, RHI, RenderCore, Renderer,
  D3D12RHI, scene, editor, physics, and gameplay modules.
- Use TDD for each implementation task.
- Update `docs/architecture/math.md` when a stage changes policy or delivered
  surface.
- Run `AntMathTests` before each task handoff and the full preset build/CTest
  before merging each stage.
