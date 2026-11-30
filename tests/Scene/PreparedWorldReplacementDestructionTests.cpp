#include "Actor.h"
#include "PreparedWorldReplacement.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    using PreparedOptional =
        std::optional<Ant::Scene::PreparedWorldReplacement>;
    using TestAccess =
        Ant::Scene::PreparedWorldReplacementTestAccess;
    using Status = Ant::Scene::WorldReplacementCommitStatus;

    struct CountingCandidateState final
    {
        int m_DestructionCount = 0;
        Ant::Scene::World* m_ObservedOwner = nullptr;
        bool m_bDestructorCompleted = false;
    };

    class CountingCandidateActor final : public Ant::Scene::Actor
    {
    public:
        CountingCandidateActor(
            std::string name,
            CountingCandidateState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~CountingCandidateActor() noexcept override
        {
            ++m_State.m_DestructionCount;
            m_State.m_ObservedOwner = GetWorld();
            m_State.m_bDestructorCompleted = true;
        }

    private:
        CountingCandidateState& m_State;
    };

    struct DestructionPreflightState final
    {
        Ant::Scene::World* m_Destination = nullptr;
        PreparedOptional m_Prepared;
        Status m_Status = Status::Published;
        std::size_t m_ObservedOperationDepth = 0;
        std::uint64_t m_ActivePermitBefore = 0;
        std::uint64_t m_ActivePermitAfter = 0;
        int m_AttemptCount = 0;
        bool m_bUnexpectedPermit = false;
        bool m_bCallbackCompleted = false;

        void PreflightFromDestructor() noexcept
        {
            ++m_AttemptCount;
            if (m_Destination == nullptr || !m_Prepared.has_value())
            {
                return;
            }

            m_ObservedOperationDepth =
                TestAccess::GetPublicOperationDepth(*m_Destination);
            m_ActivePermitBefore =
                TestAccess::GetActiveReplacementPermitId(*m_Destination);

            auto preflight = m_Destination->PreflightPreparedReplacement(
                std::move(m_Prepared.value()));
            if (preflight.HasValue())
            {
                m_bUnexpectedPermit = true;
                Ant::Scene::WorldReplacementCommitPermit permit(
                    std::move(preflight.GetValue()));
                permit.Abort();
            }
            else
            {
                m_Status = preflight.GetError();
            }

            m_ActivePermitAfter =
                TestAccess::GetActiveReplacementPermitId(*m_Destination);
            m_bCallbackCompleted = true;
        }
    };

    class DestinationDestructionActor final : public Ant::Scene::Actor
    {
    public:
        DestinationDestructionActor(
            std::string name,
            DestructionPreflightState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~DestinationDestructionActor() noexcept override
        {
            m_State.PreflightFromDestructor();
        }

    private:
        DestructionPreflightState& m_State;
    };

    struct EmbeddedWorldLifetimeState final
    {
        int m_CandidateDestructionCount = 0;
        int m_EmbeddedSentinelDestructionCount = 0;
        bool m_bCandidateDestructorEntered = false;
        bool m_bEmbeddedDestroyedAfterCandidateBody = false;
    };

    class EmbeddedWorldSentinelActor final : public Ant::Scene::Actor
    {
    public:
        EmbeddedWorldSentinelActor(
            std::string name,
            EmbeddedWorldLifetimeState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~EmbeddedWorldSentinelActor() noexcept override
        {
            ++m_State.m_EmbeddedSentinelDestructionCount;
            m_State.m_bEmbeddedDestroyedAfterCandidateBody =
                m_State.m_bCandidateDestructorEntered;
        }

    private:
        EmbeddedWorldLifetimeState& m_State;
    };

    class EmbeddedWorldCandidateActor final : public Ant::Scene::Actor
    {
    public:
        EmbeddedWorldCandidateActor(
            std::string name,
            EmbeddedWorldLifetimeState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~EmbeddedWorldCandidateActor() noexcept override
        {
            ++m_State.m_CandidateDestructionCount;
            m_State.m_bCandidateDestructorEntered = true;
        }

        [[nodiscard]] Ant::Scene::World& GetEmbeddedWorld() noexcept
        {
            return m_EmbeddedWorld;
        }

    private:
        EmbeddedWorldLifetimeState& m_State;
        Ant::Scene::World m_EmbeddedWorld;
    };
}

TEST_CASE(
    "Destination World destruction keeps prepared replacement preflight busy through Actor teardown",
    "[Scene][Authoring][PreparedReplacement][Destruction]")
{
    CountingCandidateState candidateState;
    DestructionPreflightState preflightState;
    auto destination = std::make_unique<Ant::Scene::World>();
    preflightState.m_Destination = destination.get();

    REQUIRE(destination->SpawnActor<DestinationDestructionActor>(
        "Destination teardown callback",
        preflightState).IsValid());

    Ant::Scene::World staging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor<CountingCandidateActor>(
        "Prepared candidate",
        candidateState).IsValid());
    auto preparation = destination->PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    preflightState.m_Prepared.emplace(
        std::move(preparation.GetValue()));
    REQUIRE(preflightState.m_Prepared->IsPrepared());
    CHECK(candidateState.m_DestructionCount == 0);
    CHECK(TestAccess::GetActiveReplacementPermitId(*destination) == 0);

    destination.reset();

    CHECK(preflightState.m_AttemptCount == 1);
    CHECK(preflightState.m_ObservedOperationDepth > 0);
    CHECK(preflightState.m_ActivePermitBefore == 0);
    CHECK(preflightState.m_Status == Status::DestinationBusy);
    CHECK_FALSE(preflightState.m_bUnexpectedPermit);
    CHECK(preflightState.m_ActivePermitAfter == 0);
    CHECK(preflightState.m_bCallbackCompleted);
    REQUIRE(preflightState.m_Prepared.has_value());
    CHECK_FALSE(preflightState.m_Prepared->IsPrepared());
    CHECK(candidateState.m_DestructionCount == 1);
    CHECK(candidateState.m_bDestructorCompleted);
    CHECK(candidateState.m_ObservedOwner == nullptr);
}

TEST_CASE(
    "Token-owned private World can reject its own prepared token without use-after-free",
    "[Scene][Authoring][PreparedReplacement][Destruction]")
{
    CountingCandidateState candidateState;
    Ant::Scene::World destination;
    Ant::Scene::World staging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    Ant::Scene::Actor* const candidate = staging.ResolveActor(
        staging.SpawnActor<CountingCandidateActor>(
            "Private owner candidate",
            candidateState));
    REQUIRE(candidate != nullptr);

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(
        std::move(preparation.GetValue()));
    REQUIRE(prepared.IsPrepared());
    REQUIRE(candidate->GetWorld() != nullptr);
    REQUIRE(candidate->GetWorld() != &destination);
    Ant::Scene::World* const privateOwner = candidate->GetWorld();
    const auto destinationEntry =
        TestAccess::CaptureWorldInternalFingerprint(destination);

    auto preflight = privateOwner->PreflightPreparedReplacement(
        std::move(prepared));

    REQUIRE_FALSE(preflight.HasValue());
    CHECK(preflight.GetError() == Status::WrongDestination);
    CHECK_FALSE(prepared.IsPrepared());
    CHECK(candidateState.m_DestructionCount == 1);
    CHECK(candidateState.m_bDestructorCompleted);
    CHECK(candidateState.m_ObservedOwner == nullptr);
    CHECK(TestAccess::CaptureWorldInternalFingerprint(destination)
        == destinationEntry);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
    CHECK(destination.SpawnActor("Destination remains usable").IsValid());
}

TEST_CASE(
    "Candidate embedded World can reject its owning prepared token without use-after-free",
    "[Scene][Authoring][PreparedReplacement][Destruction]")
{
    EmbeddedWorldLifetimeState lifetime;
    Ant::Scene::World destination;
    Ant::Scene::World staging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    Ant::Scene::Actor* const untypedCandidate = staging.ResolveActor(
        staging.SpawnActor<EmbeddedWorldCandidateActor>(
            "Candidate with embedded World",
            lifetime));
    auto* const candidate =
        dynamic_cast<EmbeddedWorldCandidateActor*>(untypedCandidate);
    REQUIRE(candidate != nullptr);
    REQUIRE(candidate->GetEmbeddedWorld()
        .SpawnActor<EmbeddedWorldSentinelActor>(
            "Embedded destruction sentinel",
            lifetime)
        .IsValid());

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(
        std::move(preparation.GetValue()));
    REQUIRE(prepared.IsPrepared());
    REQUIRE(candidate->GetWorld() != nullptr);
    REQUIRE(candidate->GetWorld() != &destination);
    Ant::Scene::World* const embeddedCallReceiver =
        &candidate->GetEmbeddedWorld();
    const auto destinationEntry =
        TestAccess::CaptureWorldInternalFingerprint(destination);

    auto preflight =
        embeddedCallReceiver->PreflightPreparedReplacement(
            std::move(prepared));

    REQUIRE_FALSE(preflight.HasValue());
    CHECK(preflight.GetError() == Status::WrongDestination);
    CHECK_FALSE(prepared.IsPrepared());
    CHECK(lifetime.m_CandidateDestructionCount == 1);
    CHECK(lifetime.m_EmbeddedSentinelDestructionCount == 1);
    CHECK(lifetime.m_bCandidateDestructorEntered);
    CHECK(lifetime.m_bEmbeddedDestroyedAfterCandidateBody);
    CHECK(TestAccess::CaptureWorldInternalFingerprint(destination)
        == destinationEntry);
    CHECK(TestAccess::GetActiveReplacementPermitId(destination) == 0);
    CHECK(destination.SpawnActor(
        "Destination remains usable after embedded teardown").IsValid());
}

TEST_CASE(
    "World replacement result preserves string and vector compatibility projections",
    "[Scene][Authoring][PreparedReplacement][Compatibility]")
{
    using Remap = Ant::Scene::WorldActorHandleRemap;
    using RemapStorage = std::vector<Remap>;

    static_assert(std::is_convertible_v<
        Ant::Scene::WorldActorHandleRemapCollection&,
        RemapStorage&>);
    static_assert(std::is_convertible_v<
        const Ant::Scene::WorldActorHandleRemapCollection&,
        const RemapStorage&>);
    static_assert(std::is_convertible_v<
        const Ant::Scene::WorldReplacementErrorMessage&,
        const std::string&>);
    static_assert(std::is_convertible_v<
        Ant::Scene::WorldReplacementErrorMessage&&,
        std::string>);

    SECTION("prebuilt error projects the common std::string surface")
    {
        constexpr std::string_view expected =
            "prepared World replacement belongs to a different destination";
        Ant::Scene::World boundDestination;
        Ant::Scene::World callReceiver;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = boundDestination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());

        const Ant::Scene::WorldReplacementResult result =
            callReceiver.CommitPreparedReplacement(
                std::move(preparation.GetValue()));

        REQUIRE(result.m_Status == Status::WrongDestination);
        REQUIRE_FALSE(result.m_bPublished);
        CHECK(result.m_ErrorMessage.size() == expected.size());
        CHECK(result.m_ErrorMessage.length() == expected.length());
        CHECK(std::string_view(result.m_ErrorMessage.c_str()) == expected);
        CHECK(std::string_view(
            result.m_ErrorMessage.data(),
            result.m_ErrorMessage.size()) == expected);
        CHECK(result.m_ErrorMessage.find("different")
            == expected.find("different"));
        CHECK(result.m_ErrorMessage.find('W') == expected.find('W'));
        CHECK(result.m_ErrorMessage.find("absent")
            == Ant::Scene::WorldReplacementErrorMessage::npos);
        REQUIRE_FALSE(result.m_ErrorMessage.empty());
        CHECK(result.m_ErrorMessage[0] == expected[0]);
        CHECK(result.m_ErrorMessage[result.m_ErrorMessage.size() - 1]
            == expected.back());

        const std::string& legacyLvalue = result.m_ErrorMessage;
        CHECK(legacyLvalue == expected);

        std::string legacyRvalue = static_cast<std::string>(
            std::move(result.m_ErrorMessage));
        CHECK(legacyRvalue == expected);
    }

    SECTION("handle remaps project a mutable std::vector and common container API")
    {
        Ant::Scene::WorldReplacementResult result;
        auto& remaps = result.m_HandleRemaps;
        const Remap first{
            .m_StagingHandle = Ant::Scene::ActorHandle(0, 1),
            .m_PublishedHandle = Ant::Scene::ActorHandle(2, 3),
        };
        const Remap second{
            .m_StagingHandle = Ant::Scene::ActorHandle(4, 5),
            .m_PublishedHandle = Ant::Scene::ActorHandle(6, 7),
        };

        REQUIRE(remaps.empty());
        remaps.reserve(2);
        CHECK(remaps.capacity() >= 2);
        remaps.push_back(first);
        REQUIRE(remaps.size() == 1);
        CHECK(remaps.data() == &remaps.front());
        CHECK(remaps.front().m_StagingHandle
            == first.m_StagingHandle);
        CHECK(remaps.back().m_PublishedHandle
            == first.m_PublishedHandle);
        CHECK(remaps.at(0).m_StagingHandle
            == first.m_StagingHandle);
        CHECK(remaps[0].m_PublishedHandle
            == first.m_PublishedHandle);
        CHECK(remaps.begin() + 1 == remaps.end());

        RemapStorage& legacyMutable = remaps;
        REQUIRE(legacyMutable.data() == remaps.data());
        legacyMutable.push_back(second);
        legacyMutable[0].m_PublishedHandle = second.m_PublishedHandle;

        REQUIRE(remaps.size() == 2);
        CHECK(remaps.front().m_PublishedHandle
            == second.m_PublishedHandle);
        CHECK(remaps.back().m_StagingHandle
            == second.m_StagingHandle);

        const auto& constRemaps = result.m_HandleRemaps;
        const RemapStorage& legacyConst = constRemaps;
        CHECK(legacyConst.data() == constRemaps.data());
        CHECK(constRemaps.cbegin() + 2 == constRemaps.cend());
        CHECK(constRemaps.at(1).m_PublishedHandle
            == second.m_PublishedHandle);

        remaps.clear();
        CHECK(remaps.empty());
        CHECK(legacyMutable.empty());
    }
}
