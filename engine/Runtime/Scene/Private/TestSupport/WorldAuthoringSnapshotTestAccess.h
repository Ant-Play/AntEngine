#pragma once

#include "Actor.h"
#include "ActorComponent.h"
#include "Level.h"
#include "SceneComponent.h"
#include "SceneObjectRegistry.h"
#include "World.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Scene
{
    // Runtime-owned access for exact snapshot state/corruption proofs. Tests
    // receive no public mutation seam and cannot define their own friend type.
    class WorldAuthoringSnapshotTestAccess final
    {
    public:
        enum class DetachedActorPoison : std::uint8_t
        {
            World,
            Handle,
            InvalidSceneObjectId,
            ComponentSlot,
            FreeComponentSlot,
            ComponentAuthoredOrder,
            ComponentCount,
            NextFreshComponentGeneration,
            RootComponent,
            ComponentRemovalBlockDepth,
            ComponentRemovalInProgressDepth,
            RootRemovalWithoutReplacement,
            Registered,
            PendingKill,
            EndPlayPending,
            BegunPlay,
            StructuralSeal,
            BatchGeneration,
            CandidateAssociation,
            AuthoredWriteDepth,
        };

        enum class DetachedComponentPoison : std::uint8_t
        {
            Owner,
            Handle,
            InvalidSceneObjectId,
            Registered,
            OwnerBegunPlay,
            StructuralSeal,
            BatchGeneration,
            CandidateAssociation,
            AuthoredWriteDepth,
            Parent,
            Child,
        };

        enum class AuthoringGraphCorruption : std::uint8_t
        {
            RegistryEntryKind,
            ReservationRestoreInFlight,
            ReservationKind,
            ReservationLiveOverlap,
            ActorSlotGeneration,
            ActorFreeDuplicate,
            ActorFreeOutOfRange,
            ActorFreeOccupied,
            ActorNextFreshGeneration,
            ActorCount,
            ActorAuthoredOrder,
            ComponentSlotGeneration,
            ComponentFreeDuplicate,
            ComponentFreeOutOfRange,
            ComponentFreeOccupied,
            ComponentNextFreshGeneration,
            ComponentCount,
            GlobalComponentAuthoredOrder,
            OwnerComponentAuthoredOrder,
            ActorId,
            ComponentId,
            ComponentOwner,
            Root,
            ParentWithoutChild,
            ChildWithoutParent,
            DuplicateChild,
            Cycle,
        };

        struct ActorHiddenState final
        {
            const Actor* m_Actor = nullptr;
            bool m_bPendingKill = false;
            bool m_bEndPlayPending = false;
            bool m_bHasBegunPlay = false;
            bool m_bRegistered = false;
            bool m_bStructuralSeal = false;
            std::uint64_t m_BatchGeneration = 0;
            std::uint64_t m_CandidateAssociation = 0;
            std::size_t m_AuthoredWriteDepth = 0;

            bool operator==(const ActorHiddenState&) const = default;
        };

        struct ComponentHiddenState final
        {
            const ActorComponent* m_Component = nullptr;
            bool m_bActive = false;
            bool m_bRegistered = false;
            bool m_bOwnerBegunPlay = false;
            bool m_bStructuralSeal = false;
            std::uint64_t m_BatchGeneration = 0;
            std::uint64_t m_CandidateAssociation = 0;
            std::size_t m_AuthoredWriteDepth = 0;

            bool operator==(const ComponentHiddenState&) const = default;
        };

        struct HiddenState final
        {
            HiddenState()
                : m_Actors(std::size_t{0})
                , m_Components(std::size_t{0})
            {
            }

            std::uint64_t m_AuthoringSnapshotIdentity = 0;
            std::uint64_t m_NextReplacementPermitId = 0;
            std::uint64_t m_ActiveReplacementPermitId = 0;
            std::uint64_t m_NextMutationBatchGeneration = 0;
            std::uint64_t m_ActiveMutationBatchGeneration = 0;
            std::uint64_t m_ActiveMutationAuthorizationIdentity = 0;
            WorldLifecycleMode m_LifecycleMode = WorldLifecycleMode::Immediate;
            std::uint8_t m_ReplacementPhase = 0;
            std::uint8_t m_MutationBatchPhase = 0;
            bool m_bContentsReplacementInProgress = false;
            bool m_bReplacementSourceInFlight = false;
            bool m_bContentsConsumed = false;
            bool m_bLifecycleDispatchSuppressed = false;
            std::size_t m_PublicOperationDepth = 0;
            std::size_t m_CandidateDiscardDepth = 0;
            std::size_t m_LifecycleCallbackDepth = 0;
            bool m_bProcessingPendingDestroy = false;
            bool m_bPendingDestroyFlushRequested = false;
            bool m_bBeginPlayPending = false;
            bool m_bBeginPlayTraversalActive = false;
            bool m_bEndPlayPending = false;
            bool m_bHasBegunPlay = false;
            bool m_bAuthoredMutationDuringActivation = false;
            std::vector<ActorHiddenState> m_Actors;
            std::vector<ComponentHiddenState> m_Components;

            bool operator==(const HiddenState&) const = default;
        };

        struct AuthoringGraphRegistryEntryState final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            ActorHandle m_ActorHandle;
            ComponentHandle m_ComponentHandle;

            bool operator==(
                const AuthoringGraphRegistryEntryState&) const = default;
        };

        struct AuthoringGraphReservationState final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            bool m_bRestoreInFlight = false;

            bool operator==(
                const AuthoringGraphReservationState&) const = default;
        };

        struct AuthoringGraphActorState final
        {
            Actor* m_Actor = nullptr;
            SceneObjectId m_Id;
            std::size_t m_ComponentCount = 0;
            std::uint32_t m_NextFreshComponentGeneration = 1;
            SceneComponent* m_Root = nullptr;
            std::vector<std::uint32_t> m_ComponentSlotGenerations;
            std::vector<std::uint32_t> m_FreeComponentSlots;
            std::vector<ComponentHandle> m_ComponentAuthoredOrder;

            bool operator==(
                const AuthoringGraphActorState&) const = default;
        };

        struct AuthoringGraphComponentState final
        {
            ActorComponent* m_Component = nullptr;
            Actor* m_Owner = nullptr;
            SceneObjectId m_Id;
            SceneComponent* m_SceneComponent = nullptr;
            SceneComponent* m_Parent = nullptr;
            std::vector<SceneComponent*> m_Children;

            bool operator==(
                const AuthoringGraphComponentState&) const = default;
        };

        struct AuthoringGraphState final
        {
            std::size_t m_ActorCount = 0;
            std::uint32_t m_NextFreshActorGeneration = 1;
            std::vector<std::uint32_t> m_LevelSlotGenerations;
            std::vector<std::uint32_t> m_FreeActorSlots;
            std::vector<AuthoringGraphRegistryEntryState> m_RegistryEntries;
            std::vector<AuthoringGraphReservationState> m_Reservations;
            std::vector<SceneObjectId> m_ActorAuthoredOrder;
            std::vector<SceneObjectId> m_GlobalComponentAuthoredOrder;
            std::vector<AuthoringGraphActorState> m_Actors;
            std::vector<AuthoringGraphComponentState> m_Components;

            bool operator==(const AuthoringGraphState&) const = default;
        };

        [[nodiscard]] static AuthoringGraphState CaptureAuthoringGraphState(
            const World& world)
        {
            AuthoringGraphState state;
            const Level& level = world.m_PersistentLevel;
            const SceneObjectRegistry& registry = world.m_SceneObjectRegistry;
            state.m_ActorCount = level.m_ActorCount;
            state.m_NextFreshActorGeneration =
                level.m_NextFreshActorGeneration;
            state.m_FreeActorSlots = level.m_FreeActorSlots;
            state.m_LevelSlotGenerations.reserve(level.m_ActorSlots.size());
            for (const Level::ActorSlot& slot : level.m_ActorSlots)
            {
                state.m_LevelSlotGenerations.push_back(slot.m_Generation);
            }

            state.m_RegistryEntries.reserve(registry.m_LiveEntries.size());
            for (const auto& [id, entry] : registry.m_LiveEntries)
            {
                state.m_RegistryEntries.push_back(
                    AuthoringGraphRegistryEntryState{
                        .m_Id = id,
                        .m_Kind = entry.m_Kind,
                        .m_ActorHandle = entry.m_ActorHandle,
                        .m_ComponentHandle = entry.m_ComponentHandle,
                    });
            }
            state.m_Reservations.reserve(registry.m_Reservations.size());
            for (const auto& [id, reservation] : registry.m_Reservations)
            {
                state.m_Reservations.push_back(
                    AuthoringGraphReservationState{
                        .m_Id = id,
                        .m_Kind = reservation.m_Kind,
                        .m_bRestoreInFlight =
                            reservation.m_bRestoreInFlight,
                    });
            }
            state.m_ActorAuthoredOrder = registry.m_ActorAuthoredOrder;
            state.m_GlobalComponentAuthoredOrder =
                registry.m_ComponentAuthoredOrder;

            state.m_Actors.reserve(level.m_ActorCount);
            for (const Level::ActorSlot& slot : level.m_ActorSlots)
            {
                Actor* const actor = slot.m_Actor.Get();
                if (actor == nullptr)
                {
                    continue;
                }
                AuthoringGraphActorState actorState;
                actorState.m_Actor = actor;
                actorState.m_Id = actor->m_SceneObjectId;
                actorState.m_ComponentCount = actor->m_ComponentCount;
                actorState.m_NextFreshComponentGeneration =
                    actor->m_NextFreshComponentGeneration;
                actorState.m_Root = actor->m_RootComponent;
                actorState.m_FreeComponentSlots = actor->m_FreeComponentSlots;
                actorState.m_ComponentAuthoredOrder =
                    actor->m_ComponentAuthoredOrder;
                actorState.m_ComponentSlotGenerations.reserve(
                    actor->m_ComponentSlots.size());
                for (const Actor::ComponentSlot& componentSlot
                    : actor->m_ComponentSlots)
                {
                    actorState.m_ComponentSlotGenerations.push_back(
                        componentSlot.m_Generation);
                    ActorComponent* const component =
                        componentSlot.m_Component.Get();
                    if (component == nullptr)
                    {
                        continue;
                    }
                    AuthoringGraphComponentState componentState;
                    componentState.m_Component = component;
                    componentState.m_Owner = component->m_Owner;
                    componentState.m_Id = component->m_SceneObjectId;
                    componentState.m_SceneComponent =
                        dynamic_cast<SceneComponent*>(component);
                    if (componentState.m_SceneComponent != nullptr)
                    {
                        componentState.m_Parent =
                            componentState.m_SceneComponent->m_Parent;
                        componentState.m_Children =
                            componentState.m_SceneComponent->m_Children;
                    }
                    state.m_Components.push_back(std::move(componentState));
                }
                state.m_Actors.push_back(std::move(actorState));
            }
            return state;
        }

        static void RestoreAuthoringGraphState(
            World& world,
            const AuthoringGraphState& state)
        {
            Level& level = world.m_PersistentLevel;
            SceneObjectRegistry& registry = world.m_SceneObjectRegistry;
            level.m_ActorCount = state.m_ActorCount;
            level.m_NextFreshActorGeneration =
                state.m_NextFreshActorGeneration;
            level.m_FreeActorSlots = state.m_FreeActorSlots;
            for (std::size_t index = 0;
                 index < state.m_LevelSlotGenerations.size();
                 ++index)
            {
                level.m_ActorSlots[index].m_Generation =
                    state.m_LevelSlotGenerations[index];
            }

            registry.m_LiveEntries.clear();
            for (const AuthoringGraphRegistryEntryState& expected
                : state.m_RegistryEntries)
            {
                registry.m_LiveEntries.try_emplace(
                    expected.m_Id,
                    SceneObjectRegistry::Entry{
                        .m_Kind = expected.m_Kind,
                        .m_ActorHandle = expected.m_ActorHandle,
                        .m_ComponentHandle = expected.m_ComponentHandle,
                    });
            }
            registry.m_Reservations.clear();
            for (const AuthoringGraphReservationState& expected
                : state.m_Reservations)
            {
                registry.m_Reservations.try_emplace(
                    expected.m_Id,
                    SceneObjectRegistry::Reservation{
                        .m_Kind = expected.m_Kind,
                        .m_bRestoreInFlight =
                            expected.m_bRestoreInFlight,
                    });
            }
            registry.m_ActorAuthoredOrder = state.m_ActorAuthoredOrder;
            registry.m_ComponentAuthoredOrder =
                state.m_GlobalComponentAuthoredOrder;

            for (const AuthoringGraphActorState& expected : state.m_Actors)
            {
                Actor& actor = *expected.m_Actor;
                actor.m_SceneObjectId = expected.m_Id;
                actor.m_ComponentCount = expected.m_ComponentCount;
                actor.m_NextFreshComponentGeneration =
                    expected.m_NextFreshComponentGeneration;
                actor.m_RootComponent = expected.m_Root;
                actor.m_FreeComponentSlots = expected.m_FreeComponentSlots;
                actor.m_ComponentAuthoredOrder =
                    expected.m_ComponentAuthoredOrder;
                for (std::size_t index = 0;
                     index < expected.m_ComponentSlotGenerations.size();
                     ++index)
                {
                    actor.m_ComponentSlots[index].m_Generation =
                        expected.m_ComponentSlotGenerations[index];
                }
            }
            for (const AuthoringGraphComponentState& expected
                : state.m_Components)
            {
                expected.m_Component->m_Owner = expected.m_Owner;
                expected.m_Component->m_SceneObjectId = expected.m_Id;
                if (expected.m_SceneComponent != nullptr)
                {
                    expected.m_SceneComponent->m_Parent = expected.m_Parent;
                    expected.m_SceneComponent->m_Children =
                        expected.m_Children;
                }
            }
        }

        static void CorruptAuthoringGraph(
            World& world,
            AuthoringGraphCorruption corruption)
        {
            Level& level = world.m_PersistentLevel;
            SceneObjectRegistry& registry = world.m_SceneObjectRegistry;
            Actor* graphActor = nullptr;
            Actor* otherActor = nullptr;
            for (Level::ActorSlot& slot : level.m_ActorSlots)
            {
                Actor* const actor = slot.m_Actor.Get();
                if (actor == nullptr)
                {
                    continue;
                }
                if (actor->m_ComponentCount >= 5 && graphActor == nullptr)
                {
                    graphActor = actor;
                }
                else if (otherActor == nullptr)
                {
                    otherActor = actor;
                }
            }
            if (graphActor == nullptr)
            {
                return;
            }
            if (otherActor == nullptr)
            {
                for (Level::ActorSlot& slot : level.m_ActorSlots)
                {
                    if (slot.m_Actor.Get() != nullptr
                        && slot.m_Actor.Get() != graphActor)
                    {
                        otherActor = slot.m_Actor.Get();
                        break;
                    }
                }
            }

            const auto resolveAuthoredComponent = [](
                Actor& actor,
                std::size_t authoredIndex) -> ActorComponent*
            {
                if (authoredIndex >= actor.m_ComponentAuthoredOrder.size())
                {
                    return nullptr;
                }
                const ComponentHandle handle =
                    actor.m_ComponentAuthoredOrder[authoredIndex];
                if (!handle.IsValid()
                    || handle.m_Index >= actor.m_ComponentSlots.size())
                {
                    return nullptr;
                }
                Actor::ComponentSlot& slot =
                    actor.m_ComponentSlots[handle.m_Index];
                if (slot.m_Generation != handle.m_Generation)
                {
                    return nullptr;
                }
                return slot.m_Component.Get();
            };
            SceneComponent* const root = dynamic_cast<SceneComponent*>(
                resolveAuthoredComponent(*graphActor, 0));
            SceneComponent* const childA = dynamic_cast<SceneComponent*>(
                resolveAuthoredComponent(*graphActor, 1));
            SceneComponent* const looseA = dynamic_cast<SceneComponent*>(
                resolveAuthoredComponent(*graphActor, 3));
            SceneComponent* const looseB = dynamic_cast<SceneComponent*>(
                resolveAuthoredComponent(*graphActor, 4));

            switch (corruption)
            {
            case AuthoringGraphCorruption::RegistryEntryKind:
                if (!registry.m_LiveEntries.empty())
                {
                    SceneObjectRegistry::Entry& entry =
                        registry.m_LiveEntries.begin()->second;
                    entry.m_Kind = entry.m_Kind == SceneObjectKind::Actor
                        ? SceneObjectKind::Component
                        : SceneObjectKind::Actor;
                }
                break;
            case AuthoringGraphCorruption::ReservationRestoreInFlight:
                if (!registry.m_Reservations.empty())
                {
                    registry.m_Reservations.begin()->second
                        .m_bRestoreInFlight = true;
                }
                break;
            case AuthoringGraphCorruption::ReservationKind:
                if (!registry.m_Reservations.empty())
                {
                    registry.m_Reservations.begin()->second.m_Kind =
                        static_cast<SceneObjectKind>(0xff);
                }
                break;
            case AuthoringGraphCorruption::ReservationLiveOverlap:
                registry.m_Reservations.try_emplace(
                    graphActor->m_SceneObjectId,
                    SceneObjectRegistry::Reservation{
                        .m_Kind = SceneObjectKind::Actor,
                        .m_bRestoreInFlight = false,
                    });
                break;
            case AuthoringGraphCorruption::ActorSlotGeneration:
                level.m_ActorSlots[graphActor->m_Handle.m_Index]
                    .m_Generation = 0;
                break;
            case AuthoringGraphCorruption::ActorFreeDuplicate:
                if (!level.m_FreeActorSlots.empty())
                {
                    level.m_FreeActorSlots.push_back(
                        level.m_FreeActorSlots.front());
                }
                break;
            case AuthoringGraphCorruption::ActorFreeOutOfRange:
                level.m_FreeActorSlots.push_back(
                    static_cast<std::uint32_t>(level.m_ActorSlots.size()));
                break;
            case AuthoringGraphCorruption::ActorFreeOccupied:
                level.m_FreeActorSlots.push_back(graphActor->m_Handle.m_Index);
                break;
            case AuthoringGraphCorruption::ActorNextFreshGeneration:
                level.m_NextFreshActorGeneration = 0;
                break;
            case AuthoringGraphCorruption::ActorCount:
                ++level.m_ActorCount;
                break;
            case AuthoringGraphCorruption::ActorAuthoredOrder:
                if (registry.m_ActorAuthoredOrder.size() >= 2)
                {
                    registry.m_ActorAuthoredOrder[1] =
                        registry.m_ActorAuthoredOrder[0];
                }
                break;
            case AuthoringGraphCorruption::ComponentSlotGeneration:
                graphActor->m_ComponentSlots[
                    graphActor->m_ComponentAuthoredOrder.front().m_Index]
                    .m_Generation = 0;
                break;
            case AuthoringGraphCorruption::ComponentFreeDuplicate:
                if (!graphActor->m_FreeComponentSlots.empty())
                {
                    graphActor->m_FreeComponentSlots.push_back(
                        graphActor->m_FreeComponentSlots.front());
                }
                break;
            case AuthoringGraphCorruption::ComponentFreeOutOfRange:
                graphActor->m_FreeComponentSlots.push_back(
                    static_cast<std::uint32_t>(
                        graphActor->m_ComponentSlots.size()));
                break;
            case AuthoringGraphCorruption::ComponentFreeOccupied:
                graphActor->m_FreeComponentSlots.push_back(
                    graphActor->m_ComponentAuthoredOrder.front().m_Index);
                break;
            case AuthoringGraphCorruption::ComponentNextFreshGeneration:
                graphActor->m_NextFreshComponentGeneration = 0;
                break;
            case AuthoringGraphCorruption::ComponentCount:
                ++graphActor->m_ComponentCount;
                break;
            case AuthoringGraphCorruption::GlobalComponentAuthoredOrder:
                if (registry.m_ComponentAuthoredOrder.size() >= 2)
                {
                    registry.m_ComponentAuthoredOrder[1] =
                        registry.m_ComponentAuthoredOrder[0];
                }
                break;
            case AuthoringGraphCorruption::OwnerComponentAuthoredOrder:
                if (graphActor->m_ComponentAuthoredOrder.size() >= 2)
                {
                    graphActor->m_ComponentAuthoredOrder[1] =
                        graphActor->m_ComponentAuthoredOrder[0];
                }
                break;
            case AuthoringGraphCorruption::ActorId:
                graphActor->m_SceneObjectId = {};
                break;
            case AuthoringGraphCorruption::ComponentId:
                if (root != nullptr)
                {
                    root->m_SceneObjectId = {};
                }
                break;
            case AuthoringGraphCorruption::ComponentOwner:
                if (root != nullptr && otherActor != nullptr)
                {
                    root->m_Owner = otherActor;
                }
                break;
            case AuthoringGraphCorruption::Root:
                graphActor->m_RootComponent = childA;
                break;
            case AuthoringGraphCorruption::ParentWithoutChild:
                if (looseA != nullptr)
                {
                    looseA->m_Parent = root;
                }
                break;
            case AuthoringGraphCorruption::ChildWithoutParent:
                if (root != nullptr && looseA != nullptr)
                {
                    root->m_Children.push_back(looseA);
                }
                break;
            case AuthoringGraphCorruption::DuplicateChild:
                if (root != nullptr && childA != nullptr)
                {
                    root->m_Children.push_back(childA);
                }
                break;
            case AuthoringGraphCorruption::Cycle:
                if (looseA != nullptr && looseB != nullptr)
                {
                    looseA->m_Parent = looseB;
                    looseB->m_Children.push_back(looseA);
                    looseB->m_Parent = looseA;
                    looseA->m_Children.push_back(looseB);
                }
                break;
            }
        }

        [[nodiscard]] static HiddenState CaptureHiddenState(
            const World& world)
        {
            HiddenState state;
            state.m_AuthoringSnapshotIdentity =
                world.m_AuthoringSnapshotIdentity;
            state.m_NextReplacementPermitId =
                world.m_NextReplacementPermitId;
            state.m_ActiveReplacementPermitId =
                world.m_ActiveReplacementPermitId;
            state.m_NextMutationBatchGeneration =
                world.m_NextMutationBatchGeneration;
            state.m_ActiveMutationBatchGeneration =
                world.m_ActiveMutationBatchGeneration;
            state.m_ActiveMutationAuthorizationIdentity =
                world.m_ActiveMutationExternalAuthorizationIdentity;
            state.m_LifecycleMode = world.m_LifecycleMode;
            state.m_ReplacementPhase = static_cast<std::uint8_t>(
                world.m_ReplacementPhase);
            state.m_MutationBatchPhase = static_cast<std::uint8_t>(
                world.m_MutationBatchPhase);
            state.m_bContentsReplacementInProgress =
                world.m_bContentsReplacementInProgress;
            state.m_bReplacementSourceInFlight =
                world.m_bReplacementSourceInFlight;
            state.m_bContentsConsumed = world.m_bContentsConsumed;
            state.m_bLifecycleDispatchSuppressed =
                world.m_bLifecycleDispatchSuppressed;
            state.m_PublicOperationDepth = world.m_PublicOperationDepth;
            state.m_CandidateDiscardDepth = world.m_CandidateDiscardDepth;
            state.m_LifecycleCallbackDepth = world.m_LifecycleCallbackDepth;
            state.m_bProcessingPendingDestroy =
                world.m_bProcessingPendingDestroy;
            state.m_bPendingDestroyFlushRequested =
                world.m_bPendingDestroyFlushRequested;
            state.m_bBeginPlayPending = world.m_bBeginPlayPending;
            state.m_bBeginPlayTraversalActive =
                world.m_bBeginPlayTraversalActive;
            state.m_bEndPlayPending = world.m_bEndPlayPending;
            state.m_bHasBegunPlay = world.m_bHasBegunPlay;
            state.m_bAuthoredMutationDuringActivation =
                world.m_bAuthoredMutationDuringActivation;

            for (const Level::ActorSlot& slot :
                world.m_PersistentLevel.m_ActorSlots)
            {
                const Actor* const actor = slot.m_Actor.Get();
                if (actor == nullptr)
                {
                    continue;
                }
                state.m_Actors.push_back(ActorHiddenState{
                    .m_Actor = actor,
                    .m_bPendingKill = actor->m_bPendingKill,
                    .m_bEndPlayPending = actor->m_bEndPlayPending,
                    .m_bHasBegunPlay = actor->m_bHasBegunPlay,
                    .m_bRegistered = actor->m_bSceneObjectRegistered,
                    .m_bStructuralSeal = actor->m_bMutationBatchStructuralSeal,
                    .m_BatchGeneration = actor->m_MutationBatchGeneration,
                    .m_CandidateAssociation =
                        actor->m_MutationBatchCandidateAssociation,
                    .m_AuthoredWriteDepth =
                        actor->m_MutationBatchAuthoredWriteDepth,
                });
                for (const Actor::ComponentSlot& componentSlot :
                    actor->m_ComponentSlots)
                {
                    const ActorComponent* const component =
                        componentSlot.m_Component.Get();
                    if (component == nullptr)
                    {
                        continue;
                    }
                    state.m_Components.push_back(ComponentHiddenState{
                        .m_Component = component,
                        .m_bActive = component->m_bActive,
                        .m_bRegistered = component->m_bRegistered,
                        .m_bOwnerBegunPlay = component->m_bOwnerBegunPlay,
                        .m_bStructuralSeal =
                            component->m_bMutationBatchStructuralSeal,
                        .m_BatchGeneration =
                            component->m_MutationBatchGeneration,
                        .m_CandidateAssociation =
                            component->m_MutationBatchCandidateAssociation,
                        .m_AuthoredWriteDepth =
                            component->m_MutationBatchAuthoredWriteDepth,
                    });
                }
            }
            return state;
        }

        static void RestoreHiddenState(
            World& world,
            const HiddenState& state) noexcept
        {
            world.m_AuthoringSnapshotIdentity =
                state.m_AuthoringSnapshotIdentity;
            world.m_NextReplacementPermitId =
                state.m_NextReplacementPermitId;
            world.m_ActiveReplacementPermitId =
                state.m_ActiveReplacementPermitId;
            world.m_NextMutationBatchGeneration =
                state.m_NextMutationBatchGeneration;
            world.m_ActiveMutationBatchGeneration =
                state.m_ActiveMutationBatchGeneration;
            world.m_ActiveMutationExternalAuthorizationIdentity =
                state.m_ActiveMutationAuthorizationIdentity;
            world.m_LifecycleMode = state.m_LifecycleMode;
            world.m_ReplacementPhase =
                static_cast<World::ReplacementPhase>(
                    state.m_ReplacementPhase);
            world.m_MutationBatchPhase =
                static_cast<World::MutationBatchPhase>(
                    state.m_MutationBatchPhase);
            world.m_bContentsReplacementInProgress =
                state.m_bContentsReplacementInProgress;
            world.m_bReplacementSourceInFlight =
                state.m_bReplacementSourceInFlight;
            world.m_bContentsConsumed = state.m_bContentsConsumed;
            world.m_bLifecycleDispatchSuppressed =
                state.m_bLifecycleDispatchSuppressed;
            world.m_PublicOperationDepth = state.m_PublicOperationDepth;
            world.m_CandidateDiscardDepth = state.m_CandidateDiscardDepth;
            world.m_LifecycleCallbackDepth =
                state.m_LifecycleCallbackDepth;
            world.m_bProcessingPendingDestroy =
                state.m_bProcessingPendingDestroy;
            world.m_bPendingDestroyFlushRequested =
                state.m_bPendingDestroyFlushRequested;
            world.m_bBeginPlayPending = state.m_bBeginPlayPending;
            world.m_bBeginPlayTraversalActive =
                state.m_bBeginPlayTraversalActive;
            world.m_bEndPlayPending = state.m_bEndPlayPending;
            world.m_bHasBegunPlay = state.m_bHasBegunPlay;
            world.m_bAuthoredMutationDuringActivation =
                state.m_bAuthoredMutationDuringActivation;

            for (Level::ActorSlot& slot :
                world.m_PersistentLevel.m_ActorSlots)
            {
                Actor* const actor = slot.m_Actor.Get();
                if (actor == nullptr)
                {
                    continue;
                }
                for (const ActorHiddenState& expected : state.m_Actors)
                {
                    if (expected.m_Actor != actor)
                    {
                        continue;
                    }
                    actor->m_bPendingKill = expected.m_bPendingKill;
                    actor->m_bEndPlayPending = expected.m_bEndPlayPending;
                    actor->m_bHasBegunPlay = expected.m_bHasBegunPlay;
                    actor->m_bSceneObjectRegistered = expected.m_bRegistered;
                    actor->m_bMutationBatchStructuralSeal =
                        expected.m_bStructuralSeal;
                    actor->m_MutationBatchGeneration =
                        expected.m_BatchGeneration;
                    actor->m_MutationBatchCandidateAssociation =
                        expected.m_CandidateAssociation;
                    actor->m_MutationBatchAuthoredWriteDepth =
                        expected.m_AuthoredWriteDepth;
                    break;
                }
                for (Actor::ComponentSlot& componentSlot :
                    actor->m_ComponentSlots)
                {
                    ActorComponent* const component =
                        componentSlot.m_Component.Get();
                    if (component == nullptr)
                    {
                        continue;
                    }
                    for (const ComponentHiddenState& expected :
                        state.m_Components)
                    {
                        if (expected.m_Component != component)
                        {
                            continue;
                        }
                        component->m_bActive = expected.m_bActive;
                        component->m_bRegistered = expected.m_bRegistered;
                        component->m_bOwnerBegunPlay =
                            expected.m_bOwnerBegunPlay;
                        component->m_bMutationBatchStructuralSeal =
                            expected.m_bStructuralSeal;
                        component->m_MutationBatchGeneration =
                            expected.m_BatchGeneration;
                        component->m_MutationBatchCandidateAssociation =
                            expected.m_CandidateAssociation;
                        component->m_MutationBatchAuthoredWriteDepth =
                            expected.m_AuthoredWriteDepth;
                        break;
                    }
                }
            }
        }

        static void SetLifecycleMode(
            World& world,
            WorldLifecycleMode mode) noexcept
        {
            world.m_LifecycleMode = mode;
        }

        static void SetContentsConsumed(World& world, bool value) noexcept
        {
            world.m_bContentsConsumed = value;
        }

        static void SetReplacementSourceInFlight(
            World& world,
            bool value) noexcept
        {
            world.m_bReplacementSourceInFlight = value;
        }

        static void SetActiveReplacementPermitId(
            World& world,
            std::uint64_t value) noexcept
        {
            world.m_ActiveReplacementPermitId = value;
        }

        static void SetReplacementPhase(
            World& world,
            std::uint8_t value) noexcept
        {
            world.m_ReplacementPhase =
                static_cast<World::ReplacementPhase>(value);
        }

        static void SetMutationBatchPhase(
            World& world,
            std::uint8_t value) noexcept
        {
            world.m_MutationBatchPhase =
                static_cast<World::MutationBatchPhase>(value);
        }

        static void SetLifecycleCallbackDepth(
            World& world,
            std::size_t value) noexcept
        {
            world.m_LifecycleCallbackDepth = value;
        }

        static void SetPublicOperationDepth(
            World& world,
            std::size_t value) noexcept
        {
            world.m_PublicOperationDepth = value;
        }

        static void SetCandidateDiscardDepth(
            World& world,
            std::size_t value) noexcept
        {
            world.m_CandidateDiscardDepth = value;
        }

        static void SetPendingDestroyFlushRequested(
            World& world,
            bool value) noexcept
        {
            world.m_bPendingDestroyFlushRequested = value;
        }

        static void SetActorPendingKill(
            Actor& actor,
            bool value) noexcept
        {
            actor.m_bPendingKill = value;
        }

        static void PoisonDetachedActorShell(
            Actor& actor,
            DetachedActorPoison poison,
            World* world,
            SceneComponent* topology)
        {
            switch (poison)
            {
            case DetachedActorPoison::World:
                actor.m_World = world;
                break;
            case DetachedActorPoison::Handle:
                actor.m_Handle = ActorHandle(0, 1);
                break;
            case DetachedActorPoison::InvalidSceneObjectId:
                actor.m_SceneObjectId = {};
                break;
            case DetachedActorPoison::ComponentSlot:
                actor.m_ComponentSlots.emplace_back();
                break;
            case DetachedActorPoison::FreeComponentSlot:
                actor.m_FreeComponentSlots.push_back(0);
                break;
            case DetachedActorPoison::ComponentAuthoredOrder:
                actor.m_ComponentAuthoredOrder.emplace_back(0, 1);
                break;
            case DetachedActorPoison::ComponentCount:
                actor.m_ComponentCount = 1;
                break;
            case DetachedActorPoison::NextFreshComponentGeneration:
                actor.m_NextFreshComponentGeneration = 2;
                break;
            case DetachedActorPoison::RootComponent:
                actor.m_RootComponent = topology;
                break;
            case DetachedActorPoison::ComponentRemovalBlockDepth:
                actor.m_ComponentRemovalBlockDepth = 1;
                break;
            case DetachedActorPoison::ComponentRemovalInProgressDepth:
                actor.m_ComponentRemovalInProgressDepth = 1;
                break;
            case DetachedActorPoison::RootRemovalWithoutReplacement:
                actor.m_bRootRemovalWithoutReplacementInProgress = true;
                break;
            case DetachedActorPoison::Registered:
                actor.m_bSceneObjectRegistered = true;
                break;
            case DetachedActorPoison::PendingKill:
                actor.m_bPendingKill = true;
                break;
            case DetachedActorPoison::EndPlayPending:
                actor.m_bEndPlayPending = true;
                break;
            case DetachedActorPoison::BegunPlay:
                actor.m_bHasBegunPlay = true;
                break;
            case DetachedActorPoison::StructuralSeal:
                actor.m_bMutationBatchStructuralSeal = true;
                break;
            case DetachedActorPoison::BatchGeneration:
                actor.m_MutationBatchGeneration = 1;
                break;
            case DetachedActorPoison::CandidateAssociation:
                actor.m_MutationBatchCandidateAssociation = 1;
                break;
            case DetachedActorPoison::AuthoredWriteDepth:
                actor.m_MutationBatchAuthoredWriteDepth = 1;
                break;
            }
        }

        static void PoisonDetachedComponentShell(
            ActorComponent& component,
            DetachedComponentPoison poison,
            Actor* owner,
            SceneComponent* topology)
        {
            switch (poison)
            {
            case DetachedComponentPoison::Owner:
                component.m_Owner = owner;
                break;
            case DetachedComponentPoison::Handle:
                component.m_Handle = ComponentHandle(0, 1);
                break;
            case DetachedComponentPoison::InvalidSceneObjectId:
                component.m_SceneObjectId = {};
                break;
            case DetachedComponentPoison::Registered:
                component.m_bRegistered = true;
                break;
            case DetachedComponentPoison::OwnerBegunPlay:
                component.m_bOwnerBegunPlay = true;
                break;
            case DetachedComponentPoison::StructuralSeal:
                component.m_bMutationBatchStructuralSeal = true;
                break;
            case DetachedComponentPoison::BatchGeneration:
                component.m_MutationBatchGeneration = 1;
                break;
            case DetachedComponentPoison::CandidateAssociation:
                component.m_MutationBatchCandidateAssociation = 1;
                break;
            case DetachedComponentPoison::AuthoredWriteDepth:
                component.m_MutationBatchAuthoredWriteDepth = 1;
                break;
            case DetachedComponentPoison::Parent:
                if (auto* scene = dynamic_cast<SceneComponent*>(&component))
                {
                    scene->m_Parent = topology;
                }
                break;
            case DetachedComponentPoison::Child:
                if (auto* scene = dynamic_cast<SceneComponent*>(&component))
                {
                    scene->m_Children.push_back(topology);
                }
                break;
            }
        }

        static void SetActorEndPlayPending(
            Actor& actor,
            bool value) noexcept
        {
            actor.m_bEndPlayPending = value;
        }

        static void SetActorAuthoredWriteDepth(
            Actor& actor,
            std::size_t value) noexcept
        {
            actor.m_MutationBatchAuthoredWriteDepth = value;
        }

        static void SetComponentRegistered(
            ActorComponent& component,
            bool value) noexcept
        {
            component.m_bRegistered = value;
        }

        static void SetNextMutationBatchGeneration(
            World& world,
            std::uint64_t value) noexcept
        {
            world.m_NextMutationBatchGeneration = value;
        }

        static void SetNextFreshActorGeneration(
            World& world,
            std::uint32_t value) noexcept
        {
            world.m_PersistentLevel.m_NextFreshActorGeneration = value;
        }

        static void ReverseFreeActorSlots(World& world) noexcept
        {
            std::vector<std::uint32_t>& slots =
                world.m_PersistentLevel.m_FreeActorSlots;
            for (std::size_t first = 0, last = slots.size();
                 first < last && first < --last;
                 ++first)
            {
                const std::uint32_t value = slots[first];
                slots[first] = slots[last];
                slots[last] = value;
            }
        }

        static void SetReservationKind(
            World& world,
            SceneObjectId id,
            SceneObjectKind kind)
        {
            world.m_SceneObjectRegistry.m_Reservations.at(id).m_Kind = kind;
        }

        static void SetReservationRestoreInFlight(
            World& world,
            SceneObjectId id,
            bool value)
        {
            world.m_SceneObjectRegistry.m_Reservations.at(id)
                .m_bRestoreInFlight = value;
        }
    };
}
