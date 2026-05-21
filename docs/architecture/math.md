# Ant Math Design

## Clean-Room Policy

Ant Math is allowed to be UE-inspired in API shape, naming ergonomics, and
roadmap priorities, but it is clean-room code. Do not copy UE source into this
module. Implement behavior from standard C++, textbook math semantics, and
AntEngine's own tests.

The design goal is not a source-compatible UE clone. The goal is a compact
runtime math layer that can grow toward UE-like capability while staying useful
to AntEngine's renderer, tools, scene, physics, and game-runtime work.

## Module Placement

Foundational math now lives in Core, matching UE's shape more closely:
`engine/Runtime/Core/Public/Math` for public headers and
`engine/Runtime/Core/Private/Math` for compiled math sources. Public includes
use paths such as `Math/Vector.h`; there is no extra `Ant` directory under
`Public`, and Core's non-math public headers use feature groups such as
`Misc`, `Logging`, and `HAL` rather than `Core/Core`.

Higher-level geometry and spatial algorithms live in
`engine/Runtime/GeometryCore/Public`, grouped by domain: `Collision`,
`CompGeom`, `Distance`, `Intersection`, and `Spatial`. Render-facing
large-world helpers that need renderer ownership live in RenderCore, such as
`RenderRelativeMatrix.h`.

The C++ namespace remains `Ant::Math` for the existing math surface. The
physical module boundary is about dependencies and ownership, not a source-wide
namespace churn.

## Roadmap Vocabulary

Use one vocabulary going forward:

- **Stage**: a mergeable project milestone with build/test verification.
- **Track**: a thematic lane inside or after a stage, such as geometry depth or
  large-world rendering math.
- **Task**: an item inside an implementation plan.
- **Priority labels**: the older `P0`, `P1`, and `P2` labels were backlog
  priority labels. They are now archived as historical mapping only.

Completed roadmap mapping:

- Historical `P0` became Stage 4.
- Historical `P1` became Stage 5.
- Historical `P2` became Stage 6.

New work should be named by stage number and track, not by `P0`/`P1`/`P2`.

## Delivered Surface

### Stage 0: Foundation Baseline

The first Math foundation started as a scalar surface. Current unsuffixed
spatial aliases have since moved to `WorldReal`; the delivered baseline
includes:

- `MathCommon.h`: constants, angle conversion, `Min`, `Max`, `Clamp`, `Abs`,
  `Lerp`, nearly-equal, and nearly-zero helpers.
- `Vector.h`: `Vector2`, `Vector3`, and `Vector4` arithmetic, dot products,
  length, normalization, distance, and `Vector3::Cross`.
- `Matrix.h`: row-major `Matrix3x3` and `Matrix4x4`, row-vector transforms,
  translation, scale, yaw/pitch/roll rotation, left-handed D3D-style
  perspective and orthographic projection, and `LookAtLH`.
- `Quaternion.h` and `Rotator.h`: degree-based rotators, axis-angle and rotator
  conversions, inverse/conjugate, vector rotation, and shortest-path slerp.
- `Geometry.h`: `Ray`, `Plane`, `Sphere`, and axis-aligned `Box`.
- `Transform.h`: position/rotation/scale transforms with matrix-preserving
  composition and affine inverse paths for non-uniform scale and shear cases.
- `Color.h` and `Float16.h`: linear color, byte sRGB color, sRGB conversion,
  non-finite channel sanitization, and IEEE half-float storage conversion.
- `Random.h`, `Range.h`, and `UnitConversion.h`: deterministic random streams,
  closed arithmetic ranges, and distance/angle/time conversions.
- `Math.h`: umbrella include for the Core Math surface.

### Stage 1: API Breadth

Stage 1 expanded the public type surface:

- `IntVector.h`: `IntPoint`, `IntVector2`, `IntVector3`, `IntVector4`, and
  inclusive `IntRect` helpers.
- Double precision vectors and matrices were originally introduced here as a
  temporary `DoubleMath.h` bridge. That bridge has been retired by the later
  template type-system work; use the `Vector*d` and `Matrix*d` aliases instead.
- `Bounds.h`: `Box2D` and `BoxSphereBounds`.
- `MatrixTypes.h`: named matrix wrappers for translation, scale, rotation,
  perspective, orthographic, and mirror matrices.
- `PackedTypes.h`: `Float16Color`, 8-bit normalized channels, and packed normal
  vectors.

### Stage 2: Geometry And Curves

Stage 2 added primitive geometry, queries, and interpolation:

- `AdvancedGeometry.h`: `LineSegment`, `Triangle`, `Capsule`, `OrientedBox`,
  and plane-based `Frustum` primitives.
- `GeometryQueries.h`: closest point, point-line/segment distance,
  segment-plane, line-plane, line-box, line-sphere, sphere-AABB, and
  segment-triangle helpers.
