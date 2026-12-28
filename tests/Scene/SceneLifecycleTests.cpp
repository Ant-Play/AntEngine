#include "Actor.h"
#include "ActorComponent.h"
#include "ActorHandle.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "Misc/Assert.h"
#include "SceneComponent.h"
#include "SceneLifecycle.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

static_assert(!std::is_constructible_v<Ant::Scene::Level, Ant::Scene::World&>);
static_assert(std::is_base_of_v<Ant::Scene::ActorComponent, Ant::Scene::SceneComponent>);
static_assert(std::is_base_of_v<Ant::Scene::SceneComponent, Ant::Scene::CameraComponent>);
static_assert(std::is_base_of_v<Ant::Scene::SceneComponent, Ant::Scene::DirectionalLightComponent>);
static_assert(std::is_base_of_v<Ant::Scene::SceneComponent, Ant::Scene::StaticMeshComponent>);
static_assert(std::invocable<decltype([](const Ant::Scene::Actor&) {}), const Ant::Scene::Actor&>);
static_assert(!std::invocable<decltype([](Ant::Scene::Actor&) {}), const Ant::Scene::Actor&>);
static_assert(std::invocable<decltype([](const Ant::Scene::ActorComponent&) {}), const Ant::Scene::ActorComponent&>);
static_assert(!std::invocable<decltype([](Ant::Scene::ActorComponent&) {}), const Ant::Scene::ActorComponent&>);

namespace
{
    struct LifecycleCounts
    {
        int m_ActorBeginPlayCount = 0;
        int m_ActorEndPlayCount = 0;
        int m_ComponentRegisterCount = 0;
        int m_ComponentUnregisterCount = 0;
        int m_ComponentBeginPlayCount = 0;
        int m_ComponentEndPlayCount = 0;
        int m_ComponentRegisterWithWorldCount = 0;
        const Ant::Scene::World* m_LastRegisterWorld = nullptr;
        const Ant::Scene::World* m_LastUnregisterWorld = nullptr;
    };

    struct SceneUnregisterObservations
    {
        int m_RootSawOwnerRootCount = 0;
        int m_ChildSawParentOwnerCount = 0;
        int m_ChildSawOwnerRootCount = 0;
    };

    struct ResourceLeaseState
    {
        std::vector<std::string> m_Events;
        int m_Owners = 0;
        int m_PeakOwners = 0;
    };

    class ResourceOwningComponent final : public Ant::Scene::ActorComponent
    {
    public:
        ResourceOwningComponent(ResourceLeaseState& state, std::string prefix)
            : m_State(state)
            , m_Prefix(std::move(prefix))
        {
        }

        ~ResourceOwningComponent() override
        {
            m_State.m_Events.push_back(m_Prefix + " Destroy");
        }

    protected:
        void OnRegister() override
        {
            ++m_State.m_Owners;
            m_State.m_PeakOwners = std::max(m_State.m_PeakOwners, m_State.m_Owners);
            m_State.m_Events.push_back(m_Prefix + " Register");
        }

        void OnUnregister() override
        {
            m_State.m_Events.push_back(m_Prefix + " Unregister");
            --m_State.m_Owners;
        }

        void OnOwnerBeginPlay() override
        {
            m_State.m_Events.push_back(m_Prefix + " BeginPlay");
        }

        void OnOwnerEndPlay() override
        {
            m_State.m_Events.push_back(m_Prefix + " EndPlay");
        }

    private:
        ResourceLeaseState& m_State;
        std::string m_Prefix;
    };

    enum class LifecycleSlotGrowthStage
    {
        Register,
        Unregister,
    };

    class SlotGrowingLifecycleComponent final : public Ant::Scene::ActorComponent
    {
    public:
        SlotGrowingLifecycleComponent(
            LifecycleSlotGrowthStage stage,
            int& callbackCount,
            int& spawnedActorCount)
            : m_Stage(stage)
            , m_CallbackCount(callbackCount)
            , m_SpawnedActorCount(spawnedActorCount)
        {
        }

    protected:
        void OnRegister() override
        {
            if (m_Stage == LifecycleSlotGrowthStage::Register)
            {
                GrowWorld();
            }
        }

        void OnUnregister() override
        {
            if (m_Stage == LifecycleSlotGrowthStage::Unregister)
            {
                GrowWorld();
            }
        }

    private:
        void GrowWorld()
        {
            ++m_CallbackCount;
            Ant::Scene::Actor* owner = GetOwner();
            Ant::Scene::World* world = owner != nullptr ? owner->GetWorld() : nullptr;
            if (world == nullptr)
            {
                return;
            }

            for (int index = 0; index < 64; ++index)
            {
                if (world->SpawnActor("SpawnedDuringLifecycle").IsValid())
                {
                    ++m_SpawnedActorCount;
                }
            }
        }

        LifecycleSlotGrowthStage m_Stage;
        int& m_CallbackCount;
        int& m_SpawnedActorCount;
    };

    class ConstructorResourceActor final : public Ant::Scene::Actor
    {
    public:
        ConstructorResourceActor(
            std::string name,
            ResourceLeaseState& state,
            std::string prefix)
            : Actor(std::move(name))
        {
            AddComponent<ResourceOwningComponent>(state, std::move(prefix));
        }
    };

    class SpawningResourceOnUnregisterComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit SpawningResourceOnUnregisterComponent(ResourceLeaseState& state)
            : m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            GetOwner()->GetWorld()->SpawnActor<ConstructorResourceActor>(
                "SpawnedDuringRetirement",
                m_State,
                "retired");
        }

    private:
        ResourceLeaseState& m_State;
    };

    struct SourceMutationDuringRetirementState
    {
        int m_SpawnConstructionCount = 0;
        bool m_bSpawnRejected = false;
        bool m_bSpawnWrongException = false;
        bool m_bDestroyAccepted = true;
        bool m_bSourceResolveEmpty = false;
        std::string m_SpawnError;
    };

    class ConstructionCountingActor final : public Ant::Scene::Actor
    {
    public:
        ConstructionCountingActor(std::string name, int& constructionCount)
            : Actor(std::move(name))
        {
            ++constructionCount;
        }
    };

    class ConstructionCountingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit ConstructionCountingComponent(int& constructionCount)
        {
            ++constructionCount;
        }
    };

    class SourceMutationDuringRetirementComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        SourceMutationDuringRetirementComponent(
            Ant::Scene::World& source,
            Ant::Scene::ActorHandle sourceHandle,
            SourceMutationDuringRetirementState& state)
            : m_Source(source)
            , m_SourceHandle(sourceHandle)
            , m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            try
            {
                m_Source.SpawnActor<ConstructionCountingActor>(
                    "RejectedSourceSpawn",
                    m_State.m_SpawnConstructionCount);
            }
            catch (const std::logic_error& error)
            {
                m_State.m_bSpawnRejected = true;
                m_State.m_SpawnError = error.what();
            }
            catch (...)
            {
                m_State.m_bSpawnWrongException = true;
            }

            m_State.m_bDestroyAccepted = m_Source.DestroyActor(m_SourceHandle);
            m_Source.ProcessPendingDestroy();
            const Ant::Scene::World& constSource = m_Source;
            m_State.m_bSourceResolveEmpty =
                constSource.ResolveActor(m_SourceHandle) == nullptr;
        }

    private:
        Ant::Scene::World& m_Source;
        Ant::Scene::ActorHandle m_SourceHandle;
        SourceMutationDuringRetirementState& m_State;
    };

    struct SourceConsumptionDuringRetirementState
    {
        bool m_bNestedPublished = true;
        bool m_bSourceResolveEmpty = false;
        std::string m_ErrorMessage;
    };

    class SourceConsumptionDuringRetirementComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        SourceConsumptionDuringRetirementComponent(
            Ant::Scene::World& source,
            Ant::Scene::World& thirdWorld,
            Ant::Scene::ActorHandle sourceHandle,
            SourceConsumptionDuringRetirementState& state)
            : m_Source(source)
            , m_ThirdWorld(thirdWorld)
            , m_SourceHandle(sourceHandle)
            , m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            Ant::Scene::WorldReplacementResult result =
                m_ThirdWorld.ReplaceContents(std::move(m_Source));
            m_State.m_bNestedPublished = result.m_bPublished;
            m_State.m_ErrorMessage = std::move(result.m_ErrorMessage);
            const Ant::Scene::World& constSource = m_Source;
            m_State.m_bSourceResolveEmpty =
                constSource.ResolveActor(m_SourceHandle) == nullptr;
        }

    private:
        Ant::Scene::World& m_Source;
        Ant::Scene::World& m_ThirdWorld;
        Ant::Scene::ActorHandle m_SourceHandle;
        SourceConsumptionDuringRetirementState& m_State;
    };

    struct SourceStructureMutationDuringRetirementState
    {
        int m_TypedConstructionCount = 0;
        int m_TypeErasedConstructionCount = 0;
        bool m_bMutableResolveBlocked = false;
        bool m_bConstResolveEmpty = false;
        bool m_bTypedAddRejected = false;
        bool m_bTypedAddWrongException = false;
        bool m_bTypeErasedAddRejected = false;
        bool m_bTypeErasedAddWrongException = false;
        std::string m_TypedAddError;
        std::string m_TypeErasedAddError;
    };

    class SourceStructureMutationDuringRetirementComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        SourceStructureMutationDuringRetirementComponent(
            Ant::Scene::World& source,
            Ant::Scene::Actor& sourceActor,
            Ant::Scene::ActorHandle sourceHandle,
            SourceStructureMutationDuringRetirementState& state)
            : m_Source(source)
            , m_SourceActor(sourceActor)
            , m_SourceHandle(sourceHandle)
            , m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            m_State.m_bMutableResolveBlocked =
                m_Source.ResolveActor(m_SourceHandle) == nullptr;
            const Ant::Scene::World& constSource = m_Source;
            m_State.m_bConstResolveEmpty =
                constSource.ResolveActor(m_SourceHandle) == nullptr;

            try
            {
                m_SourceActor.AddComponent<ConstructionCountingComponent>(
                    m_State.m_TypedConstructionCount);
            }
            catch (const std::logic_error& error)
            {
                m_State.m_bTypedAddRejected = true;
                m_State.m_TypedAddError = error.what();
            }
            catch (...)
            {
                m_State.m_bTypedAddWrongException = true;
            }

            try
            {
                m_SourceActor.AddComponent(
                    Ant::MakeUnique<ConstructionCountingComponent>(
                        m_State.m_TypeErasedConstructionCount));
            }
            catch (const std::logic_error& error)
            {
                m_State.m_bTypeErasedAddRejected = true;
                m_State.m_TypeErasedAddError = error.what();
            }
            catch (...)
            {
                m_State.m_bTypeErasedAddWrongException = true;
            }
        }

    private:
        Ant::Scene::World& m_Source;
        Ant::Scene::Actor& m_SourceActor;
        Ant::Scene::ActorHandle m_SourceHandle;
        SourceStructureMutationDuringRetirementState& m_State;
    };

    class SpawnHandleCapturingUnregisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit SpawnHandleCapturingUnregisterComponent(
            Ant::Scene::ActorHandle& spawnedHandle)
            : m_SpawnedHandle(spawnedHandle)
        {
        }

    protected:
        void OnUnregister() override
        {
            m_SpawnedHandle =
                GetOwner()->GetWorld()->SpawnActor("RetirementSpawn");
        }

    private:
        Ant::Scene::ActorHandle& m_SpawnedHandle;
    };

    class MultiSpawnHandleCapturingUnregisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit MultiSpawnHandleCapturingUnregisterComponent(
            Ant::Scene::ActorHandle& lastSpawnedHandle)
            : m_LastSpawnedHandle(lastSpawnedHandle)
        {
        }

    protected:
        void OnUnregister() override
        {
            Ant::Scene::World* world = GetOwner()->GetWorld();
            world->SpawnActor("RetirementSpawn0");
            m_LastSpawnedHandle = world->SpawnActor("RetirementSpawn1");
        }

    private:
        Ant::Scene::ActorHandle& m_LastSpawnedHandle;
    };

    enum class DestroyRequestStage
    {
        Register,
        Unregister,
    };

    struct DestroyRequestState
    {
        std::vector<std::string> m_Events;
        bool m_bDestroyAccepted = false;
    };

    class DestroyRequestComponent final : public Ant::Scene::ActorComponent
    {
    public:
        DestroyRequestComponent(DestroyRequestStage stage, DestroyRequestState& state)
            : m_Stage(stage), m_State(state) {}

        ~DestroyRequestComponent() override
        {
            m_State.m_Events.push_back(
                m_Stage == DestroyRequestStage::Register
                    ? "activation Destroy"
                    : "retirement Destroy");
        }

    protected:
        void OnRegister() override
        {
            if (m_Stage == DestroyRequestStage::Register)
            {
                RequestDestroy("activation CallbackBegin", "activation CallbackEnd");
            }
        }

        void OnUnregister() override
        {
            if (m_Stage == DestroyRequestStage::Unregister)
            {
                RequestDestroy("retirement CallbackBegin", "retirement CallbackEnd");
            }
        }

    private:
        void RequestDestroy(const char* beginEvent, const char* endEvent)
        {
            DestroyRequestState* state = &m_State;
            Ant::Scene::Actor* owner = GetOwner();
            Ant::Scene::World* world = owner->GetWorld();
            const Ant::Scene::ActorHandle ownerHandle = owner->GetHandle();
            state->m_Events.push_back(beginEvent);
            state->m_bDestroyAccepted = world->DestroyActor(ownerHandle);
            world->ProcessPendingDestroy();
            state->m_Events.push_back(endEvent);
        }

        DestroyRequestStage m_Stage;
        DestroyRequestState& m_State;
    };

    struct CallbackReplacementRequestState
    {
        std::vector<std::string> m_Events;
        bool m_bPublished = true;
        std::string m_ErrorMessage;
    };

    class CallbackReplacementRequestComponent final : public Ant::Scene::ActorComponent
    {
    public:
        CallbackReplacementRequestComponent(
            Ant::Scene::World& staging,
            CallbackReplacementRequestState& state)
            : m_Staging(staging)
            , m_State(state)
        {
        }

        ~CallbackReplacementRequestComponent() override
        {
            m_State.m_Events.push_back("Destroy");
        }

    protected:
        void OnRegister() override
        {
            CallbackReplacementRequestState* state = &m_State;
            Ant::Scene::World* world = GetOwner()->GetWorld();
            state->m_Events.push_back("CallbackBegin");
            Ant::Scene::WorldReplacementResult result =
                world->ReplaceContents(std::move(m_Staging));
            state->m_bPublished = result.m_bPublished;
            state->m_ErrorMessage = std::move(result.m_ErrorMessage);
            state->m_Events.push_back("CallbackEnd");
        }

    private:
        Ant::Scene::World& m_Staging;
        CallbackReplacementRequestState& m_State;
    };

    struct UnregisterDepthState
    {
        int m_CurrentDepth = 0;
        int m_MaxDepth = 0;
    };

    class ChainedDestroyOnUnregisterComponent final : public Ant::Scene::ActorComponent
    {
    public:
        ChainedDestroyOnUnregisterComponent(
            UnregisterDepthState& state,
            Ant::Scene::ActorHandle actorToDestroy = {})
            : m_State(state)
            , m_ActorToDestroy(actorToDestroy)
        {
        }

    protected:
        void OnUnregister() override
        {
            UnregisterDepthState* state = &m_State;
            ++state->m_CurrentDepth;
            state->m_MaxDepth = std::max(
                state->m_MaxDepth,
                state->m_CurrentDepth);

            if (m_ActorToDestroy.IsValid())
            {
                Ant::Scene::World* world = GetOwner()->GetWorld();
                world->DestroyActor(m_ActorToDestroy);
                world->ProcessPendingDestroy();
            }

            --state->m_CurrentDepth;
        }

    private:
        UnregisterDepthState& m_State;
        Ant::Scene::ActorHandle m_ActorToDestroy;
    };

    enum class RecursiveReplacementStage
    {
        Register,
        BeginPlay,
    };

    struct RecursiveReplacementState
    {
        int m_AttemptCount = 0;
        bool m_bNestedPublished = true;
        std::string m_NestedError;
    };

    class RecursiveReplacementComponent final : public Ant::Scene::ActorComponent
    {
    public:
        RecursiveReplacementComponent(
            RecursiveReplacementStage stage,
            RecursiveReplacementState& state)
            : m_Stage(stage)
            , m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            if (m_Stage == RecursiveReplacementStage::Register)
            {
                TryNestedReplacement();
            }
        }

        void OnOwnerBeginPlay() override
        {
            if (m_Stage == RecursiveReplacementStage::BeginPlay)
            {
                TryNestedReplacement();
            }
        }

    private:
        void TryNestedReplacement()
        {
            RecursiveReplacementState* state = &m_State;
            Ant::Scene::World* world = GetOwner()->GetWorld();
            Ant::Scene::World nested(Ant::Scene::WorldLifecycleMode::Deferred);
            nested.SpawnActor("NestedReplacement");

            ++state->m_AttemptCount;
            Ant::Scene::WorldReplacementResult result =
                world->ReplaceContents(std::move(nested));
            state->m_bNestedPublished = result.m_bPublished;
            state->m_NestedError = std::move(result.m_ErrorMessage);
        }

        RecursiveReplacementStage m_Stage;
        RecursiveReplacementState& m_State;
    };

    class ThrowingUnregisterComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit ThrowingUnregisterComponent(int& unregisterCount)
            : m_UnregisterCount(unregisterCount)
        {
        }

    protected:
        void OnUnregister() override
        {
            ++m_UnregisterCount;
            throw std::runtime_error("injected unregister failure");
        }

    private:
        int& m_UnregisterCount;
    };

    class ThrowingRegisterComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnRegister() override
        {
            throw std::runtime_error("ordinary register failure");
        }
    };

    struct TransactionalRegisterFailureState
    {
        Ant::Scene::ActorHandle m_ObservedHandle;
        int m_RegisterCount = 0;
        int m_UnregisterCount = 0;
    };

    class TransactionalTrackingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit TransactionalTrackingComponent(
            TransactionalRegisterFailureState& state)
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            ++m_State.m_RegisterCount;
        }

        void OnUnregister() override
        {
            ++m_State.m_UnregisterCount;
        }

    private:
        TransactionalRegisterFailureState& m_State;
    };

    class TransactionalThrowingRegisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit TransactionalThrowingRegisterComponent(
            TransactionalRegisterFailureState& state)
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            m_State.m_ObservedHandle = GetOwner()->GetHandle();
            throw std::runtime_error("spawn register failure");
        }

    private:
        TransactionalRegisterFailureState& m_State;
    };

    class TransactionalRegisterFailureActor final : public Ant::Scene::Actor
    {
    public:
        TransactionalRegisterFailureActor(
            std::string name,
            TransactionalRegisterFailureState& state)
            : Actor(std::move(name))
        {
            AddComponent<TransactionalTrackingComponent>(state);
            AddComponent<TransactionalThrowingRegisterComponent>(state);
        }
    };

    constexpr std::size_t RollbackCleanupNestedActorCount = 64;

    struct RollbackCleanupMutationState
    {
        Ant::Scene::ActorHandle m_FailedHandle;
        Ant::Scene::ActorHandle m_SurvivorHandle;
        Ant::Scene::ActorHandle m_PendingDestroyHandle;
        std::vector<Ant::Scene::ActorHandle> m_NestedHandles;
        int m_RegisterCount = 0;
        int m_CleanupCount = 0;
        bool m_bDestroyAccepted = false;
    };

    class RollbackCleanupMutatingComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit RollbackCleanupMutatingComponent(
            RollbackCleanupMutationState& state)
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            ++m_State.m_RegisterCount;
        }

        void OnUnregister() override
        {
            ++m_State.m_CleanupCount;
            Ant::Scene::World* world = GetOwner()->GetWorld();
            for (std::size_t index = 0;
                 index < RollbackCleanupNestedActorCount;
                 ++index)
            {
                m_State.m_NestedHandles.push_back(
                    world->SpawnActor("RollbackCleanupNested"));
            }

            m_State.m_SurvivorHandle = m_State.m_NestedHandles.front();
            m_State.m_PendingDestroyHandle = m_State.m_NestedHandles.back();
            m_State.m_bDestroyAccepted =
                world->DestroyActor(m_State.m_PendingDestroyHandle);
            world->ProcessPendingDestroy();
            throw std::runtime_error("cleanup mutation failure");
        }

    private:
        RollbackCleanupMutationState& m_State;
    };

    class RollbackCleanupThrowingRegisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit RollbackCleanupThrowingRegisterComponent(
            RollbackCleanupMutationState& state)
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            m_State.m_FailedHandle = GetOwner()->GetHandle();
            throw std::runtime_error("spawn register failure");
        }

    private:
        RollbackCleanupMutationState& m_State;
    };

    class RollbackCleanupMutationActor final : public Ant::Scene::Actor
    {
    public:
        RollbackCleanupMutationActor(
            std::string name,
            RollbackCleanupMutationState& state)
            : Actor(std::move(name))
        {
            AddComponent<RollbackCleanupMutatingComponent>(state);
            AddComponent<RollbackCleanupThrowingRegisterComponent>(state);
        }
    };

    class TransactionalBeginFailureActor final : public Ant::Scene::Actor
    {
    public:
        TransactionalBeginFailureActor(
            std::string name,
            Ant::Scene::ActorHandle& observedHandle)
            : Actor(std::move(name))
            , m_ObservedHandle(observedHandle)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            m_ObservedHandle = GetHandle();
            throw std::runtime_error("spawn begin failure");
        }

    private:
        Ant::Scene::ActorHandle& m_ObservedHandle;
    };

    class ThrowingBeginPlayActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;

    protected:
        void OnBeginPlay() override
        {
            throw std::runtime_error("ordinary begin failure");
        }
    };

    class ThrowingOwnerBeginPlayComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnOwnerBeginPlay() override
        {
            throw std::runtime_error("ordinary component begin failure");
        }
    };

    class ThrowingEndPlayActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;

    protected:
        void OnEndPlay() override
        {
            throw std::runtime_error("ordinary actor end failure");
        }
    };

    class ThrowingOwnerEndPlayComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnOwnerEndPlay() override
        {
            throw std::runtime_error("ordinary component end failure");
        }
    };

    enum class FailureRecoveryStage
    {
        None,
        BeginPlay,
        EndPlay,
        Unregister,
    };

    struct FailureRecoveryCounts
    {
        int m_BeginPlayCount = 0;
        int m_EndPlayCount = 0;
        int m_TickCount = 0;
        int m_UnregisterCount = 0;
    };

    class FailureRecoveryActor final : public Ant::Scene::Actor
    {
    public:
        FailureRecoveryActor(
            std::string name,
            FailureRecoveryCounts& counts,
            FailureRecoveryStage failureStage = FailureRecoveryStage::None)
            : Actor(std::move(name))
            , m_Counts(counts)
            , m_FailureStage(failureStage)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_BeginPlayCount;
            if (m_FailureStage == FailureRecoveryStage::BeginPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover actor begin failure");
            }
        }

        void OnEndPlay() override
        {
            ++m_Counts.m_EndPlayCount;
            if (m_FailureStage == FailureRecoveryStage::EndPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover actor end failure");
            }
        }

    private:
        FailureRecoveryCounts& m_Counts;
        FailureRecoveryStage m_FailureStage;
    };

    class FailureRecoveryComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit FailureRecoveryComponent(
            FailureRecoveryCounts& counts,
            FailureRecoveryStage failureStage = FailureRecoveryStage::None)
            : m_Counts(counts)
            , m_FailureStage(failureStage)
        {
        }

    protected:
        void OnUnregister() override
        {
            ++m_Counts.m_UnregisterCount;
            if (m_FailureStage == FailureRecoveryStage::Unregister)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover component unregister failure");
            }
        }

        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_BeginPlayCount;
            if (m_FailureStage == FailureRecoveryStage::BeginPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover component begin failure");
            }
        }

        void OnOwnerTick(double) override
        {
            ++m_Counts.m_TickCount;
        }

        void OnOwnerEndPlay() override
        {
            ++m_Counts.m_EndPlayCount;
            if (m_FailureStage == FailureRecoveryStage::EndPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover component end failure");
            }
        }

    private:
        FailureRecoveryCounts& m_Counts;
        FailureRecoveryStage m_FailureStage;
    };

    class FinalAuditSpawnOnRegisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit FinalAuditSpawnOnRegisterComponent(
            FailureRecoveryCounts& spawnedCounts)
            : m_SpawnedCounts(spawnedCounts)
        {
        }

    protected:
        void OnRegister() override
        {
            GetOwner()->GetWorld()->SpawnActor<FailureRecoveryActor>(
                "NestedRegistrationSpawn", m_SpawnedCounts);
        }

    private:
        FailureRecoveryCounts& m_SpawnedCounts;
    };

    struct FinalAuditComponentBeginState
    {
        Ant::Scene::ActorComponent* m_Component = nullptr;
        int m_RegisterCount = 0;
        int m_UnregisterCount = 0;
        int m_BeginPlayCount = 0;
        int m_EndPlayCount = 0;
    };

    class FinalAuditThrowingBeginComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        FinalAuditThrowingBeginComponent(
            FinalAuditComponentBeginState& state,
            bool bThrowDuringUnregister)
            : m_State(state)
            , m_bThrowDuringUnregister(bThrowDuringUnregister)
        {
            m_State.m_Component = this;
        }

    protected:
        void OnRegister() override
        {
            ++m_State.m_RegisterCount;
        }

        void OnUnregister() override
        {
            ++m_State.m_UnregisterCount;
            if (m_bThrowDuringUnregister)
            {
                throw std::runtime_error("final audit unregister cleanup failure");
            }
        }

        void OnOwnerBeginPlay() override
        {
            ++m_State.m_BeginPlayCount;
            throw std::runtime_error("final audit owner begin failure");
        }

        void OnOwnerEndPlay() override
        {
            ++m_State.m_EndPlayCount;
        }

    private:
        FinalAuditComponentBeginState& m_State;
        bool m_bThrowDuringUnregister = false;
    };

    enum class ReentrantLifecycleStage
    {
        BeginPlay,
        EndPlay,
    };

    class ReentrantLifecycleActor final : public Ant::Scene::Actor
    {
    public:
        ReentrantLifecycleActor(
            std::string name,
            FailureRecoveryCounts& counts,
            ReentrantLifecycleStage stage)
            : Actor(std::move(name))
            , m_Counts(counts)
            , m_Stage(stage)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_BeginPlayCount;
            if (m_Stage == ReentrantLifecycleStage::BeginPlay)
            {
                GetWorld()->BeginPlay();
                GetWorld()->EndPlay();
            }
        }

        void OnEndPlay() override
        {
            ++m_Counts.m_EndPlayCount;
            if (m_Stage == ReentrantLifecycleStage::EndPlay)
            {
                GetWorld()->EndPlay();
                GetWorld()->BeginPlay();
            }
        }

    private:
        FailureRecoveryCounts& m_Counts;
        ReentrantLifecycleStage m_Stage;
    };

    class FailureRecoveryEventActor final : public Ant::Scene::Actor
    {
    public:
        FailureRecoveryEventActor(
            std::string name,
            std::vector<std::string>& events,
            std::string prefix,
            FailureRecoveryStage failureStage = FailureRecoveryStage::None)
            : Actor(std::move(name))
            , m_Events(events)
            , m_Prefix(std::move(prefix))
            , m_FailureStage(failureStage)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            m_Events.push_back(m_Prefix + " ActorBegin");
            if (m_FailureStage == FailureRecoveryStage::BeginPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover event actor begin failure");
            }
        }

        void OnEndPlay() override
        {
            m_Events.push_back(m_Prefix + " ActorEnd");
            if (m_FailureStage == FailureRecoveryStage::EndPlay)
            {
                m_FailureStage = FailureRecoveryStage::None;
                throw std::runtime_error("recover event actor end failure");
            }
        }

    private:
        std::vector<std::string>& m_Events;
        std::string m_Prefix;
        FailureRecoveryStage m_FailureStage;
    };

    class FailureRecoveryEventComponent final : public Ant::Scene::ActorComponent
    {
    public:
        FailureRecoveryEventComponent(
            std::vector<std::string>& events,
            std::string prefix)
            : m_Events(events)
            , m_Prefix(std::move(prefix))
        {
        }

    protected:
        void OnRegister() override
        {
            m_Events.push_back(m_Prefix + " Register");
        }

        void OnUnregister() override
        {
            m_Events.push_back(m_Prefix + " Unregister");
        }

        void OnOwnerBeginPlay() override
        {
            m_Events.push_back(m_Prefix + " ComponentBegin");
        }

        void OnOwnerTick(double) override
        {
            m_Events.push_back(m_Prefix + " Tick");
        }

        void OnOwnerEndPlay() override
        {
            m_Events.push_back(m_Prefix + " ComponentEnd");
        }

    private:
        std::vector<std::string>& m_Events;
        std::string m_Prefix;
    };

    void ThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        throw Ant::Core::AssertionException(context.Message);
    }

    void CheckVector3(const Ant::Math::Vector3& value, double x, double y, double z, double tolerance = 1.0e-8)
    {
        CHECK(value.X() == Catch::Approx(x).margin(tolerance));
        CHECK(value.Y() == Catch::Approx(y).margin(tolerance));
        CHECK(value.Z() == Catch::Approx(z).margin(tolerance));
    }

    struct ScopedThrowingAssertHandler
    {
        ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
        }

        ~ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    };

    class CountingActor final : public Ant::Scene::Actor
    {
    public:
        CountingActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
            , m_Counts(counts)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_ActorBeginPlayCount;
        }

        void OnEndPlay() override
        {
            ++m_Counts.m_ActorEndPlayCount;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class CountingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit CountingComponent(LifecycleCounts& counts)
            : m_Counts(counts)
        {
        }

    protected:
        void OnRegister() override
        {
            ++m_Counts.m_ComponentRegisterCount;
            if (const Ant::Scene::Actor* owner = GetOwner();
                owner != nullptr && owner->GetWorld() != nullptr && owner->GetHandle().IsValid())
            {
                ++m_Counts.m_ComponentRegisterWithWorldCount;
                m_Counts.m_LastRegisterWorld = owner->GetWorld();
            }
        }

        void OnUnregister() override
        {
            ++m_Counts.m_ComponentUnregisterCount;
            if (const Ant::Scene::Actor* owner = GetOwner(); owner != nullptr)
            {
                m_Counts.m_LastUnregisterWorld = owner->GetWorld();
            }
        }

        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlayCount;
        }

        void OnOwnerEndPlay() override
        {
            ++m_Counts.m_ComponentEndPlayCount;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class TrackedComponent final : public Ant::Scene::ActorComponent
    {
    public:
        TrackedComponent(int& constructorCount, int& destructorCount)
            : m_ConstructorCount(constructorCount)
            , m_DestructorCount(destructorCount)
        {
            ++m_ConstructorCount;
        }

        ~TrackedComponent() noexcept override
        {
            ++m_DestructorCount;
        }

    private:
        int& m_ConstructorCount;
        int& m_DestructorCount;
    };

    class ConstructorComponentActor final : public Ant::Scene::Actor
    {
    public:
        ConstructorComponentActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
        {
            AddComponent<CountingComponent>(counts);
        }
    };

    class SpawningBeginPlayActor final : public Ant::Scene::Actor
    {
    public:
        SpawningBeginPlayActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
            , m_Counts(counts)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_ActorBeginPlayCount;
            GetWorld()->SpawnActor<CountingActor>("SpawnedDuringBeginPlay", m_Counts);
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class AddingBeginPlayComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit AddingBeginPlayComponent(LifecycleCounts& counts)
            : m_Counts(counts)
        {
        }

    protected:
        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlayCount;
            GetOwner()->AddComponent<CountingComponent>(m_Counts);
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class CountingSceneComponent final : public Ant::Scene::SceneComponent
    {
    public:
        explicit CountingSceneComponent(LifecycleCounts& counts)
            : m_Counts(counts)
        {
        }

    protected:
        void OnUnregister() override
        {
            ++m_Counts.m_ComponentUnregisterCount;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class ObservingSceneComponent final : public Ant::Scene::SceneComponent
    {
    public:
        enum class Role
        {
            Root,
            Child
        };

        ObservingSceneComponent(SceneUnregisterObservations& observations, Role role)
            : m_Observations(observations)
            , m_Role(role)
        {
        }

        void SetExpectedRoot(const Ant::Scene::SceneComponent& root) noexcept
        {
            m_ExpectedRoot = &root;
        }

    protected:
        void OnUnregister() override
        {
            if (m_Role == Role::Root)
            {
                if (GetOwner() != nullptr && GetOwner()->GetRootComponent() == this)
                {
                    ++m_Observations.m_RootSawOwnerRootCount;
                }
                return;
            }

            if (GetAttachParent() != nullptr && GetAttachParent()->GetOwner() == GetOwner())
            {
                ++m_Observations.m_ChildSawParentOwnerCount;
            }

            if (GetOwner() != nullptr && GetOwner()->GetRootComponent() == m_ExpectedRoot)
            {
                ++m_Observations.m_ChildSawOwnerRootCount;
            }
        }

    private:
        SceneUnregisterObservations& m_Observations;
        Role m_Role;
        const Ant::Scene::SceneComponent* m_ExpectedRoot = nullptr;
    };
}

TEST_CASE("Actor assigns its first SceneComponent as the root", "[Scene][RootPolicy]")
{
    Ant::Scene::Actor actor("RootOwner");
    Ant::Scene::SceneComponent& component = actor.AddComponent<Ant::Scene::SceneComponent>();

    component.SetRelativeLocation(Ant::Math::Vector3(5.0, 6.0, 7.0));
    actor.SetActorLocation(Ant::Math::Vector3(10.0, 11.0, 12.0));

    CHECK(actor.GetRootComponent() == &component);
    CheckVector3(actor.GetActorLocation(), 10.0, 11.0, 12.0);
    CheckVector3(component.GetRelativeLocation(), 10.0, 11.0, 12.0);
}

TEST_CASE("Actor root transform facade delegates to the root SceneComponent", "[Scene]")
{
    Ant::Scene::Actor actor("RootOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();

    actor.SetRootComponent(&root);
    actor.SetActorLocation(Ant::Math::Vector3(2.0, 3.0, 4.0));

    CHECK(actor.GetRootComponent() == &root);
    CheckVector3(root.GetRelativeLocation(), 2.0, 3.0, 4.0);
    CheckVector3(actor.GetActorLocation(), 2.0, 3.0, 4.0);

    const Ant::Math::Transform transform(
        Ant::Math::Vector3(7.0, 8.0, 9.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0, 2.0, 2.0));

    actor.SetActorTransform(transform);

    CHECK(root.GetRelativeTransform().IsNearlyEqual(transform));
    CHECK(actor.GetActorTransform().IsNearlyEqual(transform));
}

TEST_CASE("SceneComponent world transform composes through its parent hierarchy", "[Scene]")
{
    Ant::Scene::Actor actor("HierarchyOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();

    actor.SetRootComponent(&root);
    root.SetRelativeLocation(Ant::Math::Vector3(10.0, 0.0, 0.0));
    child.SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    child.AttachTo(root);

    CheckVector3(root.GetWorldLocation(), 10.0, 0.0, 0.0);
    CheckVector3(child.GetWorldLocation(), 11.0, 2.0, 3.0);
}

TEST_CASE("SceneComponent world transform composes rotation and scale", "[Scene]")
{
    Ant::Scene::Actor actor("RotatedHierarchyOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();

    const Ant::Math::Transform rootTransform(
        Ant::Math::Vector3(10.0, 20.0, 30.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UpVector(), 90.0),
        Ant::Math::Vector3(2.0, 2.0, 2.0));
    const Ant::Math::Transform childTransform(
        Ant::Math::Vector3(1.0, 0.0, 0.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 1.0, 1.0));

    root.SetRelativeTransform(rootTransform);
    child.SetRelativeTransform(childTransform);
    child.AttachTo(root);

    CHECK(child.GetWorldTransform().IsNearlyEqual(rootTransform * childTransform));
}

TEST_CASE("SceneComponent reparent and detach update non-owning hierarchy links", "[Scene]")
{
    Ant::Scene::Actor actor("ReparentOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& branch = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();

    child.AttachTo(root);

    CHECK(child.GetAttachParent() == &root);
    REQUIRE(root.GetAttachChildCount() == 1);
    CHECK(root.GetAttachChild(0) == &child);

    child.AttachTo(branch);

    CHECK(child.GetAttachParent() == &branch);
    CHECK(root.GetAttachChildCount() == 0);
    REQUIRE(branch.GetAttachChildCount() == 1);
    CHECK(branch.GetAttachChild(0) == &child);

    child.DetachFromParent();

    CHECK(child.GetAttachParent() == nullptr);
    CHECK(branch.GetAttachChildCount() == 0);
    CHECK(actor.GetComponentCount() == 3);
    CHECK(child.GetOwner() == &actor);
}

TEST_CASE("SceneComponent transform revision tracks local and hierarchy changes", "[Scene]")
{
    Ant::Scene::Actor actor("RevisionOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& branch = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();

    CHECK(child.GetTransformRevision() == 0);

    child.SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    CHECK(child.GetTransformRevision() == 1);

    child.SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    CHECK(child.GetTransformRevision() == 1);

    child.AttachTo(root);
    CHECK(child.GetTransformRevision() == 2);

    child.AttachTo(root);
    CHECK(child.GetTransformRevision() == 2);

    child.AttachTo(branch);
    CHECK(child.GetTransformRevision() == 3);

    child.DetachFromParent();
    CHECK(child.GetTransformRevision() == 4);

    child.DetachFromParent();
    CHECK(child.GetTransformRevision() == 4);
}

TEST_CASE("SceneComponent transform revision propagates through attached children", "[Scene]")
{
    Ant::Scene::Actor actor("ParentRevisionActor");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& grandChild = actor.AddComponent<Ant::Scene::SceneComponent>();
    actor.SetRootComponent(&root);
    child.AttachTo(root);
    grandChild.AttachTo(child);

    const std::uint64_t rootRevision = root.GetTransformRevision();
    const std::uint64_t childRevision = child.GetTransformRevision();
    const std::uint64_t grandChildRevision = grandChild.GetTransformRevision();

    root.SetRelativeLocation(Ant::Math::Vector3(10.0, 0.0, 0.0));

    CHECK(root.GetTransformRevision() > rootRevision);
    CHECK(child.GetTransformRevision() > childRevision);
    CHECK(grandChild.GetTransformRevision() > grandChildRevision);
}

TEST_CASE("SceneComponent transform revision tracks full relative transform changes", "[Scene]")
{
    Ant::Scene::Actor actor("TransformRevisionOwner");
    Ant::Scene::SceneComponent& component = actor.AddComponent<Ant::Scene::SceneComponent>();
    const Ant::Math::Transform transform(
        Ant::Math::Vector3(7.0, 8.0, 9.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0, 2.0, 2.0));

    component.SetRelativeTransform(transform);
    CHECK(component.GetTransformRevision() == 1);

    component.SetRelativeTransform(transform);
    CHECK(component.GetTransformRevision() == 1);
}

TEST_CASE("Seeking and holding an interaction pose survives ticks and invalid requests", "[Scene][Playback]")
{
    using namespace Ant::Asset;
    using namespace Ant::Math;
    MeshSkeleton rig;
    rig.m_Joints.push_back({"Root", -1, Transform::Identity(), Matrix4x4::Identity()});
    rig.m_Clips.push_back({"Slide", 1, {{0, MeshAnimationPath::Translation, MeshAnimationInterpolation::Linear,
        {{0, Vector4(0, 0, 0, 0)}, {1, Vector4(0, 2, 0, 0)}}}}});
    const auto asset = Ant::MakeShared<StaticMeshAsset>(
        std::vector<StaticMeshVertex>{{Vector3(0, 0, 0)}, {Vector3(0, 1, 0)}, {Vector3(1, 0, 0)}},
        std::vector<std::uint32_t>{0, 1, 2}, std::vector<StaticMeshSection>{},
        std::vector<MeshSkinVertex>(3, MeshSkinVertex{{0, 0, 0, 0}, {1, 0, 0, 0}}), std::move(rig));
    REQUIRE(asset->Validate().IsValid());
    Ant::Scene::World world;
    auto& part = world.ResolveActor(world.SpawnActor("Carrier"))->AddComponent<Ant::Scene::StaticMeshComponent>();
    CHECK_FALSE(part.SeekSkinAnimation(0, .25, true));
    world.BeginPlay();
    REQUIRE(part.PlaySkinAnimation(asset, 0, 0, 0));
    REQUIRE(part.SeekSkinAnimation(0, 2.25, true));
    const auto held = part.GetSkinPoseRevision();
    REQUIRE(part.GetSkinPose());
    CHECK(asset->EvaluateSkinnedPosition(0, *part.GetSkinPose()).IsNearlyEqual(Vector3(0,.5,0), 1e-6));
    CHECK_FALSE(part.SeekSkinAnimation(1, 0, false));
    CHECK_FALSE(part.SeekSkinAnimation(0, -1, false));
    CHECK_FALSE(part.SeekSkinAnimation(0, std::numeric_limits<double>::infinity(), false));
    world.Tick(.125);
    CHECK(part.GetSkinPoseRevision() == held);
    REQUIRE(part.CrossFadeSkinAnimation(0, .18));
    world.Tick(.125);
    CHECK(part.GetSkinPoseRevision() != held);
    CHECK(asset->EvaluateSkinnedPosition(0, *part.GetSkinPose()).IsNearlyEqual(Vector3(0,.75,0), 1e-6));
    part.StopSkinAnimation();
    CHECK_FALSE(part.SeekSkinAnimation(0, .55, true));
    CHECK_FALSE(part.GetSkinPose());
    world.EndPlay();
}

TEST_CASE("Native scene setters preserve renderable and serializable values on invalid input", "[Scene][Validation]")
{
    Ant::Scene::World world;
    auto* actor = world.ResolveActor(world.SpawnActor("RenderProperties"));
    REQUIRE(actor != nullptr);
    auto& mesh = actor->AddComponent<Ant::Scene::StaticMeshComponent>();
    auto& light = actor->AddComponent<Ant::Scene::DirectionalLightComponent>();
    const auto before = world.GetMutationRevision();
    const auto oldTransform = mesh.GetRelativeTransform();
    const auto oldMaterial = mesh.GetMaterialBaseColor();
    const auto oldLight = light.GetLightColor();
    const auto location = Ant::Math::Vector3(std::numeric_limits<double>::infinity(), 0.0, 0.0);
    const auto color = Ant::Math::LinearColor(1.0f, 0.0f, std::numeric_limits<float>::quiet_NaN(), 1.0f);

    mesh.SetRelativeLocation(location);
    mesh.SetRelativeTransform(Ant::Math::Transform(location, oldTransform.GetRotation(), oldTransform.GetScale()));
    mesh.SetMaterialBaseColor(color);
    light.SetLightColor(color);
    CHECK(mesh.GetRelativeTransform().IsNearlyEqual(oldTransform));
    CHECK(mesh.GetMaterialBaseColor().IsNearlyEqual(oldMaterial));
    CHECK(light.GetLightColor().IsNearlyEqual(oldLight));
    CHECK(world.GetMutationRevision() == before);
}

TEST_CASE("SceneComponent rejects indirect attachment cycles", "[Scene]")
{
    Ant::Scene::Actor actor("CycleOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& branch = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& leaf = actor.AddComponent<Ant::Scene::SceneComponent>();

    branch.AttachTo(root);
    leaf.AttachTo(branch);

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(root.AttachTo(leaf), Ant::Core::AssertionException);
    CHECK(root.GetAttachParent() == nullptr);
    CHECK(leaf.GetAttachChildCount() == 0);
}

TEST_CASE("CameraComponent keeps camera data on the component transform", "[Scene]")
{
    Ant::Scene::Actor actor("CameraOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::CameraComponent& camera = actor.AddComponent<Ant::Scene::CameraComponent>();
    actor.SetRootComponent(&root);
    camera.AttachTo(root);

    root.SetRelativeLocation(Ant::Math::Vector3(10.0, 20.0, 30.0));
    camera.SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    camera.SetPerspective(75.0, 16.0 / 9.0, 0.25, 500.0);

    CHECK(camera.GetFieldOfViewYDegrees() == Catch::Approx(75.0));
    CHECK(camera.GetAspectRatio() == Catch::Approx(16.0 / 9.0));
    CHECK(camera.GetNearClipPlane() == Catch::Approx(0.25));
    CHECK(camera.GetFarClipPlane() == Catch::Approx(500.0));
    CheckVector3(camera.GetWorldLocation(), 11.0, 22.0, 33.0);

    const Ant::Math::Matrix4x4 expectedProjection =
        Ant::Math::Matrix4x4::PerspectiveFovLH(75.0, 16.0 / 9.0, 0.25, 500.0);
    const Ant::Math::Matrix4x4 expectedView =
        camera.GetWorldTransform().ToInverseMatrixWithScale();

    CHECK(camera.BuildProjectionMatrix().IsNearlyEqual(expectedProjection));
    CHECK(camera.BuildViewMatrix().IsNearlyEqual(expectedView));
    CHECK(camera.BuildViewProjectionMatrix().IsNearlyEqual(expectedView * expectedProjection));
}

TEST_CASE("CameraComponent rejects non-finite perspective parameters", "[Scene]")
{
    Ant::Scene::Actor actor("InvalidCameraOwner");
    Ant::Scene::CameraComponent& camera = actor.AddComponent<Ant::Scene::CameraComponent>();

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(
        camera.SetPerspective(
            std::numeric_limits<double>::infinity(),
            16.0 / 9.0,
            0.1,
            1000.0),
        Ant::Core::AssertionException);
    CHECK_THROWS_AS(
        camera.SetPerspective(
            60.0,
            std::numeric_limits<double>::infinity(),
            0.1,
            1000.0),
        Ant::Core::AssertionException);
    CHECK_THROWS_AS(
        camera.SetPerspective(
            60.0,
            16.0 / 9.0,
            std::numeric_limits<double>::quiet_NaN(),
            1000.0),
        Ant::Core::AssertionException);
    CHECK_THROWS_AS(
        camera.SetPerspective(
            60.0,
            16.0 / 9.0,
            0.1,
            std::numeric_limits<double>::infinity()),
        Ant::Core::AssertionException);
}

TEST_CASE("StaticMeshComponent references mesh assets without putting render resources on Actor", "[Scene]")
{
    Ant::Scene::Actor actor("MeshOwner");
    Ant::Scene::StaticMeshComponent& staticMesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    const Ant::Asset::AssetHandle meshHandle(0, 1);
    const Ant::Asset::AssetHandle replacementMeshHandle(1, 1);

    CHECK_FALSE(staticMesh.GetLoadedStaticMeshHandle().IsValid());
    CHECK(staticMesh.GetStaticMeshRevision() == 0);
    CHECK(staticMesh.GetMaterialRevision() == 0);
    CHECK(staticMesh.GetMaterialBaseColor().IsNearlyEqual(Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f)));

    staticMesh.SetLoadedStaticMeshHandle(meshHandle);
    staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f));
    staticMesh.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0));

    REQUIRE(staticMesh.GetLoadedStaticMeshHandle().IsValid());
    CHECK(staticMesh.GetLoadedStaticMeshHandle() == meshHandle);
    CHECK(staticMesh.GetStaticMeshRevision() == 1);
    CHECK(staticMesh.GetMaterialRevision() == 1);
    CHECK(staticMesh.GetMaterialBaseColor().IsNearlyEqual(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f)));

    staticMesh.SetLoadedStaticMeshHandle(meshHandle);
    staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f));
    CHECK(staticMesh.GetStaticMeshRevision() == 1);
    CHECK(staticMesh.GetMaterialRevision() == 1);

    staticMesh.SetLoadedStaticMeshHandle(replacementMeshHandle);
    CHECK(staticMesh.GetStaticMeshRevision() == 2);
    CHECK(staticMesh.GetLoadedStaticMeshHandle() == replacementMeshHandle);

    CheckVector3(staticMesh.GetWorldLocation(), 4.0, 5.0, 6.0);
    CHECK(actor.GetComponent<Ant::Scene::StaticMeshComponent>() == &staticMesh);
    CHECK(actor.GetComponentCount() == 1);

    staticMesh.SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle{});
    CHECK_FALSE(staticMesh.GetLoadedStaticMeshHandle().IsValid());
    CHECK(staticMesh.GetStaticMeshRevision() == 3);
    CHECK(staticMesh.GetMaterialRevision() == 1);
}

TEST_CASE("StaticMeshComponent tracks material asset references independently from mesh data", "[Scene]")
{
    Ant::Scene::Actor actor("MaterialOwner");
    Ant::Scene::StaticMeshComponent& staticMesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    const Ant::Asset::AssetHandle firstMaterialHandle(2, 1);
    const Ant::Asset::AssetHandle secondMaterialHandle(3, 1);

    CHECK_FALSE(staticMesh.GetLoadedMaterialHandle().IsValid());
    CHECK(staticMesh.GetMaterialRevision() == 0);

    staticMesh.SetLoadedMaterialHandle(firstMaterialHandle);
    CHECK(staticMesh.GetLoadedMaterialHandle() == firstMaterialHandle);
    CHECK(staticMesh.GetMaterialRevision() == 1);

    staticMesh.SetLoadedMaterialHandle(firstMaterialHandle);
    CHECK(staticMesh.GetMaterialRevision() == 1);

    staticMesh.SetLoadedMaterialHandle(secondMaterialHandle);
    CHECK(staticMesh.GetLoadedMaterialHandle() == secondMaterialHandle);
    CHECK(staticMesh.GetMaterialRevision() == 2);

    staticMesh.SetLoadedMaterialHandle(Ant::Asset::AssetHandle{});
    CHECK_FALSE(staticMesh.GetLoadedMaterialHandle().IsValid());
    CHECK(staticMesh.GetMaterialRevision() == 3);
}

TEST_CASE("StaticMeshComponent base-color adapter remains available without a material asset", "[Scene]")
{
    Ant::Scene::StaticMeshComponent staticMesh;

    CHECK_FALSE(staticMesh.GetLoadedMaterialHandle().IsValid());
    CHECK(staticMesh.GetMaterialBaseColor().IsNearlyEqual(
        Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f)));

    staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f));

    CHECK_FALSE(staticMesh.GetLoadedMaterialHandle().IsValid());
    CHECK(staticMesh.GetMaterialBaseColor().IsNearlyEqual(
        Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f)));
    CHECK(staticMesh.GetMaterialRevision() == 1);
}

