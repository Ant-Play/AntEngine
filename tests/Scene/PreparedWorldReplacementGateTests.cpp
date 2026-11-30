#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "PreparedWorldReplacement.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
    using PreparedOptional = std::optional<Ant::Scene::PreparedWorldReplacement>;
    using TestAccess = Ant::Scene::PreparedWorldReplacementTestAccess;

    struct PreflightAttempt final
    {
        Ant::Scene::World* m_Destination = nullptr;
        PreparedOptional* m_Prepared = nullptr;
        Ant::Scene::WorldReplacementCommitStatus m_Status =
            Ant::Scene::WorldReplacementCommitStatus::Published;
        std::size_t m_ObservedOperationDepth = 0;
        std::size_t m_ObservedActorCount = 0;
        std::uint64_t m_ObservedRevision = 0;
        int m_AttemptCount = 0;
        bool m_bUnexpectedPermit = false;

        void Invoke() noexcept
        {
            ++m_AttemptCount;
            if (m_Destination == nullptr)
            {
                return;
            }

            m_ObservedOperationDepth = TestAccess::GetPublicOperationDepth(*m_Destination);
            m_ObservedActorCount = m_Destination->GetActorCount();
            m_ObservedRevision = m_Destination->GetMutationRevision();
            if (m_Prepared == nullptr || !m_Prepared->has_value())
            {
                return;
            }

            auto preflight =
                m_Destination->PreflightPreparedReplacement(std::move(m_Prepared->value()));
            if (!preflight)
            {
                m_Status = preflight.GetError();
                return;
            }

            m_bUnexpectedPermit = true;
            m_Status = Ant::Scene::WorldReplacementCommitStatus::Published;
            Ant::Scene::WorldReplacementCommitPermit permit(std::move(preflight.GetValue()));
            permit.Abort();
        }
    };

    struct CandidateMutationProbe final
    {
        Ant::Scene::World* m_Destination = nullptr;
        int m_DestructionCount = 0;
        bool m_bMutationAccepted = false;
        bool m_bSawActivePermit = false;

        void OnCandidateDestruction() noexcept
        {
            ++m_DestructionCount;
            if (m_Destination == nullptr)
            {
                return;
            }

            m_bSawActivePermit = TestAccess::GetActiveReplacementPermitId(*m_Destination) != 0;
            try
            {
                m_bMutationAccepted =
                    m_Destination->SpawnActor("candidate destructor reentry").IsValid();
            }
            catch (...)
            {
                m_bMutationAccepted = false;
            }
        }
    };

    class CandidateMutationActor final : public Ant::Scene::Actor
    {
      public:
        CandidateMutationActor(std::string name, CandidateMutationProbe& probe)
            : Actor(std::move(name)), m_Probe(probe)
        {
        }

        ~CandidateMutationActor() noexcept override
        {
            m_Probe.OnCandidateDestruction();
        }

      private:
        CandidateMutationProbe& m_Probe;
    };

    class ConstructorPreflightActor final : public Ant::Scene::Actor
    {
      public:
        ConstructorPreflightActor(std::string name, PreflightAttempt& attempt)
            : Actor(std::move(name))
        {
            attempt.Invoke();
        }
    };

    class DestructorPreflightActor final : public Ant::Scene::Actor
    {
      public:
        DestructorPreflightActor(std::string name, PreflightAttempt& attempt)
            : Actor(std::move(name)), m_Attempt(attempt)
        {
        }

        ~DestructorPreflightActor() noexcept override
        {
            m_Attempt.Invoke();
        }

      private:
        PreflightAttempt& m_Attempt;
    };

    class BeginPlayPreflightComponent final : public Ant::Scene::ActorComponent
    {
      public:
        explicit BeginPlayPreflightComponent(PreflightAttempt& attempt) noexcept
            : m_Attempt(attempt)
        {
        }

      protected:
        void OnOwnerBeginPlay() override
        {
            m_Attempt.Invoke();
        }

      private:
        PreflightAttempt& m_Attempt;
    };

    class FactoryPreflightActor final : public Ant::Scene::Actor
    {
      public:
        explicit FactoryPreflightActor(std::string name) : Actor(std::move(name)) {}
    };

    PreflightAttempt* g_FactoryPreflightAttempt = nullptr;

    Ant::UniquePtr<Ant::Scene::Actor> MakeFactoryPreflightActor(std::string name)
    {
        if (g_FactoryPreflightAttempt != nullptr)
        {
            g_FactoryPreflightAttempt->Invoke();
        }
        return Ant::MakeUnique<FactoryPreflightActor>(std::move(name));
    }

    Ant::Reflection::TypeInfo MakeFactoryPreflightType()
    {
        Ant::Reflection::TypeInfo type(Ant::Reflection::TypeId::For<FactoryPreflightActor>(),
                                       "PreparedReplacementGateFactoryActor", "Test",
                                       sizeof(FactoryPreflightActor));
        type.SetBaseType(Ant::Reflection::TypeId::For<Ant::Scene::Actor>(), "Actor");
        type.SetConstructible(true);
        return type;
    }

    void EmplacePrepared(PreparedOptional& prepared, Ant::Scene::World& destination,
                         Ant::Scene::World&& staging)
    {
        auto preparation = destination.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        prepared.emplace(std::move(preparation.GetValue()));
        REQUIRE(prepared->IsPrepared());
    }
} // namespace

