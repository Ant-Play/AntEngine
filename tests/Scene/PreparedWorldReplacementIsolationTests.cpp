#include "Actor.h"
#include "PreparedWorldReplacement.h"
#include "SceneComponent.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstddef>
#include <stdexcept>
#include <utility>

TEST_CASE(
    "Prepared candidate topology rejects reparenting before detach or child allocation",
    "[Scene][Authoring][PreparedReplacement][Isolation]")
{
    using Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    Ant::Scene::Actor* const candidate = staging.ResolveActor(
        staging.SpawnActor("Candidate hierarchy"));
    REQUIRE(candidate != nullptr);

    auto& root = candidate->AddComponent<Ant::Scene::SceneComponent>();
    auto& oldParent = candidate->AddComponent<Ant::Scene::SceneComponent>();
    auto& child = candidate->AddComponent<Ant::Scene::SceneComponent>();
    auto& newParent = candidate->AddComponent<Ant::Scene::SceneComponent>();
    oldParent.AttachTo(root);
    newParent.AttachTo(root);
    child.AttachTo(oldParent);

    REQUIRE(candidate->GetRootComponent() == &root);
    REQUIRE(child.GetAttachParent() == &oldParent);
    REQUIRE(oldParent.GetAttachChildCount() == 1);
    REQUIRE(oldParent.GetAttachChild(0) == &child);
    REQUIRE(newParent.GetAttachChildCount() == 0);
    REQUIRE(PreparedWorldReplacementTestAccess::GetAttachChildCapacity(
        newParent) == 0);

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(
        std::move(preparation.GetValue()));
    REQUIRE(prepared.IsPrepared());
    REQUIRE(candidate->GetWorld() != nullptr);
    Ant::Scene::World& privateOwner = *candidate->GetWorld();
    const std::uint64_t revisionBefore = privateOwner.GetMutationRevision();
    const std::size_t oldParentCapacityBefore =
        PreparedWorldReplacementTestAccess::GetAttachChildCapacity(oldParent);
    const std::size_t newParentCapacityBefore =
        PreparedWorldReplacementTestAccess::GetAttachChildCapacity(newParent);

    CHECK_THROWS_AS(child.AttachTo(newParent), std::logic_error);

    CHECK(child.GetAttachParent() == &oldParent);
    REQUIRE(oldParent.GetAttachChildCount() == 1);
    CHECK(oldParent.GetAttachChild(0) == &child);
    CHECK(newParent.GetAttachChildCount() == 0);
    CHECK(PreparedWorldReplacementTestAccess::GetAttachChildCapacity(oldParent)
        == oldParentCapacityBefore);
    CHECK(PreparedWorldReplacementTestAccess::GetAttachChildCapacity(newParent)
        == newParentCapacityBefore);
    CHECK(privateOwner.GetMutationRevision() == revisionBefore);

    child.DetachFromParent();
    CHECK(child.GetAttachParent() == &oldParent);
    REQUIRE(oldParent.GetAttachChildCount() == 1);
    CHECK(oldParent.GetAttachChild(0) == &child);
    CHECK(newParent.GetAttachChildCount() == 0);
    CHECK(PreparedWorldReplacementTestAccess::GetAttachChildCapacity(oldParent)
        == oldParentCapacityBefore);
    CHECK(PreparedWorldReplacementTestAccess::GetAttachChildCapacity(newParent)
        == newParentCapacityBefore);
    CHECK(privateOwner.GetMutationRevision() == revisionBefore);
}