TEST_CASE("DirectionalLightComponent tracks light properties and derives direction from transform", "[Scene][Lighting]")
{
    Ant::Scene::DirectionalLightComponent light;

    CHECK(light.IsLightEnabled());
    CHECK(light.GetLightRevision() == 0);
    CHECK(light.GetLightColor().IsNearlyEqual(Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f)));
    CHECK(light.GetIntensity() == Catch::Approx(1.0f));
    CheckVector3(light.GetDirection(), 1.0, 0.0, 0.0);

    light.SetLightColor(Ant::Math::LinearColor(0.25f, 0.5f, 1.0f, 1.0f));
    CHECK(light.GetLightRevision() == 1);
    light.SetLightColor(Ant::Math::LinearColor(0.25f, 0.5f, 1.0f, 1.0f));
    CHECK(light.GetLightRevision() == 1);

    light.SetIntensity(2.5f);
    CHECK(light.GetIntensity() == Catch::Approx(2.5f));
    CHECK(light.GetLightRevision() == 2);

    light.SetLightEnabled(false);
    CHECK_FALSE(light.IsLightEnabled());
    CHECK(light.GetLightRevision() == 3);

    Ant::Math::Transform transform = Ant::Math::Transform::Identity();
    transform.SetRotation(Ant::Math::Quaternion::FromAxisAngleDegrees(
        Ant::Math::Vector3::UpVector(),
        90.0f));
    light.SetRelativeTransform(transform);

    CheckVector3(light.GetDirection(), 0.0, 1.0, 0.0, 1.0e-5);
}

