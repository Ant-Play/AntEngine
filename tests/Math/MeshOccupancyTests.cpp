#include <Ant/Math/MeshOccupancy.h>
#include <Ant/Math/MeshSpatial.h>

#include <catch_amalgamated.hpp>

namespace
{
    Ant::Math::TStaticTriangleMesh<double> MakeClosedTetrahedron()
    {
        Ant::Math::TStaticTriangleMesh<double> mesh;
        mesh.Vertices = {
            Ant::Math::Vector3(0.0, 0.0, 0.0),
            Ant::Math::Vector3(1.0, 0.0, 0.0),
            Ant::Math::Vector3(0.0, 1.0, 0.0),
            Ant::Math::Vector3(0.0, 0.0, 1.0),
        };
        mesh.Triangles = {
            Ant::Math::FIndex3i(0, 2, 1),
            Ant::Math::FIndex3i(0, 1, 3),
            Ant::Math::FIndex3i(0, 3, 2),
            Ant::Math::FIndex3i(1, 2, 3),
        };
        return mesh;
    }
}

TEST_CASE("Mesh winding query classifies closed mesh occupancy", "[Math][MeshOccupancy]")
{
    const Ant::Math::TStaticTriangleMesh<double> mesh = MakeClosedTetrahedron();
    Ant::Math::TMeshWindingQuery<Ant::Math::TStaticTriangleMesh<double>> winding(&mesh);

    CHECK(winding.ComputeWindingNumber(Ant::Math::Vector3(0.1, 0.1, 0.1)) == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(winding.ComputeWindingNumber(Ant::Math::Vector3(2.0, 2.0, 2.0)) == Catch::Approx(0.0).margin(1.0e-8));
    CHECK(winding.ClassifyPoint(Ant::Math::Vector3(0.1, 0.1, 0.1)) == Ant::Math::EMeshOccupancy::Inside);
    CHECK(winding.ClassifyPoint(Ant::Math::Vector3(2.0, 2.0, 2.0)) == Ant::Math::EMeshOccupancy::Outside);
    CHECK(winding.ClassifyPoint(Ant::Math::Vector3(0.25, 0.25, 0.0)) == Ant::Math::EMeshOccupancy::Boundary);
    CHECK(winding.IsInside(Ant::Math::Vector3(0.1, 0.1, 0.1)));
}
