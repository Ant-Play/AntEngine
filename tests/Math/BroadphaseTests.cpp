#include "Collision/Broadphase.h"

#include <catch_amalgamated.hpp>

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

TEST_CASE("Naive broadphase emits deterministic overlapping pairs", "[Math][Broadphase]")
{
    const std::vector<Ant::Math::TBroadphaseEntry<float>> entries = {
        { 3u, MakeBox(10.0f, 0.0f, 0.0f, 11.0f, 1.0f, 1.0f), 0x1u },
        { 1u, MakeBox(-1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f), 0x1u },
        { 2u, MakeBox(0.5f, 0.5f, 0.5f, 2.0f, 2.0f, 2.0f), 0x1u },
        { 4u, MakeBox(1.5f, 1.5f, 1.5f, 3.0f, 3.0f, 3.0f), 0x2u },
    };

    CHECK(Ant::Math::TNaiveBroadphase<float>::FindPairs(entries)
          == std::vector<Ant::Math::FBroadphasePair>{
              { 1u, 2u },
              { 2u, 4u },
          });
    CHECK(Ant::Math::TNaiveBroadphase<float>::FindPairs(entries, Ant::Math::QueryFilter{ 0x2u, 0u })
          == std::vector<Ant::Math::FBroadphasePair>{
              { 2u, 4u },
          });
}
