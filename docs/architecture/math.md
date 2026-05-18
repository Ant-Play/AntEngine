# Math Policy

Ant Math is allowed to be UE-inspired in API shape, but it is clean-room code.
Do not open or copy UE source while implementing this module. Names should be
familiar where that helps engine ergonomics, while behavior comes from standard
C++ and textbook math semantics.

## Version 1 Surface

The first Math foundation is intentionally float-first and scalar. It includes:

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
- `Math.h`: umbrella include for the first public Math surface.

Stage 1 extends the public surface with:

- `IntVector.h`: `IntPoint`, `IntVector2`, `IntVector3`, `IntVector4`, and
  inclusive `IntRect` helpers.
- `DoubleMath.h`: double precision vectors and `DoubleMatrix4x4` with explicit
  float conversion bridges.
- `Bounds.h`: `Box2D` and `BoxSphereBounds`.
- `MatrixTypes.h`: named matrix wrappers for translation, scale, rotation,
  perspective, orthographic, and mirror matrices.
- `PackedTypes.h`: `Float16Color`, 8-bit normalized channels, and packed normal
  vectors.

Stage 2 extends the geometry and interpolation surface with:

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

Stage 3 adds the first platform/performance layer:

- `PlatformMath.h`: a stable scalar facade for transcendental functions,
  rounding, finite/NaN checks, and small integer bit helpers.
- `VectorRegister.h`: a 4-float register API with a scalar reference type,
  public backend reporting, and an SSE2-backed pilot path on supported targets.

Stage 4 P0 adds the first isolated runtime algorithm layer:

- `LowDiscrepancy.h`: Halton, Van der Corput, and first-pass 1D/2D Sobol
  sequence helpers.
- `Statistics.h`: online running statistics and fixed-window moving averages.
- `ConvexHull2D.h`: deterministic monotonic-chain 2D convex hull construction.
- `Octree.h`: hierarchical AABB broadphase for integer IDs with AABB and sphere
  queries.

Stage 5 P1 adds core infrastructure and advanced math helpers:

- `Interval.h` and `RangeSet.h`: open/closed scalar intervals and normalized
  multi-interval sets.
- `PolynomialRootSolver.h`: sorted unique real roots for linear, quadratic, and
  cubic polynomials.
- `GuardedInt.h`: checked integer arithmetic with invalid-state propagation.
- `SHMath.h`: low-order scalar spherical harmonic basis and coefficient helpers.
- `DualQuat.h`: rigid dual-quaternion transform helpers for rotation and
  translation.

Stage 6 P2 adds the first specialized systems layer:

- `TransformCalculus.h`: typed translation, scale, rotation, and rigid transform
  helpers with explicit composition.
- `BasicMathExpressionEvaluator.h`: deterministic numeric expression parsing for
  console/editor-style input.
- `Int128.h` and `BigInt.h`: MSVC-compatible larger integer helpers beyond
  native checked arithmetic.
- `DoubleFloat.h`: split high/low precision scalar and vector helpers for
  large-coordinate experiments.

## Scalar Policy

The first version is float-first. Public scalar helpers use `float` for angles,
tolerances, and nearly-equal checks unless a template is clearly more useful for
basic scalar operations such as `Min`, `Max`, `Clamp`, `Abs`, and `Lerp`.

Public angle helpers use degrees unless the function or type name explicitly says
radians. Radian constants and conversion helpers live in `MathCommon.h`.

## Future Matrix Policy

Future projection and matrix helpers should be left-handed and D3D-oriented by
default. Matrix storage and multiplication policy is row-major with row vectors.
When a shader path needs a different convention, the conversion should be
explicit at the boundary instead of changing Runtime Math semantics.

## SIMD Policy

The scalar path remains the reference behavior for Runtime Math. Stage 3 adds a
narrow `VectorRegister4f` pilot that may use SSE2 on supported targets, but any
future SIMD expansion should keep scalar reference tests and avoid changing
ordinary vector/matrix semantics.

## Dependency Boundaries

`engine/Runtime/Math` may depend on Core when needed, but common scalar math
headers should avoid pulling in broad engine systems. Math must not depend on
Application, RHI, RenderCore, Renderer, scene, editor, or game modules.

Other Runtime modules may consume Math through public headers. They should not
reach into Math private sources or tests.

## Roadmap Priorities After Stage 5 P1

P0 focused on runtime algorithm value that can be tested in isolation and used
soon by renderer, scene, editor, profiling, and debug workflows. The delivered
Stage 4 P0 surface is:

- `LowDiscrepancy.h`: Halton, Van der Corput, and Sobol sequence helpers.
- `Statistics.h`: running statistics and fixed-window moving averages.
- `ConvexHull2D.h`: deterministic 2D convex hull construction.
- `Octree.h`: hierarchical AABB broadphase for integer IDs.

P1 covered core infrastructure and advanced math that should follow when there
is a direct consumer or a focused stage. The delivered Stage 5 P1 surface is:

- `Interval.h` and `RangeSet.h` for open/closed bounds and normalized multi-range
  operations.
- `PolynomialRootSolver.h` for curve, geometry, and motion-analysis roots.
- `GuardedInt.h` for checked integer arithmetic around asset, allocation, index,
  and serialization boundaries.
- `SHMath.h` for low-order spherical harmonic lighting and probe data.
- `DualQuat.h` for animation and rigid transform blending.

P2 delivered first-pass specialized systems that are useful without binding to
editor, scripting, renderer, or world-coordinate systems yet:

- `TransformCalculus*.h` for generalized transform algebra.
- `BasicMathExpressionEvaluator.h` for console/editor expression input.
- `Int128.h` and `BigInt.h` for large integer use cases.
- `DoubleFloat.h` for large-world or high-precision rendering paths beyond the
  existing double vector bridge.

## Known Gaps Versus UE Math

This version is a usable engine math v0, not a full UE Math clone. Missing areas
include UE-scale large-world coordinate coverage, full templated scalar breadth,
broader SIMD and platform backends beyond the first SSE2 pilot, packed
vector/color formats beyond the first Stage 1 channel/normal types, deeper
matrix specializations, transform calculus beyond first-pass typed 3D helpers,
richer curve modes and editor-facing curve metadata, roots beyond the first
low-degree real solvers, production spherical-harmonic lighting integration
beyond scalar low-order helpers, low-discrepancy coverage beyond first-pass
Halton/Sobol helpers, production octree policies and specialized spatial
structures, broad unit tables, mesh geometry algorithms, image math integration,
and scripting/editor-facing wrappers. The current Math surface now covers the
P0/P1/P2 roadmap at first-pass depth, with remaining work shifting toward
consumer-driven depth and production integration.
