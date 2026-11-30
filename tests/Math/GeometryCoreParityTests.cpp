#include "CompGeom/ConvexHull3.h"
#include "CompGeom/Delaunay3.h"
#include "CompGeom/ExactPredicates.h"
#include "Distance/GeometryDistance.h"
#include "Intersection/GeometryIntersection.h"
#include "Spatial/MeshSpatial.h"

#include <catch_amalgamated.hpp>

#include <vector>

TEST_CASE("GeometryCore distance queries expose UE-style closest feature data", "[Math][GeometryCore]")
{
    const Ant::Math::Triangle triangle(
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(2.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 2.0, 0.0));

    const Ant::Math::TDistPoint3Triangle3<double> pointQuery(Ant::Math::Vector3(0.5, 0.5, 2.0), triangle);
    CHECK(pointQuery.GetSquared() == Catch::Approx(4.0));
    CHECK(pointQuery.ClosestTrianglePoint.IsNearlyEqual(Ant::Math::Vector3(0.5, 0.5, 0.0)));
    CHECK(pointQuery.Barycentric.IsNearlyEqual(Ant::Math::Vector3(0.5, 0.25, 0.25)));

    const Ant::Math::TDistSegment3Triangle3<double> segmentQuery(
        Ant::Math::LineSegment(Ant::Math::Vector3(0.5, 0.5, 3.0), Ant::Math::Vector3(0.5, 0.5, -3.0)),
        triangle);
    CHECK(segmentQuery.GetSquared() == Catch::Approx(0.0));
    CHECK(segmentQuery.ClosestTrianglePoint.IsNearlyEqual(Ant::Math::Vector3(0.5, 0.5, 0.0)));

    const Ant::Math::Triangle separated(
        Ant::Math::Vector3(4.0, 0.0, 0.0),
        Ant::Math::Vector3(5.0, 0.0, 0.0),
        Ant::Math::Vector3(4.0, 1.0, 0.0));
    const Ant::Math::TDistTriangle3Triangle3<double> triangleQuery(triangle, separated);
    CHECK(triangleQuery.Get() == Catch::Approx(2.0));
    CHECK(triangleQuery.ClosestPointA.IsNearlyEqual(Ant::Math::Vector3(2.0, 0.0, 0.0)));
    CHECK(triangleQuery.ClosestPointB.IsNearlyEqual(Ant::Math::Vector3(4.0, 0.0, 0.0)));
}

TEST_CASE("GeometryCore intersection queries cover triangle pairs and oriented boxes", "[Math][GeometryCore]")
{
    const Ant::Math::Triangle base(
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(2.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 2.0, 0.0));
    const Ant::Math::Triangle cutter(
        Ant::Math::Vector3(0.5, -1.0, -1.0),
        Ant::Math::Vector3(0.5, 1.0, 1.0),
        Ant::Math::Vector3(0.5, 2.0, -1.0));

    const Ant::Math::TTriangleTriangleIntersection<double> triHit = Ant::Math::TriangleTriangleIntersection(base, cutter);
    CHECK(triHit.Intersects);
    CHECK(triHit.PointCount >= 1);

    const Ant::Math::OrientedBox box(
        Ant::Math::Vector3::Zero(),
        Ant::Math::Vector3(1.0, 2.0, 1.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 45.0));
    const Ant::Math::RaycastHit obbHit = Ant::Math::RaycastOrientedBox(
        Ant::Math::Ray(Ant::Math::Vector3(-5.0, 0.0, 0.0), Ant::Math::Vector3(1.0, 0.0, 0.0)),
        box);
    CHECK(obbHit.Hit);
    CHECK(obbHit.Time > 2.0);
    CHECK(obbHit.Time < 5.0);
    CHECK(box.Contains(obbHit.Point));

    const Ant::Math::Plane halfspace(Ant::Math::Vector3(0.0, 0.0, 1.0), -2.0);
    CHECK(Ant::Math::TestIntersection(halfspace, Ant::Math::Sphere(Ant::Math::Vector3(0.0, 0.0, 1.25), 1.0)));
    CHECK_FALSE(Ant::Math::TestIntersection(halfspace, Ant::Math::Sphere(Ant::Math::Vector3(0.0, 0.0, 0.25), 0.5)));
}

TEST_CASE("GeometryCore mesh spatial surface finds nearest and ray-hit triangles", "[Math][GeometryCore]")
{
    Ant::Math::TStaticTriangleMesh<double> mesh;
    mesh.Vertices = {
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(2.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 2.0, 0.0),
        Ant::Math::Vector3(2.0, 2.0, 0.0),
    };
    mesh.Triangles = {
        Ant::Math::FIndex3i(0, 1, 2),
        Ant::Math::FIndex3i(1, 3, 2),
    };

    Ant::Math::TMeshAABBTree3<Ant::Math::TStaticTriangleMesh<double>> tree(&mesh);
    double nearestDistanceSquared = 0.0;
    CHECK(tree.FindNearestTriangle(Ant::Math::Vector3(0.25, 0.25, 3.0), nearestDistanceSquared) == 0);
    CHECK(nearestDistanceSquared == Catch::Approx(9.0));
    CHECK(tree.FindNearestPoint(Ant::Math::Vector3(0.25, 0.25, 3.0)).IsNearlyEqual(Ant::Math::Vector3(0.25, 0.25, 0.0)));

    double hitTime = 0.0;
    int hitTriangle = -1;
    Ant::Math::Vector3 barycentric;
    CHECK(tree.FindNearestHitTriangle(
        Ant::Math::Ray(Ant::Math::Vector3(0.25, 0.25, 3.0), Ant::Math::Vector3(0.0, 0.0, -1.0)),
        hitTime,
        hitTriangle,
        barycentric));
    CHECK(hitTriangle == 0);
    CHECK(hitTime == Catch::Approx(3.0));
    CHECK(barycentric.IsNearlyEqual(Ant::Math::Vector3(0.75, 0.125, 0.125)));

    Ant::Math::TStaticTriangleMesh<double> replacement;
    tree.SetMesh(&replacement, false);
    REQUIRE(tree.GetTriangleCount() == 0u);
    REQUIRE(tree.GetNodeCount() == 0u);
    CHECK(tree.GetLeafCount() == 0u);
    CHECK(tree.GetMaxDepth() == 0u);
    CHECK(tree.FindNearestTriangle(Ant::Math::Vector3::Zero(), nearestDistanceSquared) == -1);
    replacement.Vertices = mesh.Vertices;
    replacement.Triangles = {Ant::Math::FIndex3i(0, 1, 2)};
    tree.Build();
    CHECK(tree.GetTriangleCount() == 1u);
    CHECK(tree.FindNearestTriangle(Ant::Math::Vector3::Zero(), nearestDistanceSquared) == 0);
}