TEST_CASE("DirectionalLightComponent rejects invalid intensity without authored drift", "[Scene][Lighting][Task4]")
{
    Ant::Scene::World world;
    Ant::Scene::Actor* const actor = world.ResolveActor(world.SpawnActor("InvalidLightOwner"));
    REQUIRE(actor != nullptr);
    Ant::Scene::DirectionalLightComponent& light =
        actor->AddComponent<Ant::Scene::DirectionalLightComponent>();
    const float intensity = light.GetIntensity();
    const std::uint64_t lightRevision = light.GetLightRevision();
    const std::uint64_t worldRevision = world.GetMutationRevision();

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(light.SetIntensity(-1.0f), Ant::Core::AssertionException);
    CHECK_THROWS_AS(
        light.SetIntensity(std::numeric_limits<float>::infinity()),
        Ant::Core::AssertionException);
    CHECK(light.GetIntensity() == intensity);
    CHECK(light.GetLightRevision() == lightRevision);
    CHECK(world.GetMutationRevision() == worldRevision);
}

TEST_CASE("World and Actor expose read-only traversal for scene extraction", "[Scene]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle firstHandle = world.SpawnActor("First");
    const Ant::Scene::ActorHandle secondHandle = world.SpawnActor("Second");
    Ant::Scene::Actor* first = world.ResolveActor(firstHandle);
    Ant::Scene::Actor* second = world.ResolveActor(secondHandle);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);

    first->AddComponent<Ant::Scene::SceneComponent>();
    first->AddComponent<Ant::Scene::CameraComponent>();
    second->AddComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(world.DestroyActor(secondHandle));

    int actorCount = 0;
    int firstComponentCount = 0;
    world.ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            ++actorCount;
            actor.ForEachComponent(
                [&](const Ant::Scene::ActorComponent&)
                {
                    ++firstComponentCount;
                });
        });

    CHECK(actorCount == 1);
    CHECK(firstComponentCount == 2);
}

TEST_CASE("SceneComponent rejects cross actor and self hierarchy preconditions", "[Scene]")
{
    Ant::Scene::Actor firstActor("First");
    Ant::Scene::Actor secondActor("Second");
    Ant::Scene::SceneComponent& first = firstActor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& second = secondActor.AddComponent<Ant::Scene::SceneComponent>();

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(firstActor.SetRootComponent(&second), Ant::Core::AssertionException);
    CHECK(firstActor.GetRootComponent() == &first);
    CHECK_THROWS_AS(first.AttachTo(second), Ant::Core::AssertionException);
    CHECK_THROWS_AS(first.AttachTo(first), Ant::Core::AssertionException);
    CHECK(first.GetAttachParent() == nullptr);
    CHECK(second.GetAttachChildCount() == 0);
}

TEST_CASE("SceneComponent rejects attaching the actor root below another component", "[Scene]")
{
    Ant::Scene::Actor actor("RootInvariant");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& branch = actor.AddComponent<Ant::Scene::SceneComponent>();
    actor.SetRootComponent(&root);

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(root.AttachTo(branch), Ant::Core::AssertionException);
    CHECK(root.GetAttachParent() == nullptr);
    CHECK(branch.GetAttachChildCount() == 0);
    CHECK(actor.GetRootComponent() == &root);
}

TEST_CASE("Actor rejects clearing its root while SceneComponents remain", "[Scene][RootPolicy]")
{
    Ant::Scene::Actor actor("ClearRootOwner");
    Ant::Scene::SceneComponent& root = actor.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& child = actor.AddComponent<Ant::Scene::SceneComponent>();

    root.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0));
    child.AttachTo(root);
    actor.SetRootComponent(&root);

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(actor.SetRootComponent(nullptr), Ant::Core::AssertionException);
    CHECK(actor.GetRootComponent() == &root);
    CHECK(child.GetAttachParent() == &root);
    CHECK(root.GetAttachChildCount() == 1);
    CHECK(root.GetOwner() == &actor);
    CHECK(child.GetOwner() == &actor);
    CHECK_FALSE(actor.GetActorTransform().IsNearlyEqual(Ant::Math::Transform::Identity()));
    CheckVector3(actor.GetActorLocation(), 4.0, 5.0, 6.0);
    CheckVector3(child.GetWorldLocation(), 4.0, 5.0, 6.0);
}

