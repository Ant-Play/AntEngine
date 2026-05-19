#include <Ant/Math/SpatialQuery.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

namespace
{
    bool ContainsId(const std::vector<std::uint64_t>& ids, std::uint64_t id)
    {
        for (const std::uint64_t candidate : ids)
        {
            if (candidate == id)
            {
                return true;
            }
        }

        return false;
    }
}

TEST_CASE("SpatialHashGrid queries boxes and spheres", "[Math][SpatialQuery]")
{
    Ant::Math::SpatialHashGrid grid(4.0f);
    grid.Add(1, Ant::Math::Boxf(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f)));
    grid.Add(2, Ant::Math::Boxf(Ant::Math::Vector3f(8.0f, -1.0f, -1.0f), Ant::Math::Vector3f(10.0f, 1.0f, 1.0f)));
    grid.Add(3, Ant::Math::Boxf(Ant::Math::Vector3f(40.0f, 0.0f, 0.0f), Ant::Math::Vector3f(42.0f, 2.0f, 2.0f)));

    CHECK(grid.Count() == 3);

    const std::vector<std::uint64_t> originHits = grid.Query(
        Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)));
    CHECK(ContainsId(originHits, 1));
    CHECK_FALSE(ContainsId(originHits, 2));
    CHECK_FALSE(ContainsId(originHits, 3));

    const std::vector<std::uint64_t> sphereHits = grid.Query(
        Ant::Math::Spheref(Ant::Math::Vector3f(9.0f, 0.0f, 0.0f), 2.0f));
    CHECK(ContainsId(sphereHits, 2));
    CHECK_FALSE(ContainsId(sphereHits, 3));
}

TEST_CASE("SpatialHashGrid updates removes and clears entries", "[Math][SpatialQuery]")
{
    Ant::Math::SpatialHashGrid grid(5.0f);
    grid.Add(7, Ant::Math::Boxf(Ant::Math::Vector3f(20.0f, 0.0f, 0.0f), Ant::Math::Vector3f(21.0f, 1.0f, 1.0f)));
    grid.Update(7, Ant::Math::Boxf(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f)));

    const std::vector<std::uint64_t> movedHits = grid.Query(
        Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)));
    CHECK(ContainsId(movedHits, 7));

    CHECK(grid.Remove(7));
    CHECK_FALSE(grid.Remove(7));
    CHECK(grid.Query(Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f))).empty());

    grid.Clear();
    CHECK(grid.Count() == 0);
    CHECK(grid.Query(Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f))).empty());
}

TEST_CASE("SpatialHashGrid visitor deduplicates multi-cell entries and can stop early", "[Math][SpatialQuery]")
{
    Ant::Math::SpatialHashGrid grid(2.0f);
    grid.Add(1, Ant::Math::Boxf(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(3.0f, 1.0f, 1.0f)));
    grid.Add(2, Ant::Math::Boxf(Ant::Math::Vector3f(6.0f, -1.0f, -1.0f), Ant::Math::Vector3f(7.0f, 1.0f, 1.0f)));

    std::vector<std::uint64_t> visited;
    CHECK(grid.Visit(
        Ant::Math::Boxf(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f), Ant::Math::Vector3f(4.0f, 2.0f, 2.0f)),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return true;
        }));
    CHECK(visited == std::vector<std::uint64_t>{ 1u });

    visited.clear();
    const bool completed = grid.Visit(
        Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 0.0f, 0.0f), 10.0f),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return false;
        });
    CHECK_FALSE(completed);
    CHECK(visited.size() == 1u);
}
