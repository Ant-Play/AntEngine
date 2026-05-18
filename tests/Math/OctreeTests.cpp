#include <Ant/Math/Octree.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

namespace
{
    bool HasId(const std::vector<std::uint64_t>& ids, std::uint64_t id)
    {
        for (std::uint64_t candidate : ids)
        {
            if (candidate == id)
            {
                return true;
            }
        }

        return false;
    }
}

TEST_CASE("Octree inserts and queries bounds without duplicates", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(1u, Ant::Math::Box(Ant::Math::Vector3(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3(2.0f, 2.0f, 2.0f)));
    octree.Add(2u, Ant::Math::Box(Ant::Math::Vector3(40.0f, 0.0f, 0.0f), Ant::Math::Vector3(42.0f, 2.0f, 2.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Box(
        Ant::Math::Vector3(-4.0f, -4.0f, -4.0f),
        Ant::Math::Vector3(4.0f, 4.0f, 4.0f)));

    CHECK(HasId(hits, 1u));
    CHECK_FALSE(HasId(hits, 2u));
    CHECK(hits.size() == 1u);
}

TEST_CASE("Octree updates removes and clears entries", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(7u, Ant::Math::Box(Ant::Math::Vector3(20.0f, 0.0f, 0.0f), Ant::Math::Vector3(21.0f, 1.0f, 1.0f)));
    CHECK(octree.Update(7u, Ant::Math::Box(Ant::Math::Vector3(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3(1.0f, 1.0f, 1.0f))));
    CHECK(HasId(octree.Query(Ant::Math::Box(Ant::Math::Vector3(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3(2.0f, 2.0f, 2.0f))), 7u));
    CHECK(octree.Remove(7u));
    CHECK_FALSE(octree.Remove(7u));
    CHECK(octree.Count() == 0u);

    octree.Add(8u, Ant::Math::Box(Ant::Math::Vector3::Zero(), Ant::Math::Vector3(1.0f, 1.0f, 1.0f)));
    octree.Clear();
    CHECK(octree.Count() == 0u);
}

TEST_CASE("Octree sphere query filters AABB candidates", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Box(
        Ant::Math::Vector3(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3(100.0f, 100.0f, 100.0f)));

    octree.Add(11u, Ant::Math::Box(Ant::Math::Vector3(8.0f, -1.0f, -1.0f), Ant::Math::Vector3(10.0f, 1.0f, 1.0f)));
    octree.Add(12u, Ant::Math::Box(Ant::Math::Vector3(20.0f, 0.0f, 0.0f), Ant::Math::Vector3(21.0f, 1.0f, 1.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Sphere(Ant::Math::Vector3(9.0f, 0.0f, 0.0f), 2.0f));
    CHECK(HasId(hits, 11u));
    CHECK_FALSE(HasId(hits, 12u));
}