TEST_CASE("Destroying an actor unregisters SceneComponents without transferring ownership", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("SceneOwner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);

    Ant::Scene::SceneComponent& root = actor->AddComponent<CountingSceneComponent>(counts);
    Ant::Scene::SceneComponent& child = actor->AddComponent<CountingSceneComponent>(counts);
    actor->SetRootComponent(&root);
    child.AttachTo(root);

    REQUIRE(world.DestroyActor(handle));
    world.ProcessPendingDestroy();

    CHECK(world.ResolveActor(handle) == nullptr);
    CHECK(counts.m_ComponentUnregisterCount == 2);
}

TEST_CASE("Actor unregisters SceneComponents before tearing down hierarchy ownership", "[Scene]")
{
    SceneUnregisterObservations observations;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("ObservedSceneOwner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);

    ObservingSceneComponent& root = actor->AddComponent<ObservingSceneComponent>(
        observations,
        ObservingSceneComponent::Role::Root);
    ObservingSceneComponent& child = actor->AddComponent<ObservingSceneComponent>(
        observations,
        ObservingSceneComponent::Role::Child);
    actor->SetRootComponent(&root);
    child.SetExpectedRoot(root);
    child.AttachTo(root);

    REQUIRE(world.DestroyActor(handle));
    world.ProcessPendingDestroy();

    CHECK(observations.m_RootSawOwnerRootCount == 1);
    CHECK(observations.m_ChildSawParentOwnerCount == 1);
    CHECK(observations.m_ChildSawOwnerRootCount == 1);
}

TEST_CASE("World spawns actors with stable identity", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Hero");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);

    REQUIRE(handle.IsValid());
    REQUIRE(actor != nullptr);
    CHECK(actor->GetName() == "Hero");
    CHECK(actor->GetDebugLabel() == "Hero");
    CHECK(actor->GetWorld() == &world);
    CHECK(actor->GetHandle() == handle);
    CHECK_FALSE(actor->IsPendingKill());
    CHECK(world.GetActorCount() == 1);
}

TEST_CASE(
    "SpawnActor rolls back publication when component registration fails",
    "[Scene][SpawnActor][Transactional]")
{
    TransactionalRegisterFailureState state;
    Ant::Scene::World world;
    const std::size_t actorCountBefore = world.GetActorCount();

    CHECK_THROWS_WITH(
        world.SpawnActor<TransactionalRegisterFailureActor>("Failing", state),
        "spawn register failure");

    REQUIRE(state.m_ObservedHandle.IsValid());
    CHECK(world.GetActorCount() == actorCountBefore);
    CHECK(world.ResolveActor(state.m_ObservedHandle) == nullptr);
    CHECK(state.m_RegisterCount == 1);
    CHECK(state.m_UnregisterCount == 1);

    const Ant::Scene::ActorHandle replacementHandle =
        world.SpawnActor("Replacement");
    CHECK(replacementHandle.m_Index == state.m_ObservedHandle.m_Index);
    CHECK(replacementHandle.m_Generation != state.m_ObservedHandle.m_Generation);
}

TEST_CASE(
    "SpawnActor rollback reacquires its slot after cleanup callback mutation",
    "[Scene][SpawnActor][Transactional][Mutation]")
{
    RollbackCleanupMutationState state;
    state.m_NestedHandles.reserve(RollbackCleanupNestedActorCount);
    Ant::Scene::World world;

    CHECK_THROWS_WITH(
        world.SpawnActor<RollbackCleanupMutationActor>("Failing", state),
        "spawn register failure");

    REQUIRE(state.m_FailedHandle.IsValid());
    REQUIRE(state.m_NestedHandles.size() == RollbackCleanupNestedActorCount);
    CHECK(state.m_RegisterCount == 1);
    CHECK(state.m_CleanupCount == 1);
    CHECK(state.m_bDestroyAccepted);
    CHECK(world.ResolveActor(state.m_FailedHandle) == nullptr);
    CHECK(world.GetActorCount() == RollbackCleanupNestedActorCount);

    for (Ant::Scene::ActorHandle nestedHandle : state.m_NestedHandles)
    {
        Ant::Scene::Actor* nestedActor = world.ResolveActor(nestedHandle);
        REQUIRE(nestedActor != nullptr);
        CHECK(nestedActor->GetWorld() == &world);
    }

    CHECK(world.ResolveActor(state.m_SurvivorHandle) != nullptr);
    Ant::Scene::Actor* pendingDestroy =
        world.ResolveActor(state.m_PendingDestroyHandle);
    REQUIRE(pendingDestroy != nullptr);
    CHECK(pendingDestroy->IsPendingKill());

    world.EndFrame();

    CHECK(world.ResolveActor(state.m_PendingDestroyHandle) == nullptr);
    CHECK(world.ResolveActor(state.m_SurvivorHandle) != nullptr);
    CHECK(world.GetActorCount() == RollbackCleanupNestedActorCount - 1);
    for (Ant::Scene::ActorHandle nestedHandle : state.m_NestedHandles)
    {
        if (nestedHandle != state.m_PendingDestroyHandle)
        {
            CHECK(world.ResolveActor(nestedHandle) != nullptr);
        }
    }
}

TEST_CASE(
    "SpawnActor rolls back publication when immediate BeginPlay fails",
    "[Scene][SpawnActor][Transactional]")
{
    Ant::Scene::ActorHandle observedHandle;
    Ant::Scene::World world;
    world.BeginPlay();
    const std::size_t actorCountBefore = world.GetActorCount();

    CHECK_THROWS_WITH(
        world.SpawnActor<TransactionalBeginFailureActor>(
            "Failing", observedHandle),
        "spawn begin failure");

    REQUIRE(observedHandle.IsValid());
    CHECK(world.GetActorCount() == actorCountBefore);
    CHECK(world.ResolveActor(observedHandle) == nullptr);

    LifecycleCounts successfulCounts;
    const Ant::Scene::ActorHandle successfulHandle =
        world.SpawnActor<CountingActor>("Successful", successfulCounts);
    CHECK(successfulHandle.m_Index == observedHandle.m_Index);
    CHECK(successfulHandle.m_Generation != observedHandle.m_Generation);
    CHECK(successfulCounts.m_ActorBeginPlayCount == 1);
}

TEST_CASE("World defers actor destruction and invalidates stale handles after processing", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle firstHandle = world.SpawnActor("Transient");
    REQUIRE(firstHandle.IsValid());

    REQUIRE(world.DestroyActor(firstHandle));
    Ant::Scene::Actor* pendingActor = world.ResolveActor(firstHandle);
    REQUIRE(pendingActor != nullptr);
    CHECK(pendingActor->IsPendingKill());
    CHECK(world.GetActorCount() == 1);

    world.ProcessPendingDestroy();

    CHECK(world.ResolveActor(firstHandle) == nullptr);
    CHECK(world.GetActorCount() == 0);

    const Ant::Scene::ActorHandle secondHandle = world.SpawnActor("Replacement");
    REQUIRE(secondHandle.IsValid());
    CHECK(secondHandle != firstHandle);
    CHECK(secondHandle.m_Index == firstHandle.m_Index);
    CHECK(secondHandle.m_Generation == firstHandle.m_Generation + 1);
    CHECK(world.ResolveActor(firstHandle) == nullptr);

    Ant::Scene::Actor* replacement = world.ResolveActor(secondHandle);
    REQUIRE(replacement != nullptr);
    CHECK(replacement->GetName() == "Replacement");
}

TEST_CASE("World skips pending kill actors when play begins", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<CountingActor>("Doomed", counts);
    REQUIRE(world.DestroyActor(handle));

    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 0);
}

TEST_CASE("Pending kill actors reject new components", "[Scene]")
{
    int constructorCount = 0;
    int destructorCount = 0;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("DoomedOwner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    REQUIRE(world.DestroyActor(handle));

    ScopedThrowingAssertHandler assertHandler;

    std::string typedAssertionMessage;
    try
    {
        actor->AddComponent<TrackedComponent>(constructorCount, destructorCount);
        FAIL("typed pending-kill component construction did not assert");
    }
    catch (const Ant::Core::AssertionException& exception)
    {
        typedAssertionMessage = exception.what();
    }
    catch (...)
    {
        FAIL("typed pending-kill component construction threw the wrong exception");
    }

    CHECK(typedAssertionMessage ==
        "Cannot add component to pending kill actor 'DoomedOwner'");
    CHECK(actor->GetComponentCount() == 0);
    CHECK(constructorCount == 0);
    CHECK(destructorCount == 0);

    Ant::UniquePtr<Ant::Scene::ActorComponent> suppliedComponent =
        Ant::MakeUnique<TrackedComponent>(constructorCount, destructorCount);
    REQUIRE(constructorCount == 1);

    std::string typeErasedAssertionMessage;
    try
    {
        actor->AddComponent(std::move(suppliedComponent));
        FAIL("type-erased pending-kill component construction did not assert");
    }
    catch (const Ant::Core::AssertionException& exception)
    {
        typeErasedAssertionMessage = exception.what();
    }
    catch (...)
    {
        FAIL("type-erased pending-kill component construction threw the wrong exception");
    }

    CHECK(typeErasedAssertionMessage == typedAssertionMessage);
    CHECK_FALSE(suppliedComponent);
    CHECK(actor->GetComponentCount() == 0);
    CHECK(constructorCount == 1);
    CHECK(destructorCount == 1);
}

TEST_CASE("Constructor added components register after actor enters a world", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<ConstructorComponentActor>("ConstructorOwner", counts);
    Ant::Scene::Actor* actor = world.ResolveActor(handle);

    REQUIRE(actor != nullptr);
    CHECK(actor->GetComponent<CountingComponent>() != nullptr);
    CHECK(counts.m_ComponentRegisterCount == 1);
    CHECK(counts.m_ComponentRegisterWithWorldCount == 1);
}

TEST_CASE("Actor begin play can spawn another actor without invalidating dispatch", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    world.SpawnActor<SpawningBeginPlayActor>("Spawner", counts);

    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 2);
    CHECK(world.GetActorCount() == 2);
}

TEST_CASE("Actor owns typed components and unregisters them during deferred destruction", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);

    CountingComponent& component = actor->AddComponent<CountingComponent>(counts);

    CHECK(component.GetOwner() == actor);
    CHECK(component.GetHandle().IsValid());
    CHECK(component.GetHandle().m_Index == 0);
    CHECK(component.GetHandle().m_Generation == 1);
    CHECK(component.IsActive());
    CHECK(actor->GetComponent<CountingComponent>() == &component);
    CHECK(actor->GetComponentCount() == 1);
    CHECK(counts.m_ComponentRegisterCount == 1);
    CHECK(counts.m_ComponentUnregisterCount == 0);

    component.SetActive(false);
    CHECK_FALSE(component.IsActive());

    REQUIRE(world.DestroyActor(handle));
    world.ProcessPendingDestroy();

    CHECK(counts.m_ComponentUnregisterCount == 1);
}

TEST_CASE("Component begin play can add another component without invalidating dispatch", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    actor->AddComponent<AddingBeginPlayComponent>(counts);

    world.BeginPlay();

    CHECK(actor->GetComponentCount() == 2);
    CHECK(counts.m_ComponentBeginPlayCount == 2);
}

TEST_CASE("World end frame processes pending actor destruction", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("EndFrameTransient");
    REQUIRE(world.DestroyActor(handle));

    world.EndFrame();

    CHECK(world.ResolveActor(handle) == nullptr);
    CHECK(world.GetActorCount() == 0);
}

TEST_CASE(
    "Ordinary component registration defers requested destruction until EndFrame",
    "[Scene][Lifecycle][DestroyReentrancy]")
{
    DestroyRequestState state;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor& actor = *world.ResolveActor(handle);

    Ant::Scene::ActorComponent& component =
        actor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Register, state);

    CHECK(component.GetOwner() == &actor);
    CHECK(actor.IsPendingKill());
    CHECK(state.m_Events == std::vector<std::string>{
        "activation CallbackBegin",
        "activation CallbackEnd",
    });
    world.EndFrame();
    CHECK(world.ResolveActor(handle) == nullptr);
    CHECK(state.m_Events.back() == "activation Destroy");
}

TEST_CASE(
    "Pending destruction drains iteratively across unregister callbacks",
    "[Scene][Lifecycle][DestroyReentrancy]")
{
    UnregisterDepthState state;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle earlierHandle = world.SpawnActor("Earlier");
    Ant::Scene::Actor& earlierActor = *world.ResolveActor(earlierHandle);
    earlierActor.AddComponent<ChainedDestroyOnUnregisterComponent>(state);

    const Ant::Scene::ActorHandle laterHandle = world.SpawnActor("Later");
    Ant::Scene::Actor& laterActor = *world.ResolveActor(laterHandle);
    laterActor.AddComponent<ChainedDestroyOnUnregisterComponent>(
        state,
        earlierHandle);

    REQUIRE(world.DestroyActor(laterHandle));
    world.ProcessPendingDestroy();

    CHECK(state.m_CurrentDepth == 0);
    CHECK(state.m_MaxDepth == 1);
    CHECK(world.GetActorCount() == 0);
}

TEST_CASE("World begin and end play dispatch actor and component lifecycle once", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<CountingActor>("Lifecycle", counts);
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    actor->AddComponent<CountingComponent>(counts);

    world.BeginPlay();
    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 1);
    CHECK(counts.m_ComponentBeginPlayCount == 1);

    world.EndPlay();
    world.EndPlay();

    CHECK(counts.m_ActorEndPlayCount == 1);
    CHECK(counts.m_ComponentEndPlayCount == 1);
}