- `SpatialQuery.h`: a small `SpatialHashGrid` broadphase for integer IDs and
  AABB/sphere queries.
- `InterpCurve.h`: templated curve points, sorted insertion, constant, linear,
  cubic Hermite, and ease-in/ease-out/ease-in-out evaluation for scalar and
  vector values.

The advanced geometry, query, and spatial headers from this stage now belong to
GeometryCore. `InterpCurve.h` remains Core Math because it is a generic value
interpolation utility.

### Stage 3: Platform And Performance

Stage 3 added the first platform/performance layer:

- `PlatformMath.h`: a stable scalar facade for transcendental functions,
  rounding, finite/NaN checks, and small integer bit helpers.
- `VectorRegister.h`: a 4-float register API with a scalar reference type,
  public backend reporting, and an SSE2-backed pilot path on supported targets.

### Stage 4: Runtime Algorithms

Stage 4 delivered the former `P0` backlog:

- `LowDiscrepancy.h`: Halton, Van der Corput, and first-pass 1D/2D Sobol
  sequence helpers.
- `Statistics.h`: online running statistics and fixed-window moving averages.
- `ConvexHull2D.h`: deterministic monotonic-chain 2D convex hull construction.
- `Octree.h`: hierarchical AABB broadphase for integer IDs with AABB and sphere
  queries.

### Stage 5: Core Infrastructure And Advanced Math

Stage 5 delivered the former `P1` backlog:

- `Interval.h` and `RangeSet.h`: open/closed scalar intervals and normalized
  multi-interval sets.
- `PolynomialRootSolver.h`: sorted unique real roots for linear, quadratic, and
  cubic polynomials.
- `GuardedInt.h`: checked integer arithmetic with invalid-state propagation.
- `SHMath.h`: low-order scalar spherical harmonic basis and coefficient
  helpers.
- `DualQuat.h`: rigid dual-quaternion transform helpers for rotation and
  translation.

### Stage 6: Specialized Systems

Stage 6 delivered the former `P2` backlog:

- `TransformCalculus.h`: typed translation, scale, rotation, and rigid transform
  helpers with explicit composition.
- `BasicMathExpressionEvaluator.h`: deterministic numeric expression parsing
  for console/editor-style input.
- `Int128.h` and `BigInt.h`: MSVC-compatible larger integer helpers beyond
  native checked arithmetic.
- `DoubleFloat.h`: split high/low precision scalar and vector helpers for
  large-coordinate experiments.

### Stage 7: Precision Type System Bridge

Stage 7 added a stable precision naming and conversion bridge:

- `RealTypes.h`: `Real32`, `Real64`, real traits, and scalar helper wrappers.
- `MathFwd.h`: canonical Ant-style aliases for existing Math types, such as
  `Vector`, `Vector2D`, `Quat`, `Matrix`, `Box2f`, and `Matrix44f`, without
  UE-style `F*` type aliases.
- `PrecisionCast.h`: explicit widening and narrowing helpers for vector and
  matrix families.

This was a bridge stage. The follow-up template type-system pass replaced the
temporary duplicated double implementations with a single scalar-parametric
core.

### Template Type System Pass

The Math core now uses a UE-style template-first spatial type family:

- `TVector2<T>`, `TVector3<T>`, `TVector4<T>`, and UE-like `TVector<T>` for 3D
  vectors.
- `TMatrix3x3<T>`, `TMatrix4x4<T>`, and UE-like `TMatrix<T>` for 4x4 matrices.
- `TQuat<T>`, `TRotator<T>`, and `TTransform<T>` for rotation and transform
  math.
- `TRay<T>`, `TPlane<T>`, `TSphere<T>`, and `TBox<T>` for the core geometry
  primitives.

Unsuffixed public names now follow the large-world default: `Vector3`,
`Matrix4x4`, `Quaternion`, `Rotator`, `Transform`, `Ray`, `Plane`, `Sphere`,
and `Box` are `WorldReal` aliases, and `WorldReal` is currently `double`.
Precision-specific aliases remain available for both float and double, such as
`Vector3f`, `Vector3d`, `Matrix4x4f`, `Matrix4x4d`, `Quaternionf`,
`Quaterniond`, `Transform3f`, and `Transform3d`.

The old `DoubleMath.h`, `DoubleVector*`, and `DoubleMatrix4x4` compatibility
surface has been removed. Cross-precision movement should be explicit through
`PrecisionCast.h` helpers or the `Cast<T>()` methods on template types.

## Next Route After Template Type System

The next route shifts from broad surface replication to depth, consistency, and
consumer-driven production value.

### Stage 8: Geometry Query Depth

Stage 8 should deepen the geometry query layer toward a GeometryCore-like
runtime subset.

Candidate deliverables:

- structured query result types for distance, raycast, sweep, and overlap
  operations.
