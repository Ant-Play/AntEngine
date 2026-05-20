add_library(AntGeometryCore STATIC
  Private/GeometryCore.cpp
  Public/AdvancedGeometry.h
  Public/GeometryCore.h
  Public/IndexTypes.h
  Public/Collision/Broadphase.h
  Public/Collision/Narrowphase.h
  Public/CompGeom/ConvexHull2D.h
  Public/CompGeom/ConvexHull3.h
  Public/CompGeom/Delaunay3.h
  Public/CompGeom/ExactPredicates.h
  Public/Distance/GeometryDistance.h
  Public/Intersection/GeometryIntersection.h
  Public/Intersection/GeometryQueries.h
  Public/Spatial/DynamicAABBTree.h
  Public/Spatial/MeshOccupancy.h
  Public/Spatial/MeshSpatial.h
  Public/Spatial/Octree.h
  Public/Spatial/SpatialQuery.h
  Public/Spatial/StaticAABBTree.h
)

add_library(Ant::GeometryCore ALIAS AntGeometryCore)

target_include_directories(AntGeometryCore
  PUBLIC
    Public
)

target_link_libraries(AntGeometryCore PUBLIC
  Ant::Core
)

ant_configure_target(AntGeometryCore)