TEST_CASE(
    "Ordinary lifecycle failures propagate while contained boundaries collect warnings",
    "[Scene][FailureVisibility]")
{
    SECTION("ordinary component registration propagates")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(world.SpawnActor("Actor"));

        CHECK_THROWS_WITH(
            actor.AddComponent<ThrowingRegisterComponent>(),
            "ordinary register failure");
    }

    SECTION("ordinary actor begin play propagates")
    {
        Ant::Scene::World world;
        world.SpawnActor<ThrowingBeginPlayActor>("Actor");

        CHECK_THROWS_WITH(world.BeginPlay(), "ordinary begin failure");
    }

    SECTION("ordinary component begin play propagates")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(world.SpawnActor("Actor"));
        actor.AddComponent<ThrowingOwnerBeginPlayComponent>();

        CHECK_THROWS_WITH(world.BeginPlay(), "ordinary component begin failure");
    }

    SECTION("ordinary actor end play propagates")
    {
        Ant::Scene::World world;
        world.SpawnActor<ThrowingEndPlayActor>("Actor");
        world.BeginPlay();

        CHECK_THROWS_WITH(world.EndPlay(), "ordinary actor end failure");
    }

    SECTION("ordinary component end play propagates")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(world.SpawnActor("Actor"));
        actor.AddComponent<ThrowingOwnerEndPlayComponent>();
        world.BeginPlay();

        CHECK_THROWS_WITH(world.EndPlay(), "ordinary component end failure");
    }

    SECTION("committed replacement contains registration failures")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor& stagedActor =
            *staging.ResolveActor(staging.SpawnActor("Staged"));
        stagedActor.AddComponent<ThrowingRegisterComponent>();

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));
        REQUIRE(result.m_bPublished);
        REQUIRE(result.m_LifecycleDiagnostics.GetWarnings().size() == 1);
        CHECK(result.m_LifecycleDiagnostics.GetWarnings().front().m_Stage ==
            Ant::Scene::SceneLifecycleStage::ComponentRegister);
    }

    SECTION("destructor teardown contains unregister failures")
    {
        int unregisterCount = 0;
        REQUIRE_NOTHROW([&unregisterCount]
        {
            Ant::Scene::World world;
            Ant::Scene::Actor& actor =
                *world.ResolveActor(world.SpawnActor("Actor"));
            actor.AddComponent<ThrowingUnregisterComponent>(unregisterCount);
        }());
        CHECK(unregisterCount == 1);
    }
}

TEST_CASE(
    "Lifecycle transitions resume unfinished work after ordinary failures",
    "[Scene][FailureVisibility][FailureRecovery]")
{
    SECTION("multi-actor begin retry resumes without duplicating successful work")
    {
        FailureRecoveryCounts earlierCounts;
        FailureRecoveryCounts earlierComponentCounts;
        FailureRecoveryCounts failingCounts;
        FailureRecoveryCounts laterCounts;
        FailureRecoveryCounts spawnedBetweenAttemptsCounts;
        Ant::Scene::World world;

        Ant::Scene::Actor& earlier = *world.ResolveActor(
            world.SpawnActor<FailureRecoveryActor>("Earlier", earlierCounts));
        earlier.AddComponent<FailureRecoveryComponent>(earlierComponentCounts);
        world.SpawnActor<FailureRecoveryActor>(
            "Failing", failingCounts, FailureRecoveryStage::BeginPlay);
        world.SpawnActor<FailureRecoveryActor>("Later", laterCounts);

        CHECK_THROWS_WITH(world.BeginPlay(), "recover actor begin failure");
        CHECK(earlierCounts.m_BeginPlayCount == 1);
        CHECK(earlierComponentCounts.m_BeginPlayCount == 1);
        CHECK(failingCounts.m_BeginPlayCount == 1);
        CHECK(laterCounts.m_BeginPlayCount == 0);

        world.Tick(1.0 / 60.0);
        CHECK(earlierComponentCounts.m_TickCount == 0);
        world.SpawnActor<FailureRecoveryActor>(
            "SpawnedBetweenAttempts", spawnedBetweenAttemptsCounts);
        CHECK(spawnedBetweenAttemptsCounts.m_BeginPlayCount == 0);

        REQUIRE_NOTHROW(world.BeginPlay());
        CHECK(earlierCounts.m_BeginPlayCount == 1);
        CHECK(earlierComponentCounts.m_BeginPlayCount == 1);
        CHECK(failingCounts.m_BeginPlayCount == 2);
        CHECK(laterCounts.m_BeginPlayCount == 1);
        CHECK(spawnedBetweenAttemptsCounts.m_BeginPlayCount == 1);

        world.Tick(1.0 / 60.0);
        CHECK(earlierComponentCounts.m_TickCount == 1);
    }

    SECTION("multi-component begin retry resumes after the failed component")
    {
        FailureRecoveryCounts actorCounts;
        FailureRecoveryCounts earlierCounts;
        FailureRecoveryCounts failingCounts;
        FailureRecoveryCounts laterCounts;
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(
            world.SpawnActor<FailureRecoveryActor>("Actor", actorCounts));
        actor.AddComponent<FailureRecoveryComponent>(earlierCounts);
        actor.AddComponent<FailureRecoveryComponent>(
            failingCounts, FailureRecoveryStage::BeginPlay);
        actor.AddComponent<FailureRecoveryComponent>(laterCounts);

        CHECK_THROWS_WITH(world.BeginPlay(), "recover component begin failure");
        CHECK(actorCounts.m_BeginPlayCount == 1);
        CHECK(earlierCounts.m_BeginPlayCount == 1);
        CHECK(failingCounts.m_BeginPlayCount == 1);
        CHECK(laterCounts.m_BeginPlayCount == 0);

        REQUIRE_NOTHROW(world.BeginPlay());
        CHECK(actorCounts.m_BeginPlayCount == 1);
        CHECK(earlierCounts.m_BeginPlayCount == 1);
        CHECK(failingCounts.m_BeginPlayCount == 2);
        CHECK(laterCounts.m_BeginPlayCount == 1);
    }

    SECTION("multi-component end retry resumes after the failed component")
    {
        FailureRecoveryCounts actorCounts;
        FailureRecoveryCounts earlierCounts;
        FailureRecoveryCounts failingCounts;
        FailureRecoveryCounts laterCounts;
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(
            world.SpawnActor<FailureRecoveryActor>("Actor", actorCounts));
        actor.AddComponent<FailureRecoveryComponent>(earlierCounts);
        actor.AddComponent<FailureRecoveryComponent>(
            failingCounts, FailureRecoveryStage::EndPlay);
        actor.AddComponent<FailureRecoveryComponent>(laterCounts);
        world.BeginPlay();
        world.Tick(1.0 / 60.0);
        REQUIRE(earlierCounts.m_TickCount == 1);

        CHECK_THROWS_WITH(world.EndPlay(), "recover component end failure");
        CHECK(earlierCounts.m_EndPlayCount == 1);
        CHECK(failingCounts.m_EndPlayCount == 1);
        CHECK(laterCounts.m_EndPlayCount == 0);
        CHECK(actorCounts.m_EndPlayCount == 0);

        world.Tick(1.0 / 60.0);
        CHECK(earlierCounts.m_TickCount == 1);

        REQUIRE_NOTHROW(world.EndPlay());
        CHECK(earlierCounts.m_EndPlayCount == 1);
        CHECK(failingCounts.m_EndPlayCount == 1);
        CHECK(laterCounts.m_EndPlayCount == 1);
        CHECK(actorCounts.m_EndPlayCount == 1);
    }

    SECTION("multi-actor end retry does not repeat a failed actor callback")
    {
        FailureRecoveryCounts failingCounts;
        FailureRecoveryCounts laterCounts;
        Ant::Scene::World world;
        world.SpawnActor<FailureRecoveryActor>(
            "Failing", failingCounts, FailureRecoveryStage::EndPlay);
        world.SpawnActor<FailureRecoveryActor>("Later", laterCounts);
        world.BeginPlay();

        CHECK_THROWS_WITH(world.EndPlay(), "recover actor end failure");
        CHECK(failingCounts.m_EndPlayCount == 1);
        CHECK(laterCounts.m_EndPlayCount == 0);

        REQUIRE_NOTHROW(world.EndPlay());
        CHECK(failingCounts.m_EndPlayCount == 1);
        CHECK(laterCounts.m_EndPlayCount == 1);
    }

    SECTION("reentrant begin callback lifecycle calls are non-recursive")
    {
        FailureRecoveryCounts actorCounts;
        FailureRecoveryCounts componentCounts;
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(
            world.SpawnActor<ReentrantLifecycleActor>(
                "Actor", actorCounts, ReentrantLifecycleStage::BeginPlay));
        actor.AddComponent<FailureRecoveryComponent>(componentCounts);

        REQUIRE_NOTHROW(world.BeginPlay());
        CHECK(actorCounts.m_BeginPlayCount == 1);
        CHECK(actorCounts.m_EndPlayCount == 0);
        CHECK(componentCounts.m_BeginPlayCount == 1);
        CHECK(componentCounts.m_EndPlayCount == 0);

        world.Tick(1.0 / 60.0);
        CHECK(componentCounts.m_TickCount == 1);
        world.BeginPlay();
        CHECK(actorCounts.m_BeginPlayCount == 1);
        CHECK(componentCounts.m_BeginPlayCount == 1);
    }

    SECTION("reentrant end callback lifecycle calls are non-recursive")
    {
        FailureRecoveryCounts actorCounts;
        FailureRecoveryCounts componentCounts;
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = *world.ResolveActor(
            world.SpawnActor<ReentrantLifecycleActor>(
                "Actor", actorCounts, ReentrantLifecycleStage::EndPlay));
        actor.AddComponent<FailureRecoveryComponent>(componentCounts);
        world.BeginPlay();
        world.Tick(1.0 / 60.0);
        REQUIRE(componentCounts.m_TickCount == 1);

        REQUIRE_NOTHROW(world.EndPlay());
        CHECK(actorCounts.m_BeginPlayCount == 1);
        CHECK(actorCounts.m_EndPlayCount == 1);
        CHECK(componentCounts.m_BeginPlayCount == 1);
        CHECK(componentCounts.m_EndPlayCount == 1);

        world.Tick(1.0 / 60.0);
        CHECK(componentCounts.m_TickCount == 1);
        world.EndPlay();
        CHECK(actorCounts.m_EndPlayCount == 1);
        CHECK(componentCounts.m_EndPlayCount == 1);
    }

    SECTION("partial begin destruction drains only begun lifecycle teardown")
    {
        FailureRecoveryCounts earlierActorCounts;
        FailureRecoveryCounts earlierComponentCounts;
        FailureRecoveryCounts failingActorCounts;
        FailureRecoveryCounts failingComponentCounts;
        FailureRecoveryCounts laterActorCounts;
        FailureRecoveryCounts laterComponentCounts;
        std::string failureMessage;

        REQUIRE_NOTHROW([&]
        {
            Ant::Scene::World world;
            Ant::Scene::Actor& earlier = *world.ResolveActor(
                world.SpawnActor<FailureRecoveryActor>(
                    "Earlier", earlierActorCounts));
            earlier.AddComponent<FailureRecoveryComponent>(
                earlierComponentCounts);
            Ant::Scene::Actor& failing = *world.ResolveActor(
                world.SpawnActor<FailureRecoveryActor>(
                    "Failing",
                    failingActorCounts,
                    FailureRecoveryStage::BeginPlay));
            failing.AddComponent<FailureRecoveryComponent>(
                failingComponentCounts);
            Ant::Scene::Actor& later = *world.ResolveActor(
                world.SpawnActor<FailureRecoveryActor>(
                    "Later", laterActorCounts));
            later.AddComponent<FailureRecoveryComponent>(laterComponentCounts);

            try
            {
                world.BeginPlay();
            }
            catch (const std::runtime_error& error)
            {
                failureMessage = error.what();
            }
        }());

        CHECK(failureMessage == "recover actor begin failure");
        CHECK(earlierActorCounts.m_BeginPlayCount == 1);
        CHECK(earlierActorCounts.m_EndPlayCount == 1);
        CHECK(earlierComponentCounts.m_BeginPlayCount == 1);
        CHECK(earlierComponentCounts.m_EndPlayCount == 1);
        CHECK(earlierComponentCounts.m_UnregisterCount == 1);
        CHECK(failingActorCounts.m_BeginPlayCount == 1);
        CHECK(failingActorCounts.m_EndPlayCount == 0);
        CHECK(failingComponentCounts.m_BeginPlayCount == 0);
        CHECK(failingComponentCounts.m_EndPlayCount == 0);
        CHECK(failingComponentCounts.m_UnregisterCount == 1);
        CHECK(laterActorCounts.m_BeginPlayCount == 0);
        CHECK(laterActorCounts.m_EndPlayCount == 0);
        CHECK(laterComponentCounts.m_BeginPlayCount == 0);
        CHECK(laterComponentCounts.m_EndPlayCount == 0);
        CHECK(laterComponentCounts.m_UnregisterCount == 1);
    }

    SECTION("replacement resumes play after partial begin")
    {
        std::vector<std::string> events;
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle earlierHandle =
            destination.SpawnActor<FailureRecoveryEventActor>(
                "Earlier", events, "old0");
        Ant::Scene::Actor& earlier = *destination.ResolveActor(earlierHandle);
        earlier.AddComponent<FailureRecoveryEventComponent>(events, "old0");
        const Ant::Scene::ActorHandle failingHandle =
            destination.SpawnActor<FailureRecoveryEventActor>(
                "Failing",
                events,
                "old1",
                FailureRecoveryStage::BeginPlay);
        Ant::Scene::Actor& failing = *destination.ResolveActor(failingHandle);
        failing.AddComponent<FailureRecoveryEventComponent>(events, "old1");
        events.clear();

        CHECK_THROWS_WITH(
            destination.BeginPlay(),
            "recover event actor begin failure");

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle stagingHandle =
            staging.SpawnActor<FailureRecoveryEventActor>(
                "New", events, "new");
        Ant::Scene::Actor& staged = *staging.ResolveActor(stagingHandle);
        staged.AddComponent<FailureRecoveryEventComponent>(events, "new");

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));

        REQUIRE(result.m_bPublished);
        REQUIRE(result.m_HandleRemaps.size() == 1);
        CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagingHandle);
        const Ant::Scene::ActorHandle publishedHandle =
            result.m_HandleRemaps.front().m_PublishedHandle;
        CHECK(destination.ResolveActor(publishedHandle) != nullptr);
        CHECK(destination.ResolveActor(earlierHandle) == nullptr);
        CHECK(destination.ResolveActor(failingHandle) == nullptr);
        CHECK(destination.GetActorCount() == 1);
        CHECK(staging.ResolveActor(stagingHandle) == nullptr);
        CHECK(staging.GetActorCount() == 0);
        CHECK(result.m_LifecycleDiagnostics.GetWarnings().empty());
        CHECK(events == std::vector<std::string>{
            "old0 ActorBegin",
            "old0 ComponentBegin",
            "old1 ActorBegin",
            "old0 ComponentEnd",
            "old0 ActorEnd",
            "old0 Unregister",
            "old1 Unregister",
            "new Register",
            "new ActorBegin",
            "new ComponentBegin",
        });

        const std::size_t eventCountBeforeTick = events.size();
        destination.Tick(1.0 / 60.0);
        REQUIRE(events.size() == eventCountBeforeTick + 1);
        CHECK(events.back() == "new Tick");
    }

    SECTION("replacement stays stopped after partial end")
    {
        std::vector<std::string> events;
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle failingHandle =
            destination.SpawnActor<FailureRecoveryEventActor>(
                "Failing",
                events,
                "old0",
                FailureRecoveryStage::EndPlay);
        Ant::Scene::Actor& failing = *destination.ResolveActor(failingHandle);
        failing.AddComponent<FailureRecoveryEventComponent>(events, "old0");
        const Ant::Scene::ActorHandle laterHandle =
            destination.SpawnActor<FailureRecoveryEventActor>(
                "Later", events, "old1");
        Ant::Scene::Actor& later = *destination.ResolveActor(laterHandle);
        later.AddComponent<FailureRecoveryEventComponent>(events, "old1");
        destination.BeginPlay();
        events.clear();

        CHECK_THROWS_WITH(
            destination.EndPlay(),
            "recover event actor end failure");

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle stagingHandle =
            staging.SpawnActor<FailureRecoveryEventActor>(
                "New", events, "new");
        Ant::Scene::Actor& staged = *staging.ResolveActor(stagingHandle);
        staged.AddComponent<FailureRecoveryEventComponent>(events, "new");

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));

        REQUIRE(result.m_bPublished);
        REQUIRE(result.m_HandleRemaps.size() == 1);
        CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagingHandle);
        const Ant::Scene::ActorHandle publishedHandle =
            result.m_HandleRemaps.front().m_PublishedHandle;
        CHECK(destination.ResolveActor(publishedHandle) != nullptr);
        CHECK(destination.ResolveActor(failingHandle) == nullptr);
        CHECK(destination.ResolveActor(laterHandle) == nullptr);
        CHECK(destination.GetActorCount() == 1);
        CHECK(staging.ResolveActor(stagingHandle) == nullptr);
        CHECK(staging.GetActorCount() == 0);
        CHECK(result.m_LifecycleDiagnostics.GetWarnings().empty());
        CHECK(events == std::vector<std::string>{
            "old0 ComponentEnd",
            "old0 ActorEnd",
            "old1 ComponentEnd",
            "old1 ActorEnd",
            "old0 Unregister",
            "old1 Unregister",
            "new Register",
        });

        const std::size_t eventCountBeforeTick = events.size();
        destination.Tick(1.0 / 60.0);
        CHECK(events.size() == eventCountBeforeTick);
    }

    SECTION("destructor collectors drain all remaining teardown")
    {
        FailureRecoveryCounts actorCounts;
        FailureRecoveryCounts throwingEndCounts;
        FailureRecoveryCounts throwingUnregisterCounts;
        FailureRecoveryCounts laterCounts;

        REQUIRE_NOTHROW([&]
        {
            Ant::Scene::World world;
            Ant::Scene::Actor& actor = *world.ResolveActor(
                world.SpawnActor<FailureRecoveryActor>("Actor", actorCounts));
            actor.AddComponent<FailureRecoveryComponent>(
                throwingEndCounts, FailureRecoveryStage::EndPlay);
            actor.AddComponent<FailureRecoveryComponent>(
                throwingUnregisterCounts, FailureRecoveryStage::Unregister);
            actor.AddComponent<FailureRecoveryComponent>(laterCounts);
            world.BeginPlay();
        }());

        CHECK(throwingEndCounts.m_EndPlayCount == 1);
        CHECK(laterCounts.m_EndPlayCount == 1);
        CHECK(actorCounts.m_EndPlayCount == 1);
        CHECK(throwingUnregisterCounts.m_UnregisterCount == 1);
        CHECK(laterCounts.m_UnregisterCount == 1);
    }
}