- segment/triangle, ray/triangle, ray/box, sphere/capsule, capsule/box, and
  oriented-box query coverage.
- closest-feature information where it is cheap and useful.
- numerical edge-case tests for degenerate segments, parallel planes, tangent
  hits, and zero-size bounds.

### Stage 9: Spatial And Collision Query Foundations

Stage 9 should turn the current correctness-first spatial utilities into a
better broadphase foundation.

Candidate deliverables:

- payload/policy-based octree query visitors.
- dynamic update and removal behavior with stable element handles.
- an AABB-tree or BVH-style query structure for static or mostly-static data.
- query filters that can later map cleanly to scene or physics collision
  filters without making Math depend on those modules.

### Stage 10: Packed, Color, And LWC Render Math

Stage 10 should connect Math to rendering needs while preserving dependency
boundaries.

Candidate deliverables:

- packed normal and packed color formats driven by RHI/renderer data needs.
- color-space and transfer-function helpers beyond simple sRGB conversion.
- CPU-side large-world coordinate helpers that pair with shader-side
  `DoubleFloat` and render-relative matrix work.
- explicit checked-narrowing APIs for float/double and double-float conversion.
- Ant-owned shader source naming for render math support: `.ash` is reserved
  for Ant Shader Header/include libraries, and `.asf` is reserved for Ant
  Shader File entry/source files. Ant may read either as text, resolve virtual
  includes, assemble backend HLSL, and submit generated strings to DXC.

### Stage 11: Platform And SIMD Depth

Stage 11 should expand the Stage 3 pilot only after scalar behavior is locked by
tests.

Candidate deliverables:

- explicit mask and integer register helpers, including stable all-bits mask
  layout for float and double comparisons.
- broader load/store, replicate, swizzle, shuffle, comparison, select, dot,
  cross, normalize, and reciprocal estimate coverage.
- scalar reference tests that every backend must match before backend-specific
  intrinsics are trusted.
- platform capability reporting for scalar, SSE2, and NEON-shaped builds, with
  NEON initially allowed to map to scalar until a real ARM backend lands.
- vectorized helper seeds for Matrix, Quaternion, and Transform that do not
  replace the canonical template value types.
- SoA/AoS batch math helpers as the portability baseline for later animation,
  physics, and renderer consumers; ISPC should remain optional until the build
  system and a real consumer justify it.

Current Stage 11 implementation direction:

- `SimdDetection.h` owns compile-time SSE2/NEON feature gates, and
  `PlatformMathCapabilities` reports those gates through `PlatformMath`.
- `VectorRegister.h` owns the scalar reference behavior and the SSE2 float
  backend. NEON-shaped platform detection is present, but maps to
  `NeonScalar` until an ARM backend has matching tests.
- `VectorRegister4f`, `VectorRegister4d`, and `VectorRegister4i` share a
  UE-shaped load/store, replicate, swizzle, shuffle, arithmetic, compare,
  select, dot/cross/normalize, and bitwise surface where the operation makes
  sense for the lane type. Double and int registers are still scalar reference
  types.
- `VectorMask4f` and `VectorMask4d` provide explicit all-bits mask storage for
  compare/select parity tests.
- `VectorizedMath.h` and `TransformVectorized.h` are opt-in helper seeds that
  bridge register data to the canonical template value types. They do not
  replace `TMatrix4x4<T>`, `TQuat<T>`, or `TTransform<T>`.
- `SoAMath.h` is the current portability baseline for four-wide AoS/SoA batch
  math. It uses `VectorRegister4f` lanes today and is intentionally independent
  of any ISPC compiler requirement.
- ISPC remains a future acceleration path, not a build dependency. It should be
  introduced only with a concrete animation, physics, or renderer consumer and
  scalar/register parity tests that define identical behavior.

Stage 11 gap refresh after the SIMD/platform parity pass:

- Backend breadth remains the largest difference from UE. Ant has scalar
  reference behavior plus an SSE2 float pilot; UE has deeper platform-selected
  FPU/SSE/NEON layers, higher instruction-set specializations such as SSE4/FMA
  families, and broader platform math inheritance.
- NEON is detected but still mapped to scalar. A real ARM backend should not
  land until the scalar tests can be reused against it.
- Double and integer SIMD are not production backends yet. `VectorRegister4d`
  and `VectorRegister4i` are scalar reference types, and Ant still lacks
  UE-like 2-wide double registers, int64 registers, 4x4 register blocks,
  persistent aligned register wrappers, and an explicit SIMD alignment policy.
- `PlatformMath` is still a compact facade. It lacks UE-style platform
  override layers, runtime CPU feature dispatch, half-float vector load/store
  helpers, broader float/double overload coverage, and intrinsic-specialized
  bit operations by platform.