TEST_CASE("GeometryCore mesh AABB tree exposes BVH traversal and early-out", "[Math][GeometryCore]")
{
    Ant::Math::TStaticTriangleMesh<double> mesh;
    mesh.Vertices = {
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(1.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 1.0, 0.0),
        Ant::Math::Vector3(4.0, 0.0, 0.0),
        Ant::Math::Vector3(5.0, 0.0, 0.0),
        Ant::Math::Vector3(4.0, 1.0, 0.0),
        Ant::Math::Vector3(8.0, 0.0, 0.0),
        Ant::Math::Vector3(9.0, 0.0, 0.0),
        Ant::Math::Vector3(8.0, 1.0, 0.0),
        Ant::Math::Vector3(12.0, 0.0, 0.0),
        Ant::Math::Vector3(13.0, 0.0, 0.0),
        Ant::Math::Vector3(12.0, 1.0, 0.0),
        Ant::Math::Vector3(16.0, 0.0, 0.0),
        Ant::Math::Vector3(17.0, 0.0, 0.0),
        Ant::Math::Vector3(16.0, 1.0, 0.0),
        Ant::Math::Vector3(20.0, 0.0, 0.0),
        Ant::Math::Vector3(21.0, 0.0, 0.0),
        Ant::Math::Vector3(20.0, 1.0, 0.0),
    };
    mesh.Triangles = {
        Ant::Math::FIndex3i(0, 1, 2),
        Ant::Math::FIndex3i(3, 4, 5),
        Ant::Math::FIndex3i(6, 7, 8),
        Ant::Math::FIndex3i(9, 10, 11),
        Ant::Math::FIndex3i(12, 13, 14),
        Ant::Math::FIndex3i(15, 16, 17),
    };

    Ant::Math::TMeshAABBTree3<Ant::Math::TStaticTriangleMesh<double>> tree(&mesh);
    CHECK(tree.GetTriangleCount() == 6u);
    CHECK(tree.GetNodeCount() > 1u);
    CHECK(tree.GetLeafCount() >= 2u);
    CHECK(tree.GetMaxDepth() >= 1u);

    std::vector<int> visited;
    const bool completed = tree.DoTraversal(
        Ant::Math::Box(Ant::Math::Vector3(-1.0, -1.0, -1.0), Ant::Math::Vector3(22.0, 2.0, 1.0)),
        [&visited](int triangleId, const Ant::Math::Box&) {
            visited.push_back(triangleId);
            return visited.size() < 2u;
        });
    CHECK_FALSE(completed);
    CHECK(visited.size() == 2u);

    visited.clear();
    CHECK(tree.DoTraversal(
        Ant::Math::Box(Ant::Math::Vector3(7.5, -1.0, -1.0), Ant::Math::Vector3(9.5, 2.0, 1.0)),
        [&visited](int triangleId, const Ant::Math::Box&) {
            visited.push_back(triangleId);
            return true;
        }));
    CHECK(visited == std::vector<int>{ 2 });
}

TEST_CASE("GeometryCore exact predicates and comp geom seeds expose UE-like APIs", "[Math][GeometryCore]")
{
    Ant::Math::ExactPredicates::Initialize();
    CHECK(Ant::Math::ExactPredicates::Orient3(
              Ant::Math::Vector3(0.0, 0.0, 0.0),
              Ant::Math::Vector3(1.0, 0.0, 0.0),
              Ant::Math::Vector3(0.0, 1.0, 0.0),
              Ant::Math::Vector3(0.0, 0.0, 1.0))
          > 0.0);

    Ant::Math::TConvexHull3<double> hull;
    const std::vector<Ant::Math::Vector3> tetraPoints = {
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(1.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 1.0, 0.0),
        Ant::Math::Vector3(0.0, 0.0, 1.0),
    };
    CHECK(hull.Solve(tetraPoints));
    CHECK(hull.GetTriangles().size() == 4u);
    CHECK(hull.GetNumHullPoints() == 4);
    CHECK(Ant::Math::TConvexHull3<double>::ComputeVolume(tetraPoints) == Catch::Approx(1.0 / 6.0));

    Ant::Math::FDelaunay3 delaunay;
    CHECK(delaunay.Triangulate(tetraPoints));
    CHECK(delaunay.GetTetrahedra().size() == 1u);
    CHECK(delaunay.IsDelaunay(tetraPoints));
}
