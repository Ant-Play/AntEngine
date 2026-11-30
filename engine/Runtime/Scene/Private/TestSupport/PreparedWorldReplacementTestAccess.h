#pragma once

#include "Actor.h"
#include "ActorComponent.h"
#include "Level.h"
#include "SceneComponent.h"
#include "SceneObjectRegistry.h"
#include "World.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    // Runtime-owned definition for the narrow prepared-replacement corruption
    // and exact-state probes. Keeping the sole definition here prevents tests
    // or other consumers from defining a same-named friend access class.
    class PreparedWorldReplacementTestAccess final
    {
    public:
        struct SlotFingerprint final
        {
            std::uint32_t m_Index = 0;
            std::uint32_t m_Generation = 0;
            bool m_bOccupied = false;

            bool operator==(const SlotFingerprint&) const = default;
        };

        struct RegistryEntryFingerprint final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            ActorHandle m_ActorHandle;
            ComponentHandle m_ComponentHandle;

            bool operator==(const RegistryEntryFingerprint&) const = default;
        };

        struct ReservationFingerprint final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            bool m_bRestoreInFlight = false;

            bool operator==(const ReservationFingerprint&) const = default;
        };

        struct SceneHierarchyFingerprint final
        {
            SceneComponent* m_Component = nullptr;
            SceneComponent* m_Parent = nullptr;
            std::vector<SceneComponent*> m_Children;

            bool operator==(const SceneHierarchyFingerprint&) const = default;
        };

        struct ComponentAllocatorFingerprint final
        {
            ActorHandle m_ActorHandle;
            std::vector<SlotFingerprint> m_Slots;
            std::vector<std::uint32_t> m_FreeSlots;
            std::vector<ComponentHandle> m_AuthoredOrder;
            std::size_t m_ComponentCount = 0;
            std::uint32_t m_NextFreshGeneration = 0;
            const SceneComponent* m_RootComponent = nullptr;
            std::vector<SceneHierarchyFingerprint> m_Hierarchy;

            bool operator==(
                const ComponentAllocatorFingerprint&) const = default;
        };

        struct WorldInternalFingerprint final
        {
            std::vector<SlotFingerprint> m_ActorSlots;
            std::vector<std::uint32_t> m_FreeActorSlots;
            std::size_t m_ActorCount = 0;
            std::uint32_t m_NextFreshActorGeneration = 0;
            std::vector<ComponentAllocatorFingerprint> m_ComponentAllocators;
            std::vector<RegistryEntryFingerprint> m_LiveEntries;
            std::vector<ReservationFingerprint> m_Reservations;
            std::vector<SceneObjectId> m_ActorAuthoredOrder;
            std::vector<SceneObjectId> m_ComponentAuthoredOrder;
            const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
            const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
            std::uint64_t m_MutationRevision = 0;
            std::uint64_t m_NextReplacementPermitId = 0;
            std::uint64_t m_ActiveReplacementPermitId = 0;
            WorldLifecycleMode m_LifecycleMode = WorldLifecycleMode::Immediate;
            std::uint8_t m_ReplacementPhase = 0;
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

            bool operator==(const WorldInternalFingerprint&) const = default;
        };

        [[nodiscard]] static WorldInternalFingerprint
        CaptureWorldInternalFingerprint(const World& world)
        {
            WorldInternalFingerprint fingerprint{
                .m_ActorCount = world.m_PersistentLevel.m_ActorCount,
                .m_NextFreshActorGeneration =
                    world.m_PersistentLevel.m_NextFreshActorGeneration,
                .m_TypeRegistry = world.m_TypeRegistry,
                .m_ActorTypeCatalog = world.m_ActorTypeCatalog,
                .m_MutationRevision = world.m_MutationRevision,
                .m_NextReplacementPermitId =
                    world.m_NextReplacementPermitId,
                .m_ActiveReplacementPermitId =
                    world.m_ActiveReplacementPermitId,
                .m_LifecycleMode = world.m_LifecycleMode,
                .m_ReplacementPhase = static_cast<std::uint8_t>(
                    world.m_ReplacementPhase),
                .m_bContentsReplacementInProgress =
                    world.m_bContentsReplacementInProgress,
                .m_bReplacementSourceInFlight =
                    world.m_bReplacementSourceInFlight,
                .m_bContentsConsumed = world.m_bContentsConsumed,
                .m_bLifecycleDispatchSuppressed =
                    world.m_bLifecycleDispatchSuppressed,
                .m_PublicOperationDepth = world.m_PublicOperationDepth,
                .m_CandidateDiscardDepth = world.m_CandidateDiscardDepth,
                .m_LifecycleCallbackDepth = world.m_LifecycleCallbackDepth,
                .m_bProcessingPendingDestroy =
                    world.m_bProcessingPendingDestroy,
                .m_bPendingDestroyFlushRequested =
                    world.m_bPendingDestroyFlushRequested,
                .m_bBeginPlayPending = world.m_bBeginPlayPending,
                .m_bBeginPlayTraversalActive =
                    world.m_bBeginPlayTraversalActive,
                .m_bEndPlayPending = world.m_bEndPlayPending,
                .m_bHasBegunPlay = world.m_bHasBegunPlay,
                .m_bAuthoredMutationDuringActivation =
                    world.m_bAuthoredMutationDuringActivation,
            };

            const Level& level = world.m_PersistentLevel;
            fingerprint.m_ActorSlots.reserve(level.m_ActorSlots.size());
            fingerprint.m_ComponentAllocators.reserve(level.m_ActorCount);
            for (std::size_t actorSlotIndex = 0;
                 actorSlotIndex < level.m_ActorSlots.size();
                 ++actorSlotIndex)
            {
                const Level::ActorSlot& actorSlot =
                    level.m_ActorSlots[actorSlotIndex];
                fingerprint.m_ActorSlots.push_back(SlotFingerprint{
                    .m_Index = static_cast<std::uint32_t>(actorSlotIndex),
                    .m_Generation = actorSlot.m_Generation,
                    .m_bOccupied = actorSlot.m_Actor != nullptr,
                });
                if (actorSlot.m_Actor == nullptr)
                {
                    continue;
                }

                const Actor& actor = *actorSlot.m_Actor;
                ComponentAllocatorFingerprint componentAllocator{
                    .m_ActorHandle = actor.m_Handle,
                    .m_FreeSlots = actor.m_FreeComponentSlots,
                    .m_AuthoredOrder = actor.m_ComponentAuthoredOrder,
                    .m_ComponentCount = actor.m_ComponentCount,
                    .m_NextFreshGeneration =
                        actor.m_NextFreshComponentGeneration,
                    .m_RootComponent = actor.m_RootComponent,
                };
                componentAllocator.m_Slots.reserve(
                    actor.m_ComponentSlots.size());
                for (std::size_t componentSlotIndex = 0;
                     componentSlotIndex < actor.m_ComponentSlots.size();
                     ++componentSlotIndex)
                {
                    const Actor::ComponentSlot& componentSlot =
                        actor.m_ComponentSlots[componentSlotIndex];
                    componentAllocator.m_Slots.push_back(SlotFingerprint{
                        .m_Index = static_cast<std::uint32_t>(
                            componentSlotIndex),
                        .m_Generation = componentSlot.m_Generation,
                        .m_bOccupied = componentSlot.m_Component != nullptr,
                    });
                    auto* sceneComponent =
                        dynamic_cast<SceneComponent*>(
                            componentSlot.m_Component.get());
                    if (sceneComponent != nullptr)
                    {
                        componentAllocator.m_Hierarchy.push_back(
                            SceneHierarchyFingerprint{
                                .m_Component = sceneComponent,
                                .m_Parent = sceneComponent->m_Parent,
                                .m_Children = sceneComponent->m_Children,
                            });
                    }
                }
                fingerprint.m_ComponentAllocators.push_back(
                    std::move(componentAllocator));
            }
            fingerprint.m_FreeActorSlots = level.m_FreeActorSlots;

            const SceneObjectRegistry& registry = world.m_SceneObjectRegistry;
            fingerprint.m_LiveEntries.reserve(registry.m_LiveEntries.size());
            for (const auto& [id, entry] : registry.m_LiveEntries)
            {
                fingerprint.m_LiveEntries.push_back(RegistryEntryFingerprint{
                    .m_Id = id,
                    .m_Kind = entry.m_Kind,
                    .m_ActorHandle = entry.m_ActorHandle,
                    .m_ComponentHandle = entry.m_ComponentHandle,
                });
            }
            fingerprint.m_Reservations.reserve(registry.m_Reservations.size());
            for (const auto& [id, reservation] : registry.m_Reservations)
            {
                fingerprint.m_Reservations.push_back(ReservationFingerprint{
                    .m_Id = id,
                    .m_Kind = reservation.m_Kind,
                    .m_bRestoreInFlight = reservation.m_bRestoreInFlight,
                });
            }
            fingerprint.m_ActorAuthoredOrder = registry.m_ActorAuthoredOrder;
            fingerprint.m_ComponentAuthoredOrder =
                registry.m_ComponentAuthoredOrder;
            return fingerprint;
        }

        static void SetActorId(Actor& actor, SceneObjectId id) noexcept
        {
            actor.m_SceneObjectId = id;
        }

        static void SetComponentId(
            ActorComponent& component,
            SceneObjectId id) noexcept
        {
            component.m_SceneObjectId = id;
        }

        static void RemoveLiveEntry(World& world, SceneObjectId id) noexcept
        {
            world.m_SceneObjectRegistry.m_LiveEntries.erase(id);
        }

        static void RestoreActorEntry(World& world, const Actor& actor)
        {
            world.m_SceneObjectRegistry.m_LiveEntries.emplace(
                actor.GetSceneObjectId(),
                SceneObjectRegistry::Entry{
                    .m_Kind = SceneObjectKind::Actor,
                    .m_ActorHandle = actor.GetHandle(),
                });
        }

        static SceneObjectId AddExtraActorEntry(
            World& world,
            ActorHandle handle)
        {
            const SceneObjectId id = SceneObjectId::Create(
                Ant::Guid::NewGuid()).GetValue();
            world.m_SceneObjectRegistry.m_LiveEntries.emplace(
                id,
                SceneObjectRegistry::Entry{
                    .m_Kind = SceneObjectKind::Actor,
                    .m_ActorHandle = handle,
                });
            return id;
        }

        static void SetRegistryActorHandle(
            World& world,
            SceneObjectId id,
            ActorHandle handle)
        {
            world.m_SceneObjectRegistry.m_LiveEntries.at(id).m_ActorHandle =
                handle;
        }

        static void PushActorAuthoredId(World& world, SceneObjectId id)
        {
            world.m_SceneObjectRegistry.m_ActorAuthoredOrder.push_back(id);
        }

        static void PopActorAuthoredId(World& world) noexcept
        {
            world.m_SceneObjectRegistry.m_ActorAuthoredOrder.pop_back();
        }

        static void PushComponentAuthoredId(World& world, SceneObjectId id)
        {
            world.m_SceneObjectRegistry.m_ComponentAuthoredOrder.push_back(id);
        }

        static void PopComponentAuthoredId(World& world) noexcept
        {
            world.m_SceneObjectRegistry.m_ComponentAuthoredOrder.pop_back();
        }

        static void PushActorComponentHandle(
            Actor& actor,
            ComponentHandle handle)
        {
            actor.m_ComponentAuthoredOrder.push_back(handle);
        }

        static void PopActorComponentHandle(Actor& actor) noexcept
        {
            actor.m_ComponentAuthoredOrder.pop_back();
        }

        static void SwapActorComponentAuthoredOrder(
            Actor& actor,
            std::size_t left,
            std::size_t right) noexcept
        {
            std::swap(
                actor.m_ComponentAuthoredOrder[left],
                actor.m_ComponentAuthoredOrder[right]);
        }

        static void SetActorComponentCount(
            Actor& actor,
            std::size_t count) noexcept
        {
            actor.m_ComponentCount = count;
        }

        static void PushFreeComponentSlot(
            Actor& actor,
            std::uint32_t slotIndex)
        {
            actor.m_FreeComponentSlots.push_back(slotIndex);
        }

        static void PopFreeComponentSlot(Actor& actor) noexcept
        {
            actor.m_FreeComponentSlots.pop_back();
        }

        static void SetReservationRestoreInFlight(
            World& world,
            SceneObjectId id,
            bool value)
        {
            world.m_SceneObjectRegistry.m_Reservations.at(id)
                .m_bRestoreInFlight = value;
        }

        static void SetReservationKind(
            World& world,
            SceneObjectId id,
            SceneObjectKind kind)
        {
            world.m_SceneObjectRegistry.m_Reservations.at(id).m_Kind = kind;
        }

        static void SetRoot(Actor& actor, SceneComponent* root) noexcept
        {
            actor.m_RootComponent = root;
        }

        static void SetParent(
            SceneComponent& child,
            SceneComponent* parent) noexcept
        {
            child.m_Parent = parent;
        }

        static void AddChild(
            SceneComponent& parent,
            SceneComponent& child)
        {
            parent.m_Children.push_back(&child);
        }

        static void RemoveChild(
            SceneComponent& parent,
            SceneComponent& child) noexcept
        {
            const auto found = std::find(
                parent.m_Children.begin(),
                parent.m_Children.end(),
                &child);
            if (found != parent.m_Children.end())
            {
                parent.m_Children.erase(found);
            }
        }

        [[nodiscard]] static std::size_t GetAttachChildCapacity(
            const SceneComponent& component) noexcept
        {
            return component.m_Children.capacity();
        }

        static void SetDestinationReplacementInProgress(
            World& world,
            bool value) noexcept
        {
            world.m_bContentsReplacementInProgress = value;
        }

        static void SetLifecycleCallbackDepth(
            World& world,
            std::size_t value) noexcept
        {
            world.m_LifecycleCallbackDepth = value;
        }

        static void SetLifecycleRetirement(
            World& world,
            bool value) noexcept
        {
            world.m_bLifecycleDispatchSuppressed = value;
        }

        static void SetSourceInFlight(World& world, bool value) noexcept
        {
            world.m_bReplacementSourceInFlight = value;
        }

        [[nodiscard]] static std::size_t GetPublicOperationDepth(
            const World& world) noexcept
        {
            return world.m_PublicOperationDepth;
        }

        [[nodiscard]] static std::uint8_t GetReplacementPhase(
            const World& world) noexcept
        {
            return static_cast<std::uint8_t>(world.m_ReplacementPhase);
        }

        [[nodiscard]] static std::size_t GetActorSlotCount(
            const World& world) noexcept
        {
            return world.m_PersistentLevel.m_ActorSlots.size();
        }

        [[nodiscard]] static std::size_t GetActorSlotCapacity(
            const World& world) noexcept
        {
            return world.m_PersistentLevel.m_ActorSlots.capacity();
        }

        [[nodiscard]] static std::uint32_t GetActorSlotGeneration(
            const World& world,
            std::size_t slotIndex) noexcept
        {
            return world.m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation;
        }

        static void SetActorSlotGeneration(
            World& world,
            std::size_t slotIndex,
            std::uint32_t generation) noexcept
        {
            world.m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation =
                generation;
        }

        static void SetLiveActorSlotGeneration(
            World& world,
            std::size_t slotIndex,
            std::uint32_t generation) noexcept
        {
            Level::ActorSlot& slot =
                world.m_PersistentLevel.m_ActorSlots[slotIndex];
            Actor* const actor = slot.m_Actor.get();
            if (actor == nullptr)
            {
                slot.m_Generation = generation;
                return;
            }

            const ActorHandle previousHandle = actor->GetHandle();
            const ActorHandle replacementHandle(
                static_cast<std::uint32_t>(slotIndex),
                generation);
            slot.m_Generation = generation;
            world.m_SceneObjectRegistry.RemapActorHandle(
                previousHandle,
                replacementHandle);
            actor->SetWorldAndHandle(&world, replacementHandle);
        }

        [[nodiscard]] static std::uint32_t GetNextFreshActorGeneration(
            const World& world) noexcept
        {
            return world.m_PersistentLevel.m_NextFreshActorGeneration;
        }

        static void SetNextReplacementPermitId(
            World& world,
            std::uint64_t value) noexcept
        {
            world.m_NextReplacementPermitId = value;
        }

        [[nodiscard]] static std::uint64_t GetActiveReplacementPermitId(
            const World& world) noexcept
        {
            return world.m_ActiveReplacementPermitId;
        }

        [[nodiscard]] static bool TryReleaseReplacementPermitGate(
            World& world,
            std::uint64_t expectedPermitId) noexcept
        {
            return world.TryReleasePermitGate(expectedPermitId);
        }
    };
}
