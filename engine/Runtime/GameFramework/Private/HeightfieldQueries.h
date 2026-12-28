#pragma once

#include "GameplayQueries.h"

namespace Ant::Asset
{
    class HeightfieldAsset;
}

namespace Ant::Game::Private
{
    [[nodiscard]] bool IsQueryableHeightfieldTransform(const Math::Matrix4x4& toWorld) noexcept;

    [[nodiscard]] std::optional<GameplayHit> RaycastHeightfield(
        const Ant::Asset::HeightfieldAsset& asset, const Math::Matrix4x4& toWorld,
        const Math::Ray& ray, double distance, GameplayHit hit);

    [[nodiscard]] std::optional<GameplayHit> SweepHeightfield(
        const Ant::Asset::HeightfieldAsset& asset, const Math::Matrix4x4& toWorld,
        const GameplayCapsule& capsule, const Math::Vector3& delta, double maxTime, GameplayHit hit);
} // namespace Ant::Game::Private
