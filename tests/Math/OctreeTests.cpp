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
    Ant::Math::Octree octree(Ant::Math::Boxf(
        Ant::Math::Vector3f(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3f(100.0f, 100.0f, 100.0f)));

    octree.Add(1u, Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)));
    octree.Add(2u, Ant::Math::Boxf(Ant::Math::Vector3f(40.0f, 0.0f, 0.0f), Ant::Math::Vector3f(42.0f, 2.0f, 2.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Boxf(
        Ant::Math::Vector3f(-4.0f, -4.0f, -4.0f),
        Ant::Math::Vector3f(4.0f, 4.0f, 4.0f)));

    CHECK(HasId(hits, 1u));
    CHECK_FALSE(HasId(hits, 2u));
    CHECK(hits.size() == 1u);
}

TEST_CASE("Octree updates removes and clears entries", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Boxf(
        Ant::Math::Vector3f(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3f(100.0f, 100.0f, 100.0f)));

    octree.Add(7u, Ant::Math::Boxf(Ant::Math::Vector3f(20.0f, 0.0f, 0.0f), Ant::Math::Vector3f(21.0f, 1.0f, 1.0f)));
    CHECK(octree.Update(7u, Ant::Math::Boxf(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f))));
    CHECK(HasId(octree.Query(Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f))), 7u));
    CHECK(octree.Remove(7u));
    CHECK_FALSE(octree.Remove(7u));
    CHECK(octree.Count() == 0u);

    octree.Add(8u, Ant::Math::Boxf(Ant::Math::Vector3f::Zero(), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f)));
    octree.Clear();
    CHECK(octree.Count() == 0u);
}

TEST_CASE("Octree sphere query filters AABB candidates", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Boxf(
        Ant::Math::Vector3f(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3f(100.0f, 100.0f, 100.0f)));

    octree.Add(11u, Ant::Math::Boxf(Ant::Math::Vector3f(8.0f, -1.0f, -1.0f), Ant::Math::Vector3f(10.0f, 1.0f, 1.0f)));
    octree.Add(12u, Ant::Math::Boxf(Ant::Math::Vector3f(20.0f, 0.0f, 0.0f), Ant::Math::Vector3f(21.0f, 1.0f, 1.0f)));

    const std::vector<std::uint64_t> hits = octree.Query(Ant::Math::Spheref(Ant::Math::Vector3f(9.0f, 0.0f, 0.0f), 2.0f));
    CHECK(HasId(hits, 11u));
    CHECK_FALSE(HasId(hits, 12u));
}

TEST_CASE("Octree visitor supports early-out for box and sphere queries", "[Math][Octree]")
{
    Ant::Math::Octree octree(Ant::Math::Boxf(
        Ant::Math::Vector3f(-100.0f, -100.0f, -100.0f),
        Ant::Math::Vector3f(100.0f, 100.0f, 100.0f)));

    octree.Add(1u, Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)));
    octree.Add(2u, Ant::Math::Boxf(Ant::Math::Vector3f(4.0f, -1.0f, -1.0f), Ant::Math::Vector3f(6.0f, 1.0f, 1.0f)));

    std::vector<std::uint64_t> visited;
    const bool completed = octree.Visit(
        Ant::Math::Boxf(Ant::Math::Vector3f(-5.0f, -5.0f, -5.0f), Ant::Math::Vector3f(7.0f, 5.0f, 5.0f)),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return false;
        });
    CHECK_FALSE(completed);
    CHECK(visited.size() == 1u);

    visited.clear();
    CHECK(octree.Visit(
        Ant::Math::Spheref(Ant::Math::Vector3f(5.0f, 0.0f, 0.0f), 2.0f),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return true;
        }));
    CHECK(visited.size() == 1u);
    CHECK(visited[0] == 2u);
}
