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

## Gates

- Preserve clean-room implementation: no copied UE source and no Unreal type
  references in AntEngine Math code or tests.
- Keep Runtime Math independent from Application, RHI, RenderCore, Renderer,
  D3D12RHI, scene, editor, and gameplay modules.
- Use TDD for each implementation task.
- Run `AntMathTests` before each task handoff and the full preset build/CTest
  before merging each stage.