TEST_CASE(
    "Failed Begin intent does not auto-Begin a nested Spawn from a later registration callback",
    "[Scene][Lifecycle][FinalAudit]")
{
    FailureRecoveryCounts earlierCounts;
    FailureRecoveryCounts failingCounts;
    FailureRecoveryCounts nestedCounts;
    Ant::Scene::World world;

    Ant::Scene::Actor& earlier = *world.ResolveActor(
        world.SpawnActor<FailureRecoveryActor>("Earlier", earlierCounts));
    world.SpawnActor<FailureRecoveryActor>(
        "Failing", failingCounts, FailureRecoveryStage::BeginPlay);

    CHECK_THROWS_WITH(world.BeginPlay(), "recover actor begin failure");
    REQUIRE(earlierCounts.m_BeginPlayCount == 1);
    REQUIRE(failingCounts.m_BeginPlayCount == 1);

    earlier.AddComponent<FinalAuditSpawnOnRegisterComponent>(nestedCounts);
    CHECK(nestedCounts.m_BeginPlayCount == 0);

    REQUIRE_NOTHROW(world.BeginPlay());
    CHECK(earlierCounts.m_BeginPlayCount == 1);
    CHECK(failingCounts.m_BeginPlayCount == 2);
    CHECK(nestedCounts.m_BeginPlayCount == 1);
}

TEST_CASE(
    "Playing-World AddComponent cleans a successful registration when owner Begin fails",
    "[Scene][Lifecycle][FinalAudit]")
{
    FinalAuditComponentBeginState state;
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor =
            *world.ResolveActor(world.SpawnActor("Owner"));
        world.BeginPlay();

        CHECK_THROWS_WITH(
            actor.AddComponent<FinalAuditThrowingBeginComponent>(state, false),
            "final audit owner begin failure");

        REQUIRE(state.m_Component != nullptr);
        CHECK(actor.GetComponentCount() == 1);
        CHECK(state.m_Component->GetOwner() == &actor);
        CHECK(state.m_Component->GetHandle().IsValid());
        CHECK(state.m_RegisterCount == 1);
        CHECK(state.m_BeginPlayCount == 1);
        CHECK(state.m_UnregisterCount == 1);
        CHECK(state.m_EndPlayCount == 0);

        world.EndPlay();
        CHECK(state.m_UnregisterCount == 1);
        CHECK(state.m_EndPlayCount == 0);
    }

    CHECK(state.m_UnregisterCount == 1);
    CHECK(state.m_EndPlayCount == 0);
}

TEST_CASE(
    "Failed component Begin remains primary when unregister cleanup also throws",
    "[Scene][Lifecycle][FinalAudit]")
{
    FinalAuditComponentBeginState state;
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor =
            *world.ResolveActor(world.SpawnActor("Owner"));
        world.BeginPlay();

        CHECK_THROWS_WITH(
            actor.AddComponent<FinalAuditThrowingBeginComponent>(state, true),
            "final audit owner begin failure");

        REQUIRE(state.m_Component != nullptr);
        CHECK(actor.GetComponentCount() == 1);
        CHECK(state.m_Component->GetOwner() == &actor);
        CHECK(state.m_RegisterCount == 1);
        CHECK(state.m_BeginPlayCount == 1);
        CHECK(state.m_UnregisterCount == 1);
        CHECK(state.m_EndPlayCount == 0);
    }

    CHECK(state.m_UnregisterCount == 1);
    CHECK(state.m_EndPlayCount == 0);
}

TEST_CASE(
    "World replacement rebinds staged actors and shuts down old contents exactly once",
    "[Scene][World][ReplaceContents]")
{
    LifecycleCounts oldCounts;
    LifecycleCounts replacementCounts;
    Ant::Scene::World destination;
    const Ant::Scene::ActorHandle oldHandle =
        destination.SpawnActor<CountingActor>("Old", oldCounts);
    Ant::Scene::Actor& oldActor = *destination.ResolveActor(oldHandle);
    oldActor.AddComponent<CountingComponent>(oldCounts);
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle replacementHandle =
        staging.SpawnActor<CountingActor>("Replacement", replacementCounts);
    Ant::Scene::Actor& stagedActor = *staging.ResolveActor(replacementHandle);
    stagedActor.AddComponent<CountingComponent>(replacementCounts);

    const Ant::Scene::WorldReplacementResult replacementResult =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(replacementResult.m_bPublished);
    const std::vector<Ant::Scene::WorldActorHandleRemap>& handleRemaps =
        replacementResult.m_HandleRemaps;

    CHECK(oldCounts.m_ActorEndPlayCount == 1);
    CHECK(oldCounts.m_ComponentEndPlayCount == 1);
    CHECK(oldCounts.m_ComponentUnregisterCount == 1);
    CHECK(oldCounts.m_LastUnregisterWorld == &destination);
    CHECK(destination.ResolveActor(oldHandle) == nullptr);
    REQUIRE(handleRemaps.size() == 1);
    CHECK(handleRemaps[0].m_StagingHandle == replacementHandle);
    const Ant::Scene::ActorHandle publishedHandle = handleRemaps[0].m_PublishedHandle;
    CHECK(publishedHandle != replacementHandle);
    CHECK(destination.GetActorCount() == 1);
    Ant::Scene::Actor* replacement = destination.ResolveActor(publishedHandle);
    REQUIRE(replacement != nullptr);
    CHECK(replacement->GetWorld() == &destination);
    CHECK(replacement->GetHandle() == publishedHandle);
    CHECK(replacementCounts.m_ComponentRegisterCount == 1);
    CHECK(replacementCounts.m_ComponentUnregisterCount == 0);
    CHECK(replacementCounts.m_LastUnregisterWorld == nullptr);
    CHECK(replacementCounts.m_LastRegisterWorld == &destination);
    CHECK(replacementCounts.m_ActorBeginPlayCount == 1);
    CHECK(replacementCounts.m_ComponentBeginPlayCount == 1);

    destination.EndPlay();
    CHECK(replacementCounts.m_ActorEndPlayCount == 1);
    CHECK(replacementCounts.m_ComponentEndPlayCount == 1);
}

TEST_CASE(
    "World replacement rejects mismatched registries before mutating either operand",
    "[Scene][World][ReplaceContents][Registry][FinalAudit]")
{
    Ant::Reflection::TypeRegistry destinationRegistry;
    Ant::Reflection::TypeRegistry sourceRegistry;
    Ant::Scene::World destination;
    destination.SetTypeRegistry(&destinationRegistry);
    const Ant::Scene::ActorHandle destinationHandle =
        destination.SpawnActor("Destination");

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    staging.SetTypeRegistry(&sourceRegistry);
    const Ant::Scene::ActorHandle stagingHandle = staging.SpawnActor("Staging");

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_HandleRemaps.empty());
    CHECK(result.m_ErrorMessage ==
        "destination and replacement Worlds use different type registries");
    CHECK(destination.GetTypeRegistry() == &destinationRegistry);
    CHECK(staging.GetTypeRegistry() == &sourceRegistry);
    CHECK(destination.GetActorCount() == 1);
    CHECK(staging.GetActorCount() == 1);
    CHECK(destination.ResolveActor(destinationHandle) != nullptr);
    CHECK(staging.ResolveActor(stagingHandle) != nullptr);

    CHECK_NOTHROW(staging.SpawnActor("StillMutable"));
    CHECK(staging.GetActorCount() == 2);
}

TEST_CASE(
    "World replacement has no lifecycle overlap and deferred staging stays silent",
    "[Scene][World][ReplaceContents][Transactional]")
{
    ResourceLeaseState state;
    Ant::Scene::World destination;
    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<ResourceOwningComponent>(state, "old");
    oldActor.AddComponent<SpawningResourceOnUnregisterComponent>(state);
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    Ant::Scene::Actor& newActor =
        *staging.ResolveActor(staging.SpawnActor("New"));
    newActor.AddComponent<ResourceOwningComponent>(state, "new");

    CHECK(state.m_Events == std::vector<std::string>{
        "old Register",
        "old BeginPlay",
    });

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    CHECK(state.m_Events == std::vector<std::string>{
        "old Register",
        "old BeginPlay",
        "old EndPlay",
        "old Unregister",
        "new Register",
        "new BeginPlay",
        "old Destroy",
        "retired Destroy",
    });
    CHECK(state.m_PeakOwners == 1);
    CHECK(state.m_Owners == 1);
    CHECK(result.m_LifecycleDiagnostics.GetWarnings().empty());
    CHECK(result.m_LifecycleDiagnostics.GetDroppedWarningCount() == 0);
}

TEST_CASE(
    "World replacement freezes direct source mutation during retirement",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    SourceMutationDuringRetirementState state;
    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged");

    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<SourceMutationDuringRetirementComponent>(
        staging,
        stagedHandle,
        state);

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    CHECK(state.m_SpawnConstructionCount == 0);
    CHECK(state.m_bSpawnRejected);
    CHECK_FALSE(state.m_bSpawnWrongException);
    CHECK(state.m_SpawnError ==
        "cannot spawn actors in a frozen or consumed World");
    CHECK_FALSE(state.m_bDestroyAccepted);
    CHECK(state.m_bSourceResolveEmpty);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagedHandle);
    CHECK(destination.ResolveActor(
        result.m_HandleRemaps.front().m_PublishedHandle) != nullptr);
    CHECK(destination.GetActorCount() == 1);
}

TEST_CASE(
    "World replacement prevents a retirement callback from consuming its source",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    SourceConsumptionDuringRetirementState state;
    Ant::Scene::World destination;
    Ant::Scene::World thirdWorld;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged");

    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<SourceConsumptionDuringRetirementComponent>(
        staging,
        thirdWorld,
        stagedHandle,
        state);

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    CHECK_FALSE(state.m_bNestedPublished);
    CHECK(state.m_ErrorMessage ==
        "replacement World is already in flight or consumed");
    CHECK(state.m_bSourceResolveEmpty);
    CHECK(thirdWorld.GetActorCount() == 0);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagedHandle);
    CHECK(destination.ResolveActor(
        result.m_HandleRemaps.front().m_PublishedHandle) != nullptr);
}