TEST_CASE("Prepared replacement preflight consumes invalid and moved tokens exactly once",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor("Candidate").IsValid());
    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());

    Ant::Scene::PreparedWorldReplacement movedFrom(std::move(preparation.GetValue()));
    Ant::Scene::PreparedWorldReplacement live(std::move(movedFrom));
    REQUIRE_FALSE(movedFrom.IsPrepared());
    REQUIRE(live.IsPrepared());

    auto invalidPreflight = destination.PreflightPreparedReplacement(std::move(movedFrom));
    REQUIRE_FALSE(invalidPreflight.HasValue());
    CHECK(invalidPreflight.GetError() == Status::InvalidOrConsumedToken);
    CHECK_FALSE(movedFrom.IsPrepared());
    CHECK(live.IsPrepared());
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);

    const Ant::Scene::WorldReplacementResult invalidReceipt =
        destination.CommitPreparedReplacement(std::move(movedFrom));
    CHECK(invalidReceipt.m_Status == Status::InvalidOrConsumedToken);
    CHECK_FALSE(invalidReceipt.m_bPublished);
    CHECK(invalidReceipt.m_ErrorMessage.empty());

    auto accepted = destination.PreflightPreparedReplacement(std::move(live));
    REQUIRE(accepted.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(std::move(accepted.GetValue()));
    REQUIRE(permit.IsArmed());
    CHECK_FALSE(live.IsPrepared());

    auto repeated = destination.PreflightPreparedReplacement(std::move(live));
    REQUIRE_FALSE(repeated.HasValue());
    CHECK(repeated.GetError() == Status::InvalidOrConsumedToken);
    REQUIRE(permit.IsArmed());

    permit.Abort();
    CHECK_FALSE(permit.IsArmed());
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
}

TEST_CASE("Raw prepared replacement compatibility returns the prebuilt busy receipt",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    int destructionCount = 0;
    class CountingCandidate final : public Ant::Scene::Actor
    {
      public:
        CountingCandidate(std::string name, int& destructionCount)
            : Actor(std::move(name)), m_DestructionCount(destructionCount)
        {
        }

        ~CountingCandidate() noexcept override
        {
            ++m_DestructionCount;
        }

      private:
        int& m_DestructionCount;
    };

    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor<CountingCandidate>("Candidate", destructionCount).IsValid());
    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(std::move(preparation.GetValue()));

    const auto entry = TestAccess::CaptureWorldInternalFingerprint(destination);
    TestAccess::SetDestinationReplacementInProgress(destination, true);
    const Ant::Scene::WorldReplacementResult receipt =
        destination.CommitPreparedReplacement(std::move(prepared));
    TestAccess::SetDestinationReplacementInProgress(destination, false);

    CHECK(receipt.m_Status == Status::DestinationBusy);
    CHECK_FALSE(receipt.m_bPublished);
    CHECK(receipt.m_ErrorMessage == "prepared World replacement destination is busy");
    CHECK(receipt.m_PublishedMutationRevision == 0);
    CHECK_FALSE(receipt.m_bAuthoredMutationDuringActivation);
    CHECK_FALSE(prepared.IsPrepared());
    CHECK(destructionCount == 1);
    CHECK(TestAccess::CaptureWorldInternalFingerprint(destination) == entry);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
}

