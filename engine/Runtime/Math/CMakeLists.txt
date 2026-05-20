add_library(AntMath STATIC
  include/Ant/Math/AdvancedGeometry.h
  include/Ant/Math/Angle.h
  include/Ant/Math/BasicMathExpressionEvaluator.h
  include/Ant/Math/BigInt.h
  include/Ant/Math/Bounds.h
  include/Ant/Math/Broadphase.h
  include/Ant/Math/Color.h
  include/Ant/Math/ColorList.h
  include/Ant/Math/ConvexHull2D.h
  include/Ant/Math/ConvexHull3.h
  include/Ant/Math/Delaunay3.h
  include/Ant/Math/DoubleFloat.h
  include/Ant/Math/DynamicAABBTree.h
  include/Ant/Math/DualQuat.h
  include/Ant/Math/ExactPredicates.h
  include/Ant/Math/FloatPacker.h
  include/Ant/Math/Float16.h
  include/Ant/Math/Geometry.h
  include/Ant/Math/GeometryDistance.h
  include/Ant/Math/GeometryIntersection.h
  include/Ant/Math/GeometryQueries.h
  include/Ant/Math/GuardedInt.h
  include/Ant/Math/IndexTypes.h
  include/Ant/Math/Int128.h
  include/Ant/Math/IntVector.h
  include/Ant/Math/InterpCurve.h
  include/Ant/Math/Interval.h
  include/Ant/Math/LowDiscrepancy.h
  include/Ant/Math/Math.h
  include/Ant/Math/MathCommon.h
  include/Ant/Math/MathInterpolation.h
  include/Ant/Math/MathFwd.h
  include/Ant/Math/Matrix.h
  include/Ant/Math/MatrixTypes.h
  include/Ant/Math/MeshSpatial.h
  include/Ant/Math/MeshOccupancy.h
  include/Ant/Math/Narrowphase.h
  include/Ant/Math/Noise.h
  include/Ant/Math/Octree.h
  include/Ant/Math/PackedTypes.h
  include/Ant/Math/PlatformMath.h
  include/Ant/Math/PolynomialRootSolver.h
  include/Ant/Math/PrecisionCast.h
  include/Ant/Math/Quaternion.h
  include/Ant/Math/Random.h
  include/Ant/Math/Range.h
  include/Ant/Math/RealTypes.h
  include/Ant/Math/RangeSet.h
  include/Ant/Math/RenderRelativeMatrix.h
  include/Ant/Math/Rotator.h
  include/Ant/Math/SHMath.h
  include/Ant/Math/SimdDetection.h
  include/Ant/Math/SoAMath.h
  include/Ant/Math/SpatialQuery.h
  include/Ant/Math/Statistics.h
  include/Ant/Math/StaticAABBTree.h
  include/Ant/Math/Transform.h
  include/Ant/Math/TransformCalculus.h
  include/Ant/Math/TransformVectorized.h
  include/Ant/Math/UnitConversion.h
  include/Ant/Math/Vector.h
  include/Ant/Math/VectorizedMath.h
  include/Ant/Math/VectorRegister.h
  src/Matrix.cpp
  src/Vector.cpp
)

add_library(Ant::Math ALIAS AntMath)

target_include_directories(AntMath PUBLIC
  include
)

target_link_libraries(AntMath PUBLIC
  Ant::Core
)

ant_configure_target(AntMath)