- The vector API is still partial compared with UE's math vector layer. Missing
  areas include broad constant sets, abs/negate/negate-multiply-add helpers,
  streamed and partial stores, float/double conversion stores, control-register
  and flush-to-zero handling, vector trig/log/exp wrappers, richer compare/test
  functions, and more permute/shuffle variants.
- `VectorizedMath.h` and `TransformVectorized.h` are correctness bridges, not
  true hot-path vectorized implementations. Transform helpers also only encode
  TRS register state and do not preserve matrix override/shear state.
- `SoAMath.h` is a four-wide C++ baseline. It is useful for portability and
  future consumers, but it is not equivalent to UE's ISPC-facing AoS/SoA
  headers or target-width-specific shuffle support.

### Later Integration Tracks

Later stages should be driven by real consumers rather than API imitation:

- animation transform consumers, including no-scale transform and dual-quat
  blending workflows.
- rich runtime curves and editor metadata when editor/property systems exist.
- mesh algorithms, Delaunay/convex hull 3D, exact predicates, and dynamic mesh
  support when geometry tooling exists.
- serialization, networking, and text import/export hooks when those engine
  layers exist.

## Math Policies

### Scalar Policy

The current public spatial surface uses `WorldReal` for unsuffixed aliases, and
`WorldReal` is currently `double`. The implementation underneath the core
spatial types is template-first and constrained to Ant's supported real scalar
family: `float` and `double`.

Standalone scalar helpers may keep narrow overloads when they are simple utility
functions, but type-owned math should preserve the scalar of its `T*<T>` type.
New double math should not add separate hand-written double classes.

### Angle Policy

Public angle helpers use degrees unless the function or type name explicitly
says radians. Radian constants and conversion helpers live in `MathCommon.h` and
future precision traits should keep degree/radian conversion explicit.

### Matrix Policy

Projection and matrix helpers are left-handed and D3D-oriented by default.
Matrix storage and multiplication policy is row-major with row vectors. Shader
or asset paths that need another convention should convert explicitly at the
boundary instead of changing Runtime Math semantics.

### Shader Source Policy

Ant shader source files use engine-owned suffixes rather than UE's `.ush` and
`.usf` names. Use `.ash` for reusable include/header libraries and `.asf` for
entry/source files. The persisted files may initially contain HLSL-compatible
code, but the contract is Ant's shader source layer: load text, resolve Ant
virtual includes, compose backend-specific HLSL, then hand the final string to
the compiler.

### SIMD Policy

The scalar path remains the reference behavior for Runtime Math. The current
SIMD surface has a real SSE2-backed `VectorRegister4f` path, scalar reference
`VectorRegister4d` and `VectorRegister4i` paths, explicit mask helpers, and
opt-in Matrix/Quaternion/Transform/SoA seeds. Future SIMD expansion must keep
scalar reference tests and avoid changing ordinary vector/matrix semantics.

The SIMD parity route is tracked in
`docs/superpowers/plans/2026-05-20-ue-simd-platform-parity.md`. The next
implementation pass should grow real backend breadth and register taxonomy
before replacing high-level Matrix, Quaternion, Transform, SoA, or ISPC-facing
behavior.

### Dependency Boundaries

Core Math must not depend on GeometryCore, Application, RHI, RenderCore,
Renderer, D3D12RHI, scene, editor, physics, or gameplay modules. Its public
headers should avoid pulling in broad engine systems.

GeometryCore may depend on Core Math and should remain independent of rendering,
application, scene, editor, physics, and gameplay modules. Render-specific math
helpers live in RenderCore instead of Core Math or GeometryCore.

Other Runtime modules may consume math through public headers. They should not
reach into private sources or tests.

### Testing Policy

Every stage needs focused unit tests, `Math.h` umbrella coverage, a clean-room
keyword scan, dependency-boundary scan, `git diff --check`, and full preset
build/CTest verification before merge.

## Known Gaps Versus UE Math

Ant Math is now a usable engine math foundation, not a full UE Math clone. Major
remaining gaps are:

- the core templated float/double spatial type family is now present, but broad
  large-world coordinate integration is still incomplete.
- broad platform math and SIMD backends beyond the current SSE2 float backend,
  including real NEON, higher x86 instruction-set specializations, double/int
  SIMD backends, persistent/aligned register wrappers, and ISPC integration
  with real consumers.
- production geometry query matrices and robust degeneracy handling.
- dynamic spatial structures, collision query result types, and filter
  pipelines.
- packed vector/color formats, color spaces, transfer functions, and image/RHI
  conversion integration.
- shader-side large-world math and deeper render-relative matrix systems.
- rich curve metadata, editor-facing expression/property workflows, and
  serialization/networking hooks.
- mesh geometry algorithms, exact predicates, Delaunay, convex hull 3D, and
  dynamic mesh support.

The current roadmap should close those gaps through staged, testable engine
value rather than by building an unused compatibility shell.
