# UE Math Convergence Roadmap

## Goal

Move AntEngine Math closer to UE Math in ordered stages while preserving a
clean-room implementation boundary. Each stage must produce testable engine
value on its own instead of building a large unused compatibility shell.

## Stage 0: Freeze Math v0 Baseline

Commit and merge `ue-math-foundation-v1` back to `master` so future work builds
on a real baseline. This stage includes fresh build/test verification, clean-room
keyword scans, and dependency-boundary checks for `engine/Runtime/Math`.

## Stage 1: UE Math API Breadth

Fill out the common UE-style type surface before deeper systems depend on it:

- integer coordinate types: `IntPoint`, `IntVector2`, `IntVector3`,
  `IntVector4`, and `IntRect`
- precision strategy: double vector/matrix aliases or carefully scoped templated
  backing types
- 2D and bounds types: `Box2D`, `BoxSphereBounds`, and reusable bounds helpers
- matrix family wrappers: translation, scale, rotation, perspective,
  orthographic, mirror, and related construction helpers
- color and packed numeric formats: `Float16Color` and small normalized packed
  channel/vector formats needed by rendering data paths

## Stage 2: Geometry And Query Capability

Add the geometry primitives and algorithms that make Math useful to gameplay,
rendering, and future editor systems:

- primitives: `Capsule`, `OrientedBox`, `Frustum`, `LineSegment`, and `Triangle`
- intersection, closest-point, distance, and simple sweep helpers across the
  first primitive set
- a small spatial query structure such as an octree or spatial hash
- interpolation curve primitives and easing helpers for runtime workflows

## Stage 3: Platform And Performance Layer

Introduce a UE-like organization for platform math and vector-register work only
after the scalar API is stable:

- `PlatformMath` wrappers for scalar operations such as trig, sqrt, rounding,
  finite checks, and NaN checks
- scalar fallback `VectorRegister4f` API with tests
- one narrow SIMD backend pilot, guarded by scalar reference tests
- lightweight performance verification so SIMD work has evidence behind it

## Post-Stage-3 Priority Backlog

After Stage 3, Ant Math has the main scalar, type, geometry, curve, platform,
and vector-register foundation in place. The next work should shift from broad
surface replication to algorithmic modules that produce direct engine value.

### P0: Runtime Algorithm Value

These modules should be implemented next because they are small enough to test
well and likely to be consumed by renderer, scene, editor, and profiling work:

- `LowDiscrepancy.h`: Halton and Sobol sequence helpers for temporal jitter,
  sampling tests, procedural placement, and future render denoising experiments.
- `Statistics.h`: moving average and running statistics helpers for frame time,
  performance counters, telemetry, and runtime debug panels.
- `ConvexHull2D.h`: stable 2D convex hull construction for projected geometry,
  editor selection, navigation footprints, and debug visualization.
- `Octree.h`: a generic 3D octree broadphase that can replace or complement the
  simple `SpatialHashGrid` when hierarchical bounds queries are needed.

### P1: Core Infrastructure And Advanced Math

These should follow P0 when there is a direct consumer or when a focused stage
can provide clear tests:

- `Interval.h` and `RangeSet.h`: open/closed interval bounds, union,
  intersection, difference, and normalized multi-range sets.
- `PolynomialRootSolver.h`: low-degree polynomial roots for curve, geometry,
  and motion-analysis queries.
- `GuardedInt.h`: checked integer arithmetic for asset sizes, allocation
  counts, indices, and serialization bounds.
- `SHMath.h`: low-order spherical harmonic basis and coefficient helpers for
  probes and environment lighting.
- `DualQuat.h`: dual-quaternion rigid transform blending for animation and
  skeletal skinning paths.

### P2: Deferred Specialized Systems

These are useful UE Math areas, but they should wait until matching engine
systems exist or a narrower consumer-driven design is available:

- `TransformCalculus*.h`: generalized transform algebra over scale, rotation,
  translation, matrices, and 2D transforms.
- `BasicMathExpressionEvaluator.h`: text expression parsing for console,
  editor, and property-entry workflows.
- `Int128.h` and `BigInt.h`: larger integer types beyond the checked-arithmetic
  needs covered by `GuardedInt`.
- `DoubleFloat.h`: split high/low precision coordinates for large-world or
  high-precision rendering paths beyond the existing double vector bridge.

## Stage 4: P0 Algorithmic Runtime Value

Implement the P0 backlog in two sub-batches:

- Stage 4A, sampling and statistics: `LowDiscrepancy.h` and `Statistics.h`.
- Stage 4B, geometry algorithms and hierarchical broadphase: `ConvexHull2D.h`
  and `Octree.h`.

## Stage 5: P1 Core Infrastructure And Advanced Math

Implement the P1 backlog as focused clean-room utility modules:

- Stage 5A, core infrastructure: `Interval.h`, `RangeSet.h`, `GuardedInt.h`.
- Stage 5B, advanced math helpers: `PolynomialRootSolver.h`, `SHMath.h`, and
  `DualQuat.h`.

## Stage 6: P2 Specialized Systems

Implement the P2 backlog as first-pass specialized modules that remain useful
without depending on editor, scripting, renderer, or large-world systems:

- Stage 6A, transform and expression systems: `TransformCalculus.h` and
  `BasicMathExpressionEvaluator.h`.
- Stage 6B, large-number and precision systems: `Int128.h`, `BigInt.h`, and
  `DoubleFloat.h`.

## Gates

- Preserve clean-room implementation: no copied UE source and no Unreal type
  references in AntEngine Math code or tests.
- Keep Runtime Math independent from Application, RHI, RenderCore, Renderer,
  D3D12RHI, scene, editor, and gameplay modules.
- Use TDD for each implementation task.
- Run `AntMathTests` before each task handoff and the full preset build/CTest
  before merging each stage.
