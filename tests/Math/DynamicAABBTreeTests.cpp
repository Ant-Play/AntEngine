#include <Ant/Math/DynamicAABBTree.h>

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
}

TEST_CASE("DynamicAABBTree lazily rebuilds and filters updated entries", "[Math][DynamicAABBTree]")
{
    Ant::Math::DynamicAABBTree tree;
    tree.Add(1u, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u);
    tree.Add(2u, MakeBox(8.0f, -1.0f, -1.0f, 9.0f, 1.0f, 1.0f), 0x2u);

    CHECK(tree.Count() == 2u);
    CHECK(tree.IsDirty());
    CHECK(tree.Query(MakeBox(-2.0f, -2.0f, -2.0f, 2.0f, 2.0f, 2.0f)) == std::vector<std::uint64_t>{ 1u });
    CHECK_FALSE(tree.IsDirty());

    CHECK(tree.Update(2u, MakeBox(0.5f, 0.5f, 0.5f, 2.0f, 2.0f, 2.0f), 0x4u));
    CHECK(tree.IsDirty());
    CHECK(tree.Query(
              MakeBox(-2.0f, -2.0f, -2.0f, 3.0f, 3.0f, 3.0f),
              Ant::Math::QueryFilter{ 0x4u, 0u })
          == std::vector<std::uint64_t>{ 2u });

    CHECK_FALSE(tree.Refit(99u, MakeBox(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f)));
    CHECK(tree.Refit(1u, MakeBox(10.0f, 10.0f, 10.0f, 11.0f, 11.0f, 11.0f)));
    CHECK(tree.Query(MakeBox(-2.0f, -2.0f, -2.0f, 3.0f, 3.0f, 3.0f)) == std::vector<std::uint64_t>{ 2u });
}

TEST_CASE("DynamicAABBTree visitor can stop traversal early", "[Math][DynamicAABBTree]")
{
    Ant::Math::DynamicAABBTree tree;
    tree.Add(1u, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f));
    tree.Add(2u, MakeBox(2.0f, -1.0f, -1.0f, 3.0f, 1.0f, 1.0f));

    std::vector<std::uint64_t> visited;
    const bool completed = tree.Visit(
        MakeBox(-2.0f, -2.0f, -2.0f, 4.0f, 2.0f, 2.0f),
        [&visited](std::uint64_t id, const Ant::Math::Boxf&) {
            visited.push_back(id);
            return false;
        });

    CHECK_FALSE(completed);
    CHECK(visited.size() == 1u);
}