TEST_CASE(
    "World replacement freezes pre-held source actor structure during retirement",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    SourceStructureMutationDuringRetirementState state;
    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged");
    Ant::Scene::Actor& stagedActor = *staging.ResolveActor(stagedHandle);

    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<SourceStructureMutationDuringRetirementComponent>(
        staging,
        stagedActor,
        stagedHandle,
        state);

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    CHECK(state.m_bMutableResolveBlocked);
    CHECK(state.m_bConstResolveEmpty);
    CHECK(state.m_TypedConstructionCount == 0);
    CHECK(state.m_bTypedAddRejected);
    CHECK_FALSE(state.m_bTypedAddWrongException);
    CHECK(state.m_TypedAddError ==
        "cannot add components while the owning World is frozen or consumed");
    CHECK(state.m_TypeErasedConstructionCount == 1);
    CHECK(state.m_bTypeErasedAddRejected);
    CHECK_FALSE(state.m_bTypeErasedAddWrongException);
    CHECK(state.m_TypeErasedAddError ==
        "cannot add components while the owning World is frozen or consumed");
    REQUIRE(result.m_HandleRemaps.size() == 1);
    Ant::Scene::Actor* publishedActor = destination.ResolveActor(
        result.m_HandleRemaps.front().m_PublishedHandle);
    REQUIRE(publishedActor != nullptr);
    CHECK(publishedActor->GetComponentCount() == 0);
}

TEST_CASE(
    "World replacement invalidates handles spawned beyond the retirement extent",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    Ant::Scene::ActorHandle retirementHandle;
    Ant::Scene::World destination;
    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<SpawnHandleCapturingUnregisterComponent>(
        retirementHandle);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    staging.SpawnActor("Staged0");
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged1");

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    REQUIRE(retirementHandle.IsValid());
    CHECK(retirementHandle.m_Index == stagedHandle.m_Index);
    CHECK(destination.ResolveActor(retirementHandle) == nullptr);
    REQUIRE(result.m_HandleRemaps.size() == 2);
    CHECK(destination.ResolveActor(
        result.m_HandleRemaps[1].m_PublishedHandle) != nullptr);
}

TEST_CASE(
    "World replacement preserves generations for retirement growth beyond both operands",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    Ant::Scene::ActorHandle retirementHandle;
    Ant::Scene::World destination;
    Ant::Scene::Actor& oldActor =
        *destination.ResolveActor(destination.SpawnActor("Old"));
    oldActor.AddComponent<MultiSpawnHandleCapturingUnregisterComponent>(
        retirementHandle);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    staging.SpawnActor("Staged");

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    REQUIRE(retirementHandle.IsValid());
    CHECK(destination.ResolveActor(retirementHandle) == nullptr);

    destination.SpawnActor("Later0");
    const Ant::Scene::ActorHandle laterHandle =
        destination.SpawnActor("Later1");
    REQUIRE(laterHandle.m_Index == retirementHandle.m_Index);
    CHECK(laterHandle.m_Generation != retirementHandle.m_Generation);
    CHECK(destination.ResolveActor(retirementHandle) == nullptr);
    CHECK(destination.ResolveActor(laterHandle) != nullptr);
}

TEST_CASE(
    "World replacement permanently consumes a successful source",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged");

    const Ant::Scene::WorldReplacementResult firstResult =
        destination.ReplaceContents(std::move(staging));
    REQUIRE(firstResult.m_bPublished);

    int constructionCount = 0;
    bool bSpawnRejected = false;
    bool bSpawnWrongException = false;
    std::string spawnError;
    try
    {
        staging.SpawnActor<ConstructionCountingActor>(
            "Reused",
            constructionCount);
    }
    catch (const std::logic_error& error)
    {
        bSpawnRejected = true;
        spawnError = error.what();
    }
    catch (...)
    {
        bSpawnWrongException = true;
    }
    CHECK(constructionCount == 0);
    CHECK(bSpawnRejected);
    CHECK_FALSE(bSpawnWrongException);
    CHECK(spawnError ==
        "cannot spawn actors in a frozen or consumed World");

    Ant::Scene::World thirdWorld;
    const Ant::Scene::WorldReplacementResult secondResult =
        thirdWorld.ReplaceContents(std::move(staging));
    CHECK_FALSE(secondResult.m_bPublished);
    CHECK(secondResult.m_ErrorMessage ==
        "replacement World is already in flight or consumed");
    CHECK(thirdWorld.ResolveActor(stagedHandle) == nullptr);
    CHECK(thirdWorld.GetActorCount() == 0);
}

TEST_CASE(
    "World replacement drains pending-kill staging actors without activation",
    "[Scene][World][ReplaceContents][OperandSafety]")
{
    LifecycleCounts counts;
    Ant::Scene::World destination;
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle =
        staging.SpawnActor<CountingActor>("PendingKill", counts);
    Ant::Scene::Actor& stagedActor = *staging.ResolveActor(stagedHandle);
    stagedActor.AddComponent<CountingComponent>(counts);
    REQUIRE(staging.DestroyActor(stagedHandle));
    REQUIRE(stagedActor.IsPendingKill());

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(result.m_bPublished);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagedHandle);
    CHECK(destination.ResolveActor(
        result.m_HandleRemaps.front().m_PublishedHandle) == nullptr);
    CHECK(destination.GetActorCount() == 0);
    CHECK(counts.m_ComponentRegisterCount == 0);
    CHECK(counts.m_ActorBeginPlayCount == 0);
    CHECK(counts.m_ComponentBeginPlayCount == 0);
}

TEST_CASE(
    "World replacement defers destruction requested by lifecycle callbacks",
    "[Scene][World][ReplaceContents][Transactional][DestroyReentrancy]")
{
    SECTION("retirement unregister")
    {
        DestroyRequestState state;
        Ant::Scene::World destination;
        Ant::Scene::Actor& oldActor =
            *destination.ResolveActor(destination.SpawnActor("Old"));
        oldActor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Unregister, state);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SpawnActor("New");
        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(staging));

        REQUIRE(result.m_bPublished);
        CHECK(state.m_bDestroyAccepted);
        CHECK(state.m_Events == std::vector<std::string>{
            "retirement CallbackBegin",
            "retirement CallbackEnd",
            "retirement Destroy",
        });
        CHECK(destination.GetActorCount() == 1);
    }

    SECTION("activation register")
    {
        DestroyRequestState state;
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor& newActor =
            *staging.ResolveActor(staging.SpawnActor("New"));
        newActor.AddComponent<DestroyRequestComponent>(
            DestroyRequestStage::Register, state);

        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(staging));

        REQUIRE(result.m_bPublished);
        CHECK(state.m_bDestroyAccepted);
        CHECK(state.m_Events == std::vector<std::string>{
            "activation CallbackBegin",
            "activation CallbackEnd",
            "activation Destroy",
        });
        CHECK(destination.GetActorCount() == 0);
    }
}

TEST_CASE(
    "World replacement rejects requests from active lifecycle callbacks",
    "[Scene][World][ReplaceContents][Transactional][DestroyReentrancy]")
{
    CallbackReplacementRequestState state;
    Ant::Scene::World destination;
    const Ant::Scene::ActorHandle ownerHandle = destination.SpawnActor("Owner");
    Ant::Scene::Actor& owner = *destination.ResolveActor(ownerHandle);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("Staged");

    owner.AddComponent<CallbackReplacementRequestComponent>(staging, state);

    CHECK_FALSE(state.m_bPublished);
    CHECK(state.m_ErrorMessage ==
        "cannot replace a World during a lifecycle callback");
    CHECK(state.m_Events == std::vector<std::string>{
        "CallbackBegin",
        "CallbackEnd",
    });
    Ant::Scene::Actor* survivingOwner = destination.ResolveActor(ownerHandle);
    REQUIRE(survivingOwner != nullptr);
    CHECK(survivingOwner->GetComponent<CallbackReplacementRequestComponent>() != nullptr);
    CHECK(destination.GetActorCount() == 1);
    CHECK(staging.ResolveActor(stagedHandle) != nullptr);
    CHECK(staging.GetActorCount() == 1);

    const Ant::Scene::WorldReplacementResult laterResult =
        destination.ReplaceContents(std::move(staging));

    REQUIRE(laterResult.m_bPublished);
    CHECK(laterResult.m_ErrorMessage.empty());
    CHECK(state.m_Events == std::vector<std::string>{
        "CallbackBegin",
        "CallbackEnd",
        "Destroy",
    });
    CHECK(destination.GetActorCount() == 1);
    REQUIRE(laterResult.m_HandleRemaps.size() == 1);
    CHECK(laterResult.m_HandleRemaps.front().m_StagingHandle == stagedHandle);
    CHECK(destination.ResolveActor(
        laterResult.m_HandleRemaps.front().m_PublishedHandle) != nullptr);
}

TEST_CASE(
    "World replacement lifecycle iteration survives actor-slot growth",
    "[Scene][World][ReplaceContents][Transactional][Mutation]")
{
    SECTION("old component unregister spawns actors")
    {
        int mutationCallbackCount = 0;
        int spawnedActorCount = 0;
        LifecycleCounts followingCounts;
        Ant::Scene::World destination;
        Ant::Scene::Actor& mutatingActor =
            *destination.ResolveActor(destination.SpawnActor("MutatingOld"));
        mutatingActor.AddComponent<SlotGrowingLifecycleComponent>(
            LifecycleSlotGrowthStage::Unregister,
            mutationCallbackCount,
            spawnedActorCount);
        Ant::Scene::Actor& followingActor =
            *destination.ResolveActor(destination.SpawnActor("FollowingOld"));
        followingActor.AddComponent<CountingComponent>(followingCounts);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SpawnActor("Replacement");

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));
        REQUIRE(result.m_bPublished);
        CHECK(mutationCallbackCount == 1);
        CHECK(spawnedActorCount == 64);
        CHECK(followingCounts.m_ComponentUnregisterCount == 1);
        CHECK(destination.GetActorCount() == 1);
    }

    SECTION("new component register spawns actors")
    {
        int mutationCallbackCount = 0;
        int spawnedActorCount = 0;
        LifecycleCounts followingCounts;
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor& mutatingActor =
            *staging.ResolveActor(staging.SpawnActor("MutatingNew"));
        mutatingActor.AddComponent<SlotGrowingLifecycleComponent>(
            LifecycleSlotGrowthStage::Register,
            mutationCallbackCount,
            spawnedActorCount);
        Ant::Scene::Actor& followingActor =
            *staging.ResolveActor(staging.SpawnActor("FollowingNew"));
        followingActor.AddComponent<CountingComponent>(followingCounts);

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));
        REQUIRE(result.m_bPublished);
        CHECK(mutationCallbackCount == 1);
        CHECK(spawnedActorCount == 64);
        CHECK(followingCounts.m_ComponentRegisterCount == 1);
        CHECK(destination.GetActorCount() == 66);
    }
}

TEST_CASE(
    "World replacement rejects recursive publication from activation callbacks",
    "[Scene][World][ReplaceContents][Transactional][Reentrancy]")
{
    auto runReplacement = [](RecursiveReplacementStage stage, bool bBeginPlay)
    {
        RecursiveReplacementState state;
        Ant::Scene::World destination;
        if (bBeginPlay)
        {
            destination.BeginPlay();
        }

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor& actor =
            *staging.ResolveActor(staging.SpawnActor("OuterReplacement"));
        actor.AddComponent<RecursiveReplacementComponent>(stage, state);

        Ant::Scene::WorldReplacementResult result;
        REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));
        REQUIRE(result.m_bPublished);
        CHECK(state.m_AttemptCount == 1);
        CHECK_FALSE(state.m_bNestedPublished);
        CHECK(state.m_NestedError ==
            "cannot replace a World while another replacement is in progress");
        CHECK(destination.GetActorCount() == 1);

        Ant::Scene::World subsequent(Ant::Scene::WorldLifecycleMode::Deferred);
        subsequent.SpawnActor("SubsequentReplacement");
        Ant::Scene::WorldReplacementResult subsequentResult =
            destination.ReplaceContents(std::move(subsequent));
        CHECK(subsequentResult.m_bPublished);
        CHECK(destination.GetActorCount() == 1);
    };

    SECTION("component registration")
    {
        runReplacement(RecursiveReplacementStage::Register, false);
    }

    SECTION("actor begin play")
    {
        runReplacement(RecursiveReplacementStage::BeginPlay, true);
    }
}

TEST_CASE(
    "World replacement contains cleanup exceptions after publication commits",
    "[Scene][World][ReplaceContents][Transactional]")
{
    int throwingUnregisterCount = 0;
    LifecycleCounts followingCounts;
    Ant::Scene::World destination;
    const Ant::Scene::ActorHandle oldHandle = destination.SpawnActor("Old");
    Ant::Scene::Actor& oldActor = *destination.ResolveActor(oldHandle);
    oldActor.AddComponent<ThrowingUnregisterComponent>(throwingUnregisterCount);
    oldActor.AddComponent<CountingComponent>(followingCounts);
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle = staging.SpawnActor("New");

    Ant::Scene::WorldReplacementResult result;
    REQUIRE_NOTHROW(result = destination.ReplaceContents(std::move(staging)));

    REQUIRE(result.m_bPublished);
    CHECK(result.m_ErrorMessage.empty());
    CHECK(throwingUnregisterCount == 1);
    CHECK(followingCounts.m_ComponentUnregisterCount == 1);
    REQUIRE(result.m_LifecycleDiagnostics.GetWarnings().size() == 1);
    const Ant::Scene::SceneLifecycleWarning& warning =
        result.m_LifecycleDiagnostics.GetWarnings().front();
    CHECK(warning.m_Stage == Ant::Scene::SceneLifecycleStage::ComponentUnregister);
    CHECK(warning.m_ActorHandle == oldHandle);
    CHECK(warning.m_ComponentHandle.IsValid());
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagedHandle);
    CHECK(destination.ResolveActor(result.m_HandleRemaps.front().m_PublishedHandle) != nullptr);
}