TEST_CASE("Prepared replacement preflight stays busy across constructor factory destruction and "
          "lifecycle operations",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    SECTION("Actor constructor")
    {
        Ant::Scene::World destination;
        PreparedOptional prepared;
        CandidateMutationProbe discardProbe{.m_Destination = &destination};
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor<CandidateMutationActor>("Candidate", discardProbe).IsValid());
        EmplacePrepared(prepared, destination, std::move(staging));

        PreflightAttempt attempt{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        const std::uint64_t revisionBefore = destination.GetMutationRevision();
        const std::size_t countBefore = destination.GetActorCount();

        const Ant::Scene::ActorHandle outer =
            destination.SpawnActor<ConstructorPreflightActor>("Outer constructor", attempt);

        REQUIRE(outer.IsValid());
        CHECK(attempt.m_AttemptCount == 1);
        CHECK(attempt.m_ObservedOperationDepth > 0);
        CHECK(attempt.m_ObservedActorCount == countBefore);
        CHECK(attempt.m_ObservedRevision == revisionBefore);
        CHECK(attempt.m_Status == Status::DestinationBusy);
        CHECK_FALSE(attempt.m_bUnexpectedPermit);
        CHECK(discardProbe.m_DestructionCount == 1);
        CHECK_FALSE(discardProbe.m_bMutationAccepted);
        CHECK_FALSE(discardProbe.m_bSawActivePermit);
        CHECK(destination.GetActorCount() == countBefore + 1);
        CHECK(destination.GetMutationRevision() == revisionBefore + 1);
        CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
        CHECK(destination.SpawnActor("Mutation restored").IsValid());
    }

    SECTION("pending-destroy Actor destructor")
    {
        Ant::Scene::World destination;
        PreparedOptional prepared;
        PreflightAttempt attempt{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        const Ant::Scene::ActorHandle doomed =
            destination.SpawnActor<DestructorPreflightActor>("Pending destroy", attempt);
        REQUIRE(doomed.IsValid());
        const std::uint64_t revisionBeforeDestroy = destination.GetMutationRevision();
        REQUIRE(destination.DestroyActor(doomed));
        const std::uint64_t revisionAfterDestroy = destination.GetMutationRevision();
        REQUIRE(revisionAfterDestroy == revisionBeforeDestroy + 1);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        EmplacePrepared(prepared, destination, std::move(staging));

        destination.ProcessPendingDestroy();

        CHECK(attempt.m_AttemptCount == 1);
        CHECK(attempt.m_ObservedOperationDepth > 0);
        CHECK(attempt.m_ObservedActorCount == 1);
        CHECK(attempt.m_ObservedRevision == revisionAfterDestroy);
        CHECK(attempt.m_Status == Status::DestinationBusy);
        CHECK_FALSE(attempt.m_bUnexpectedPermit);
        CHECK(destination.GetActorCount() == 0);
        CHECK(destination.GetMutationRevision() == revisionAfterDestroy);
        CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
        CHECK(destination.SpawnActor("Mutation restored").IsValid());
    }

    SECTION("ActorTypeCatalog factory")
    {
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        REQUIRE(registry.RegisterType(MakeFactoryPreflightType()).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);

        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(catalog
                    .RegisterType<FactoryPreflightActor>("PreparedReplacementGateFactoryActor",
                                                         &MakeFactoryPreflightActor)
                    .m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        Ant::Scene::World destination;
        destination.SetTypeRegistry(&registry);
        REQUIRE(destination.SetActorTypeCatalog(&catalog));
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&registry);
        REQUIRE(staging.SetActorTypeCatalog(&catalog));
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        PreparedOptional prepared;
        EmplacePrepared(prepared, destination, std::move(staging));

        PreflightAttempt attempt{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        const std::uint64_t revisionBefore = destination.GetMutationRevision();
        const std::size_t countBefore = destination.GetActorCount();
        g_FactoryPreflightAttempt = &attempt;
        const Ant::Scene::ActorHandle spawned =
            destination.SpawnActorByType("PreparedReplacementGateFactoryActor", "Factory outer");
        g_FactoryPreflightAttempt = nullptr;

        REQUIRE(spawned.IsValid());
        CHECK(attempt.m_AttemptCount == 1);
        CHECK(attempt.m_ObservedOperationDepth > 0);
        CHECK(attempt.m_ObservedActorCount == countBefore);
        CHECK(attempt.m_ObservedRevision == revisionBefore);
        CHECK(attempt.m_Status == Status::DestinationBusy);
        CHECK_FALSE(attempt.m_bUnexpectedPermit);
        CHECK(destination.GetActorCount() == countBefore + 1);
        CHECK(destination.GetMutationRevision() == revisionBefore + 1);
        CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
        CHECK(destination.SpawnActor("Mutation restored").IsValid());
    }

    SECTION("lifecycle callback")
    {
        Ant::Scene::World destination;
        PreparedOptional prepared;
        PreflightAttempt attempt{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        Ant::Scene::Actor* owner =
            destination.ResolveActor(destination.SpawnActor("Lifecycle owner"));
        REQUIRE(owner != nullptr);
        owner->AddComponent<BeginPlayPreflightComponent>(attempt);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        EmplacePrepared(prepared, destination, std::move(staging));
        const std::uint64_t revisionBefore = destination.GetMutationRevision();

        destination.BeginPlay();

        CHECK(attempt.m_AttemptCount == 1);
        CHECK(attempt.m_ObservedOperationDepth > 0);
        CHECK(attempt.m_ObservedActorCount == 1);
        CHECK(attempt.m_ObservedRevision == revisionBefore);
        CHECK(attempt.m_Status == Status::DestinationBusy);
        CHECK_FALSE(attempt.m_bUnexpectedPermit);
        CHECK(destination.GetMutationRevision() == revisionBefore);
        CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
        CHECK(destination.SpawnActor("Mutation restored").IsValid());
        destination.EndPlay();
    }
}

TEST_CASE("Stale replacement discard suppresses candidate destructor reentry",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    Ant::Scene::World destination;
    REQUIRE(destination.SpawnActor("Existing").IsValid());
    CandidateMutationProbe probe{.m_Destination = &destination};
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor<CandidateMutationActor>("Candidate", probe).IsValid());
    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(std::move(preparation.GetValue()));

    REQUIRE(destination.SpawnActor("Stale mutation").IsValid());
    const auto entry = TestAccess::CaptureWorldInternalFingerprint(destination);
    const std::uint64_t revision = destination.GetMutationRevision();

    auto preflight = destination.PreflightPreparedReplacement(std::move(prepared));

    REQUIRE_FALSE(preflight.HasValue());
    CHECK(preflight.GetError() == Status::StaleDestination);
    CHECK_FALSE(prepared.IsPrepared());
    CHECK(probe.m_DestructionCount == 1);
    CHECK_FALSE(probe.m_bMutationAccepted);
    CHECK_FALSE(probe.m_bSawActivePermit);
    CHECK(TestAccess::CaptureWorldInternalFingerprint(destination) == entry);
    CHECK(destination.GetMutationRevision() == revision);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
    CHECK(destination.SpawnActor("Mutation restored").IsValid());
}

TEST_CASE("Armed replacement permit blocks the complete authoring table until Abort returns",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    using PrepareError = Ant::Scene::WorldReplacementPrepareError;
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World destination;
    destination.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle ownerHandle = destination.SpawnActor("Existing owner");
    Ant::Scene::Actor* owner = destination.ResolveActor(ownerHandle);
    REQUIRE(owner != nullptr);
    auto& root = owner->AddComponent<Ant::Scene::SceneComponent>();
    auto& child = owner->AddComponent<Ant::Scene::SceneComponent>();
    child.AttachTo(root);
    auto& removable = owner->AddComponent<Ant::Scene::ActorComponent>();
    const Ant::Scene::ComponentHandle removableHandle = removable.GetHandle();
    auto& retired = owner->AddComponent<Ant::Scene::ActorComponent>();
    const Ant::Scene::SceneObjectId reservationId = retired.GetSceneObjectId();
    const Ant::Scene::ComponentHandle retiredHandle = retired.GetHandle();
    REQUIRE(destination.ReserveSceneObjectId(reservationId));
    REQUIRE(owner->RemoveComponent(retiredHandle));
    REQUIRE(destination.IsSceneObjectIdReserved(reservationId));

    CandidateMutationProbe candidateProbe{.m_Destination = &destination};
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    staging.SetTypeRegistry(&registry);
    REQUIRE(staging.SpawnActor<CandidateMutationActor>("Candidate", candidateProbe).IsValid());
    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    auto preflight = destination.PreflightPreparedReplacement(std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(std::move(preflight.GetValue()));
    REQUIRE(permit.IsArmed());

    const std::uint64_t revision = destination.GetMutationRevision();
    const auto armed = TestAccess::CaptureWorldInternalFingerprint(destination);
    REQUIRE(armed.m_ActiveReplacementPermitId != 0);

    CHECK_THROWS_AS(destination.SpawnActor("Blocked spawn"), std::logic_error);
    CHECK_FALSE(destination.DestroyActor(ownerHandle));

    CHECK_THROWS_AS(owner->AddComponent<Ant::Scene::ActorComponent>(), std::logic_error);
    CHECK_THROWS_AS(owner->RemoveComponent(removableHandle), std::logic_error);
    CHECK_THROWS_AS(
        owner->RestoreComponent(Ant::MakeUnique<Ant::Scene::ActorComponent>(), reservationId),
        std::logic_error);
    CHECK(destination.IsSceneObjectIdReserved(reservationId));

    CHECK(destination.ResolveActor(ownerHandle) == nullptr);
    CHECK(destination.ResolveComponent(ownerHandle, root.GetHandle()) == nullptr);
    CHECK(owner->ResolveComponent(root.GetHandle()) == nullptr);
    CHECK(static_cast<const Ant::Scene::World&>(destination).ResolveActor(ownerHandle) == owner);
    CHECK(static_cast<const Ant::Scene::World&>(destination)
              .ResolveComponent(ownerHandle, root.GetHandle()) == &root);
    CHECK(static_cast<const Ant::Scene::Actor&>(*owner).ResolveComponent(root.GetHandle()) ==
          &root);

    CHECK_THROWS_AS(owner->SetRootComponent(&root), std::logic_error);
    CHECK_THROWS_AS(child.AttachTo(root), std::logic_error);
    child.DetachFromParent();
    CHECK(child.GetAttachParent() == &root);
    REQUIRE(root.GetAttachChildCount() == 1);
    CHECK(root.GetAttachChild(0) == &child);

    CHECK_FALSE(destination.ReleaseSceneObjectIdReservation(reservationId));
    CHECK(destination.IsSceneObjectIdReserved(reservationId));
    destination.SetTypeRegistry(nullptr);
    CHECK(destination.GetTypeRegistry() == &registry);
    CHECK_FALSE(destination.SetActorTypeCatalog(nullptr));
    destination.BeginPlay();
    destination.Tick(1.0 / 60.0);
    destination.EndPlay();
    destination.ProcessPendingDestroy();
    destination.EndFrame();

    Ant::Scene::World blockedStaging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(blockedStaging.SpawnActor("Blocked prepared candidate").IsValid());
    auto blockedPreparation = destination.PrepareReplacement(std::move(blockedStaging));
    REQUIRE_FALSE(blockedPreparation.HasValue());
    CHECK(blockedPreparation.GetError() == PrepareError::DestinationReplacementInProgress);
    CHECK(blockedStaging.GetActorCount() == 1);

    Ant::Scene::World compatibilityStaging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(compatibilityStaging.SpawnActor("Blocked compatibility candidate").IsValid());
    const Ant::Scene::WorldReplacementResult compatibility =
        destination.ReplaceContents(std::move(compatibilityStaging));
    CHECK(compatibility.m_Status == Status::InvalidOrConsumedToken);
    CHECK_FALSE(compatibility.m_bPublished);
    CHECK(compatibility.m_ErrorMessage ==
          "cannot replace a World while another replacement is in progress");
    CHECK(compatibilityStaging.GetActorCount() == 1);

    CHECK(destination.GetMutationRevision() == revision);
    CHECK(TestAccess::CaptureWorldInternalFingerprint(destination) == armed);
    CHECK(candidateProbe.m_DestructionCount == 0);
    CHECK(permit.IsArmed());

    permit.Abort();

    CHECK_FALSE(permit.IsArmed());
    CHECK(candidateProbe.m_DestructionCount == 1);
    CHECK_FALSE(candidateProbe.m_bMutationAccepted);
    CHECK(candidateProbe.m_bSawActivePermit);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
    CHECK(destination.GetMutationRevision() == revision);

    permit.Abort();
    CHECK(candidateProbe.m_DestructionCount == 1);
    CHECK(destination.SpawnActor("Mutation after Abort").IsValid());
}

TEST_CASE("Replacement permit scope destruction keeps its gate armed through candidate destruction",
          "[Scene][Authoring][PreparedReplacement][GateAcceptance]")
{
    Ant::Scene::World destination;
    CandidateMutationProbe probe{.m_Destination = &destination};
    const std::uint64_t revision = destination.GetMutationRevision();

    {
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor<CandidateMutationActor>("Candidate", probe).IsValid());
        auto preparation = destination.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        auto preflight =
            destination.PreflightPreparedReplacement(std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(std::move(preflight.GetValue()));
        REQUIRE(permit.IsArmed());
        CHECK(TestAccess::GetActiveReplacementPermitId(destination) != 0);
        CHECK(probe.m_DestructionCount == 0);
    }

    CHECK(probe.m_DestructionCount == 1);
    CHECK_FALSE(probe.m_bMutationAccepted);
    CHECK(probe.m_bSawActivePermit);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
    CHECK(destination.GetMutationRevision() == revision);
    CHECK(destination.SpawnActor("Mutation after permit destructor").IsValid());
}
