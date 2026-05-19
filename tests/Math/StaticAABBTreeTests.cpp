#include <Ant/Math/StaticAABBTree.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

namespace
{
    Ant::Math::Boxf MakeBox(float minX, float minY, float minZ, float maxX, float maxY, float maxZ)
    {
        return Ant::Math::Boxf(
            Ant::Math::Vector3f(minX, minY, minZ),
            Ant::Math::Vector3f(maxX, maxY, maxZ));
    }

    void CheckIds(const std::vector<std::uint64_t>& ids, std::initializer_list<std::uint64_t> expected)
    {
        CHECK(ids == std::vector<std::uint64_t>(expected));
    }
}

TEST_CASE("StaticAABBTree queries boxes and spheres deterministically", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 3, MakeBox(9.0f, 9.0f, 9.0f, 10.0f, 10.0f, 10.0f), 0x4u },
        { 1, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u },
        { 2, MakeBox(4.0f, 4.0f, 4.0f, 6.0f, 6.0f, 6.0f), 0x2u },
    });

    CHECK(tree.Count() == 3);
    CheckIds(tree.Query(MakeBox(-2.0f, -2.0f, -2.0f, 2.0f, 2.0f, 2.0f)), { 1 });
    CheckIds(tree.Query(Ant::Math::Spheref(Ant::Math::Vector3f(5.0f, 5.0f, 5.0f), 0.5f)), { 2 });
    CheckIds(tree.Query(MakeBox(-2.0f, -2.0f, -2.0f, 11.0f, 11.0f, 11.0f)), { 1, 2, 3 });
}

TEST_CASE("StaticAABBTree applies include and exclude filters", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 1, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u },
        { 2, MakeBox(0.5f, 0.5f, 0.5f, 2.0f, 2.0f, 2.0f), 0x2u },
        { 3, MakeBox(1.0f, 1.0f, 1.0f, 3.0f, 3.0f, 3.0f), 0x3u },
    });

    const Ant::Math::Boxf query = MakeBox(-2.0f, -2.0f, -2.0f, 4.0f, 4.0f, 4.0f);
    CheckIds(tree.Query(query, Ant::Math::QueryFilter{ 0x2u, 0u }), { 2, 3 });
    CheckIds(tree.Query(query, Ant::Math::QueryFilter{ 0xffffffffu, 0x2u }), { 1 });
    CHECK(Ant::Math::QueryFilter{ 0x1u, 0u }.Allows(0x1u));
    CHECK_FALSE(Ant::Math::QueryFilter{ 0x1u, 0u }.Allows(0x2u));
    CHECK_FALSE(Ant::Math::QueryFilter{ 0xffffffffu, 0x1u }.Allows(0x1u));
}

TEST_CASE("StaticAABBTree visitor can stop traversal early", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 1, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u },
        { 2, MakeBox(2.0f, -1.0f, -1.0f, 3.0f, 1.0f, 1.0f), 0x2u },
        { 3, MakeBox(4.0f, -1.0f, -1.0f, 5.0f, 1.0f, 1.0f), 0x4u },
    });

    std::vector<std::uint64_t> visited;
    const bool completed = tree.Visit(
        MakeBox(-2.0f, -2.0f, -2.0f, 6.0f, 2.0f, 2.0f),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return visited.size() < 2u;
        });

    CHECK_FALSE(completed);
    CHECK(visited.size() == 2u);

    visited.clear();
    CHECK(tree.Visit(
        MakeBox(-2.0f, -2.0f, -2.0f, 6.0f, 2.0f, 2.0f),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return true;
        },
        Ant::Math::QueryFilter{ 0x4u, 0u }));
    CHECK(visited == std::vector<std::uint64_t>{ 3u });
}

TEST_CASE("StaticAABBTree recursively splits entries larger than leaf size", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 10, MakeBox(-10.0f, -1.0f, -1.0f, -9.0f, 1.0f, 1.0f), 0x1u },
        { 20, MakeBox(-5.0f, -1.0f, -1.0f, -4.0f, 1.0f, 1.0f), 0x1u },
        { 30, MakeBox(0.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x2u },
        { 40, MakeBox(5.0f, -1.0f, -1.0f, 6.0f, 1.0f, 1.0f), 0x2u },
        { 50, MakeBox(10.0f, -1.0f, -1.0f, 11.0f, 1.0f, 1.0f), 0x4u },
        { 60, MakeBox(15.0f, -1.0f, -1.0f, 16.0f, 1.0f, 1.0f), 0x8u },
    });

    CHECK(tree.Count() == 6);
    CheckIds(tree.Query(MakeBox(-6.0f, -2.0f, -2.0f, 6.0f, 2.0f, 2.0f)), { 20, 30, 40 });
    CheckIds(tree.Query(MakeBox(-20.0f, -2.0f, -2.0f, 20.0f, 2.0f, 2.0f), Ant::Math::QueryFilter{ 0x8u, 0u }), { 60 });
    CheckIds(tree.Query(Ant::Math::Spheref(Ant::Math::Vector3f(10.5f, 0.0f, 0.0f), 0.25f)), { 50 });
}

TEST_CASE("StaticAABBTree normalizes degenerate and reversed bounds", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 10, MakeBox(2.0f, 2.0f, 2.0f, -2.0f, -2.0f, -2.0f), 0x1u },
        { 11, MakeBox(5.0f, 5.0f, 5.0f, 5.0f, 5.0f, 5.0f), 0x1u },
    });

    CheckIds(tree.Query(MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f)), { 10 });
    CheckIds(tree.Query(Ant::Math::Spheref(Ant::Math::Vector3f(5.0f, 5.0f, 5.0f), 0.0f)), { 11 });
    CheckIds(tree.Query(MakeBox(1.0f, 1.0f, 1.0f, -1.0f, -1.0f, -1.0f)), { 10 });
}

TEST_CASE("StaticAABBTree clears and rebuilds entries", "[Math][StaticAABBTree]")
{
    Ant::Math::StaticAABBTree tree;
    tree.Build({
        { 1, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u },
    });
    tree.Clear();

    CHECK(tree.Count() == 0);
    CHECK(tree.Query(MakeBox(-2.0f, -2.0f, -2.0f, 2.0f, 2.0f, 2.0f)).empty());

    tree.Build({
        { 2, MakeBox(4.0f, 4.0f, 4.0f, 6.0f, 6.0f, 6.0f), 0x1u },
    });
    CHECK(tree.Count() == 1);
    CheckIds(tree.Query(MakeBox(3.0f, 3.0f, 3.0f, 7.0f, 7.0f, 7.0f)), { 2 });
}
