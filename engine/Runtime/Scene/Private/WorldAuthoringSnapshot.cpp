#include "WorldAuthoringSnapshot.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "ActorTypeCatalog.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <new>
#include <typeindex>
#include <utility>

namespace Ant::Scene
{
    class WorldAuthoringSnapshot::State final
    {
    public:
        struct LevelActorSlotFact final
        {
            const Actor* m_Object = nullptr;
            std::uint32_t m_Generation = 0;
        };

        struct ComponentSlotFact final
        {
            const ActorComponent* m_Object = nullptr;
            std::uint32_t m_Generation = 0;
        };

        struct RegistryEntryFact final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            ActorHandle m_ActorHandle;
            ComponentHandle m_ComponentHandle;
        };

        struct ReservationFact final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            bool m_bRestoreInFlight = false;
        };

        struct ActorGraphFact final
        {
            ActorGraphFact()
                : m_ComponentSlots(std::size_t{0})
                , m_FreeComponentSlots(std::size_t{0})
                , m_ComponentAuthoredOrder(std::size_t{0})
            {
            }

            const Actor* m_Object = nullptr;
            const ActorTypeDescriptor* m_TypeDescriptor = nullptr;
            SceneObjectId m_Id;
            ActorHandle m_Handle;
            const SceneComponent* m_Root = nullptr;
            std::vector<ComponentSlotFact> m_ComponentSlots;
            std::vector<std::uint32_t> m_FreeComponentSlots;
            std::vector<ComponentHandle> m_ComponentAuthoredOrder;
            std::size_t m_ComponentCount = 0;
            std::uint32_t m_NextFreshComponentGeneration = 0;
            std::size_t m_ComponentRemovalBlockDepth = 0;
            std::size_t m_ComponentRemovalInProgressDepth = 0;
            bool m_bRootRemovalWithoutReplacementInProgress = false;
            bool m_bSceneObjectRegistered = false;
            bool m_bPendingKill = false;
            bool m_bEndPlayPending = false;
            bool m_bHasBegunPlay = false;
            bool m_bMutationBatchStructuralSeal = false;
            std::uint64_t m_MutationBatchGeneration = 0;
            std::uint64_t m_MutationBatchCandidateAssociation = 0;
            std::size_t m_MutationBatchAuthoredWriteDepth = 0;
        };

        struct ComponentGraphFact final
        {
            ComponentGraphFact()
                : m_Children(std::size_t{0})
            {
            }

            const ActorComponent* m_Object = nullptr;
            const SceneComponentTypeDescriptor* m_TypeDescriptor = nullptr;
            const Actor* m_Owner = nullptr;
            const SceneComponent* m_Parent = nullptr;
            std::vector<const SceneComponent*> m_Children;
            SceneObjectId m_Id;
            ComponentHandle m_Handle;
            bool m_bActive = false;
            bool m_bRegistered = false;
            bool m_bOwnerBegunPlay = false;
            bool m_bMutationBatchStructuralSeal = false;
            std::uint64_t m_MutationBatchGeneration = 0;
            std::uint64_t m_MutationBatchCandidateAssociation = 0;
            std::size_t m_MutationBatchAuthoredWriteDepth = 0;
        };

        State()
            : m_LevelActorSlots(std::size_t{0})
            , m_FreeActorSlots(std::size_t{0})
            , m_RegistryEntries(std::size_t{0})
            , m_Reservations(std::size_t{0})
            , m_ActorGraph(std::size_t{0})
            , m_ComponentGraph(std::size_t{0})
            , m_Actors(std::size_t{0})
            , m_Components(std::size_t{0})
            , m_GlobalComponentOrder(std::size_t{0})
        {
        }

        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
        const World* m_World = nullptr;
        std::uint64_t m_WorldIdentity = 0;
        std::uint64_t m_CapturedRevision = 0;
        std::uint64_t m_NextReplacementPermitId = 0;
        std::uint64_t m_ActiveReplacementPermitId = 0;
        std::uint64_t m_NextMutationBatchGeneration = 0;
        std::uint64_t m_ActiveMutationBatchGeneration = 0;
        std::uint64_t m_ActiveMutationExternalAuthorizationIdentity = 0;
        std::size_t m_PublicOperationDepth = 0;
        std::size_t m_CandidateDiscardDepth = 0;
        std::size_t m_LifecycleCallbackDepth = 0;
        std::uint8_t m_LifecycleMode = 0;
        std::uint8_t m_ReplacementPhase = 0;
        std::uint8_t m_MutationBatchPhase = 0;
        bool m_bContentsReplacementInProgress = false;
        bool m_bReplacementSourceInFlight = false;
        bool m_bContentsConsumed = false;
        bool m_bLifecycleDispatchSuppressed = false;
        bool m_bProcessingPendingDestroy = false;
        bool m_bPendingDestroyFlushRequested = false;
        bool m_bBeginPlayPending = false;
        bool m_bBeginPlayTraversalActive = false;
        bool m_bEndPlayPending = false;
        bool m_bHasBegunPlay = false;
        bool m_bAuthoredMutationDuringActivation = false;
        std::size_t m_ActorCount = 0;
        std::uint32_t m_NextFreshActorGeneration = 0;
        std::vector<LevelActorSlotFact> m_LevelActorSlots;
        std::vector<std::uint32_t> m_FreeActorSlots;
        std::vector<RegistryEntryFact> m_RegistryEntries;
        std::vector<ReservationFact> m_Reservations;
        std::vector<ActorGraphFact> m_ActorGraph;
        std::vector<ComponentGraphFact> m_ComponentGraph;
        std::vector<WorldAuthoringSnapshotActor> m_Actors;
        std::vector<WorldAuthoringSnapshotComponent> m_Components;
        std::vector<SceneObjectId> m_GlobalComponentOrder;
    };

    WorldAuthoringSnapshot::WorldAuthoringSnapshot(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    WorldAuthoringSnapshot::WorldAuthoringSnapshot(
        WorldAuthoringSnapshot&&) noexcept = default;

    WorldAuthoringSnapshot& WorldAuthoringSnapshot::operator=(
        WorldAuthoringSnapshot&&) noexcept = default;

    WorldAuthoringSnapshot::~WorldAuthoringSnapshot() noexcept = default;

    std::uint64_t WorldAuthoringSnapshot::GetCapturedRevision() const noexcept
    {
        return m_State != nullptr ? m_State->m_CapturedRevision : 0;
    }

    const Ant::Reflection::TypeRegistry*
    WorldAuthoringSnapshot::GetTypeRegistry() const noexcept
    {
        return m_State != nullptr ? m_State->m_TypeRegistry : nullptr;
    }

    const ActorTypeCatalog*
    WorldAuthoringSnapshot::GetActorTypeCatalog() const noexcept
    {
        return m_State != nullptr ? m_State->m_ActorTypeCatalog : nullptr;
    }

    std::span<const WorldAuthoringSnapshotActor>
    WorldAuthoringSnapshot::GetActors() const noexcept
    {
        return m_State != nullptr
            ? std::span<const WorldAuthoringSnapshotActor>(m_State->m_Actors)
            : std::span<const WorldAuthoringSnapshotActor>{};
    }

    std::span<const WorldAuthoringSnapshotComponent>
    WorldAuthoringSnapshot::GetComponents() const noexcept
    {
        return m_State != nullptr
            ? std::span<const WorldAuthoringSnapshotComponent>(
                m_State->m_Components)
            : std::span<const WorldAuthoringSnapshotComponent>{};
    }

    std::span<const SceneObjectId>
    WorldAuthoringSnapshot::GetGlobalComponentOrder() const noexcept
    {
        return m_State != nullptr
            ? std::span<const SceneObjectId>(m_State->m_GlobalComponentOrder)
            : std::span<const SceneObjectId>{};
    }

    bool WorldAuthoringSnapshot::CaptureGraph(
        const World& world,
        State& state)
    {
        const auto freeEntryCount = [](
            const std::vector<std::uint32_t>& freeEntries,
            std::size_t slotIndex) noexcept
        {
            return static_cast<std::size_t>(std::count(
                freeEntries.begin(),
                freeEntries.end(),
                static_cast<std::uint32_t>(slotIndex)));
        };

        if (world.m_PersistentLevel.m_ActorCount
                != world.m_PersistentLevel.GetActorCount()
            || world.m_PersistentLevel.m_NextFreshActorGeneration == 0)
        {
            return false;
        }

        state.m_ActorCount = world.m_PersistentLevel.m_ActorCount;
        state.m_NextFreshActorGeneration =
            world.m_PersistentLevel.m_NextFreshActorGeneration;
        state.m_FreeActorSlots = world.m_PersistentLevel.m_FreeActorSlots;
        state.m_LevelActorSlots.resize(
            world.m_PersistentLevel.m_ActorSlots.size());
        std::size_t liveActorSlots = 0;
        for (std::size_t index = 0;
             index < world.m_PersistentLevel.m_ActorSlots.size();
             ++index)
        {
            const Level::ActorSlot& slot =
                world.m_PersistentLevel.m_ActorSlots[index];
            if (slot.m_Generation == 0)
            {
                return false;
            }
            const std::size_t freeCount = freeEntryCount(
                world.m_PersistentLevel.m_FreeActorSlots,
                index);
            if ((slot.m_Actor == nullptr && freeCount != 1)
                || (slot.m_Actor != nullptr && freeCount != 0))
            {
                return false;
            }
            state.m_LevelActorSlots[index] = State::LevelActorSlotFact{
                .m_Object = slot.m_Actor.get(),
                .m_Generation = slot.m_Generation,
            };
            liveActorSlots += slot.m_Actor != nullptr ? 1 : 0;
        }
        if (liveActorSlots != state.m_ActorCount
            || world.m_PersistentLevel.m_ActorSlots.size()
                != liveActorSlots
                    + world.m_PersistentLevel.m_FreeActorSlots.size())
        {
            return false;
        }

        const SceneObjectRegistry& registry = world.m_SceneObjectRegistry;
        state.m_RegistryEntries.resize(registry.m_LiveEntries.size());
        std::size_t registryIndex = 0;
        for (const auto& [id, entry] : registry.m_LiveEntries)
        {
            if (!id.IsValid())
            {
                return false;
            }
            state.m_RegistryEntries[registryIndex++] =
                State::RegistryEntryFact{
                    .m_Id = id,
                    .m_Kind = entry.m_Kind,
                    .m_ActorHandle = entry.m_ActorHandle,
                    .m_ComponentHandle = entry.m_ComponentHandle,
                };
        }
        state.m_Reservations.resize(registry.m_Reservations.size());
        std::size_t reservationIndex = 0;
        for (const auto& [id, reservation] : registry.m_Reservations)
        {
            if (!id.IsValid()
                || registry.m_LiveEntries.find(id)
                    != registry.m_LiveEntries.end()
                || (reservation.m_Kind != SceneObjectKind::Actor
                    && reservation.m_Kind != SceneObjectKind::Component)
                || reservation.m_bRestoreInFlight)
            {
                return false;
            }
            state.m_Reservations[reservationIndex++] = State::ReservationFact{
                .m_Id = id,
                .m_Kind = reservation.m_Kind,
                .m_bRestoreInFlight = reservation.m_bRestoreInFlight,
            };
        }

        if (registry.m_ActorAuthoredOrder.size() != state.m_ActorCount)
        {
            return false;
        }
        state.m_Actors.resize(registry.m_ActorAuthoredOrder.size());
        state.m_ActorGraph.resize(registry.m_ActorAuthoredOrder.size());
        for (std::size_t actorIndex = 0;
             actorIndex < registry.m_ActorAuthoredOrder.size();
             ++actorIndex)
        {
            const SceneObjectId id =
                registry.m_ActorAuthoredOrder[actorIndex];
            const auto entry = registry.m_LiveEntries.find(id);
            if (entry == registry.m_LiveEntries.end()
                || entry->second.m_Kind != SceneObjectKind::Actor
                || !entry->second.m_ActorHandle.IsValid()
                || entry->second.m_ComponentHandle.IsValid()
                || entry->second.m_ActorHandle.m_Index
                    >= world.m_PersistentLevel.m_ActorSlots.size())
            {
                return false;
            }
            const Level::ActorSlot& actorSlot =
                world.m_PersistentLevel.m_ActorSlots[
                    entry->second.m_ActorHandle.m_Index];
            const Actor* const actor = actorSlot.m_Actor.get();
            if (actor == nullptr
                || actorSlot.m_Generation
                    != entry->second.m_ActorHandle.m_Generation
                || actor->m_World != &world
                || actor->m_Handle != entry->second.m_ActorHandle
                || actor->m_SceneObjectId != id
                || !actor->m_bSceneObjectRegistered
                || actor->m_bPendingKill)
            {
                return false;
            }
            for (std::size_t previous = 0; previous < actorIndex; ++previous)
            {
                if (state.m_ActorGraph[previous].m_Object == actor)
                {
                    return false;
                }
            }

            const std::string_view reflectedName =
                world.m_ActorTypeCatalog->GetReflectedTypeName(*actor);
            const ActorTypeDescriptor* const typeDescriptor =
                world.m_ActorTypeCatalog->FindType(reflectedName);
            const Ant::Reflection::TypeInfo* const reflectedType =
                world.m_TypeRegistry->FindType(reflectedName);
            if (reflectedName.empty()
                || typeDescriptor == nullptr
                || reflectedType == nullptr
                || reflectedType->GetId() != typeDescriptor->GetTypeId()
                || typeDescriptor->GetRuntimeType()
                    != std::type_index(typeid(*actor)))
            {
                return false;
            }

            State::ActorGraphFact& graph = state.m_ActorGraph[actorIndex];
            graph.m_Object = actor;
            graph.m_TypeDescriptor = typeDescriptor;
            graph.m_Id = id;
            graph.m_Handle = actor->m_Handle;
            graph.m_Root = actor->m_RootComponent;
            graph.m_ComponentCount = actor->m_ComponentCount;
            graph.m_NextFreshComponentGeneration =
                actor->m_NextFreshComponentGeneration;
            graph.m_ComponentRemovalBlockDepth =
                actor->m_ComponentRemovalBlockDepth;
            graph.m_ComponentRemovalInProgressDepth =
                actor->m_ComponentRemovalInProgressDepth;
            graph.m_bRootRemovalWithoutReplacementInProgress =
                actor->m_bRootRemovalWithoutReplacementInProgress;
            graph.m_bSceneObjectRegistered = actor->m_bSceneObjectRegistered;
            graph.m_bPendingKill = actor->m_bPendingKill;
            graph.m_bEndPlayPending = actor->m_bEndPlayPending;
            graph.m_bHasBegunPlay = actor->m_bHasBegunPlay;
            graph.m_bMutationBatchStructuralSeal =
                actor->m_bMutationBatchStructuralSeal;
            graph.m_MutationBatchGeneration = actor->m_MutationBatchGeneration;
            graph.m_MutationBatchCandidateAssociation =
                actor->m_MutationBatchCandidateAssociation;
            graph.m_MutationBatchAuthoredWriteDepth =
                actor->m_MutationBatchAuthoredWriteDepth;
            graph.m_FreeComponentSlots = actor->m_FreeComponentSlots;
            graph.m_ComponentAuthoredOrder = actor->m_ComponentAuthoredOrder;
            graph.m_ComponentSlots.resize(actor->m_ComponentSlots.size());

            if (graph.m_NextFreshComponentGeneration == 0
                || graph.m_ComponentCount
                    != graph.m_ComponentAuthoredOrder.size())
            {
                return false;
            }
            std::size_t liveComponentSlots = 0;
            for (std::size_t componentSlotIndex = 0;
                 componentSlotIndex < actor->m_ComponentSlots.size();
                 ++componentSlotIndex)
            {
                const Actor::ComponentSlot& componentSlot =
                    actor->m_ComponentSlots[componentSlotIndex];
                if (componentSlot.m_Generation == 0)
                {
                    return false;
                }
                const std::size_t freeCount = freeEntryCount(
                    actor->m_FreeComponentSlots,
                    componentSlotIndex);
                if ((componentSlot.m_Component == nullptr && freeCount != 1)
                    || (componentSlot.m_Component != nullptr && freeCount != 0))
                {
                    return false;
                }
                graph.m_ComponentSlots[componentSlotIndex] =
                    State::ComponentSlotFact{
                        .m_Object = componentSlot.m_Component.get(),
                        .m_Generation = componentSlot.m_Generation,
                    };
                liveComponentSlots +=
                    componentSlot.m_Component != nullptr ? 1 : 0;
            }
            if (liveComponentSlots != graph.m_ComponentCount
                || actor->m_ComponentSlots.size()
                    != liveComponentSlots
                        + actor->m_FreeComponentSlots.size())
            {
                return false;
            }

            WorldAuthoringSnapshotActor& snapshotActor =
                state.m_Actors[actorIndex];
            snapshotActor.m_Id = id;
            snapshotActor.m_Handle = actor->m_Handle;
            snapshotActor.m_RootComponentId = actor->m_RootComponent != nullptr
                ? actor->m_RootComponent->m_SceneObjectId
                : SceneObjectId{};
            snapshotActor.m_Object = actor;
        }

        state.m_GlobalComponentOrder = registry.m_ComponentAuthoredOrder;
        state.m_Components.resize(state.m_GlobalComponentOrder.size());
        state.m_ComponentGraph.resize(state.m_GlobalComponentOrder.size());
        for (std::size_t componentIndex = 0;
             componentIndex < state.m_GlobalComponentOrder.size();
             ++componentIndex)
        {
            const SceneObjectId id = state.m_GlobalComponentOrder[componentIndex];
            const auto entry = registry.m_LiveEntries.find(id);
            if (entry == registry.m_LiveEntries.end()
                || entry->second.m_Kind != SceneObjectKind::Component
                || !entry->second.m_ActorHandle.IsValid()
                || !entry->second.m_ComponentHandle.IsValid()
                || entry->second.m_ActorHandle.m_Index
                    >= world.m_PersistentLevel.m_ActorSlots.size())
            {
                return false;
            }
            const Level::ActorSlot& actorSlot =
                world.m_PersistentLevel.m_ActorSlots[
                    entry->second.m_ActorHandle.m_Index];
            const Actor* const actor = actorSlot.m_Actor.get();
            if (actor == nullptr
                || actorSlot.m_Generation
                    != entry->second.m_ActorHandle.m_Generation
                || entry->second.m_ComponentHandle.m_Index
                    >= actor->m_ComponentSlots.size())
            {
                return false;
            }
            const Actor::ComponentSlot& componentSlot =
                actor->m_ComponentSlots[
                    entry->second.m_ComponentHandle.m_Index];
            const ActorComponent* const component =
                componentSlot.m_Component.get();
            if (component == nullptr
                || componentSlot.m_Generation
                    != entry->second.m_ComponentHandle.m_Generation
                || component->m_Owner != actor
                || component->m_Handle != entry->second.m_ComponentHandle
                || component->m_SceneObjectId != id
                || !component->m_bRegistered)
            {
                return false;
            }
            for (std::size_t previous = 0; previous < componentIndex; ++previous)
            {
                if (state.m_ComponentGraph[previous].m_Object == component)
                {
                    return false;
                }
            }

            const SceneComponentTypeDescriptor* const typeDescriptor =
                FindSceneComponentTypeDescriptor(*world.m_TypeRegistry, *component);
            if (typeDescriptor == nullptr)
            {
                return false;
            }

            State::ComponentGraphFact& graph =
                state.m_ComponentGraph[componentIndex];
            graph.m_Object = component;
            graph.m_TypeDescriptor = typeDescriptor;
            graph.m_Owner = actor;
            graph.m_Id = id;
            graph.m_Handle = component->m_Handle;
            graph.m_bActive = component->m_bActive;
            graph.m_bRegistered = component->m_bRegistered;
            graph.m_bOwnerBegunPlay = component->m_bOwnerBegunPlay;
            graph.m_bMutationBatchStructuralSeal =
                component->m_bMutationBatchStructuralSeal;
            graph.m_MutationBatchGeneration =
                component->m_MutationBatchGeneration;
            graph.m_MutationBatchCandidateAssociation =
                component->m_MutationBatchCandidateAssociation;
            graph.m_MutationBatchAuthoredWriteDepth =
                component->m_MutationBatchAuthoredWriteDepth;

            WorldAuthoringSnapshotComponent& snapshotComponent =
                state.m_Components[componentIndex];
            snapshotComponent.m_Id = id;
            snapshotComponent.m_Handle = component->m_Handle;
            snapshotComponent.m_OwnerId = actor->m_SceneObjectId;
            snapshotComponent.m_Object = component;

            const auto* const sceneComponent =
                dynamic_cast<const SceneComponent*>(component);
            if (sceneComponent != nullptr)
            {
                graph.m_Parent = sceneComponent->m_Parent;
                graph.m_Children.assign(
                    sceneComponent->m_Children.begin(),
                    sceneComponent->m_Children.end());
                if (sceneComponent->m_Parent != nullptr)
                {
                    if (sceneComponent->m_Parent->m_Owner != actor)
                    {
                        return false;
                    }
                    const auto first = std::find(
                        sceneComponent->m_Parent->m_Children.begin(),
                        sceneComponent->m_Parent->m_Children.end(),
                        sceneComponent);
                    if (first == sceneComponent->m_Parent->m_Children.end()
                        || std::find(
                            first + 1,
                            sceneComponent->m_Parent->m_Children.end(),
                            sceneComponent)
                            != sceneComponent->m_Parent->m_Children.end())
                    {
                        return false;
                    }
                    snapshotComponent.m_ParentId =
                        sceneComponent->m_Parent->m_SceneObjectId;
                    snapshotComponent.m_SiblingOrder =
                        static_cast<std::uint64_t>(std::distance(
                            sceneComponent->m_Parent->m_Children.begin(),
                            first));
                }
            }
        }

        if (state.m_RegistryEntries.size()
            != state.m_Actors.size() + state.m_Components.size())
        {
            return false;
        }

        for (std::size_t actorIndex = 0;
             actorIndex < state.m_ActorGraph.size();
             ++actorIndex)
        {
            State::ActorGraphFact& actorGraph = state.m_ActorGraph[actorIndex];
            WorldAuthoringSnapshotActor& actorSnapshot =
                state.m_Actors[actorIndex];
            std::size_t ownedComponentCount = 0;
            std::size_t sceneComponentCount = 0;
            for (const State::ComponentGraphFact& componentGraph
                : state.m_ComponentGraph)
            {
                if (componentGraph.m_Owner == actorGraph.m_Object)
                {
                    ++ownedComponentCount;
                    sceneComponentCount += dynamic_cast<const SceneComponent*>(
                        componentGraph.m_Object) != nullptr ? 1 : 0;
                }
            }
            if (ownedComponentCount != actorGraph.m_ComponentCount
                || (sceneComponentCount == 0 && actorGraph.m_Root != nullptr)
                || (sceneComponentCount != 0 && actorGraph.m_Root == nullptr)
                || (actorGraph.m_Root != nullptr
                    && (actorGraph.m_Root->m_Owner != actorGraph.m_Object
                        || actorGraph.m_Root->m_Parent != nullptr)))
            {
                return false;
            }

            for (std::size_t authoredIndex = 0;
                 authoredIndex < actorGraph.m_ComponentAuthoredOrder.size();
                 ++authoredIndex)
            {
                const ComponentHandle handle =
                    actorGraph.m_ComponentAuthoredOrder[authoredIndex];
                for (std::size_t previous = 0;
                     previous < authoredIndex;
                     ++previous)
                {
                    if (actorGraph.m_ComponentAuthoredOrder[previous]
                        == handle)
                    {
                        return false;
                    }
                }
                std::size_t matchedIndex = state.m_ComponentGraph.size();
                for (std::size_t componentIndex = 0;
                     componentIndex < state.m_ComponentGraph.size();
                     ++componentIndex)
                {
                    const State::ComponentGraphFact& componentGraph =
                        state.m_ComponentGraph[componentIndex];
                    if (componentGraph.m_Owner == actorGraph.m_Object
                        && componentGraph.m_Handle == handle)
                    {
                        if (matchedIndex != state.m_ComponentGraph.size())
                        {
                            return false;
                        }
                        matchedIndex = componentIndex;
                    }
                }
                if (matchedIndex == state.m_ComponentGraph.size())
                {
                    return false;
                }
                actorSnapshot.m_ComponentIndices.push_back(matchedIndex);
            }
        }

        for (const State::ComponentGraphFact& componentGraph
            : state.m_ComponentGraph)
        {
            const auto* const sceneComponent =
                dynamic_cast<const SceneComponent*>(componentGraph.m_Object);
            if (sceneComponent == nullptr)
            {
                if (componentGraph.m_Parent != nullptr
                    || !componentGraph.m_Children.empty())
                {
                    return false;
                }
                continue;
            }
            for (std::size_t childIndex = 0;
                 childIndex < sceneComponent->m_Children.size();
                 ++childIndex)
            {
                const SceneComponent* const child =
                    sceneComponent->m_Children[childIndex];
                if (child == nullptr
                    || child->m_Owner != sceneComponent->m_Owner
                    || child->m_Parent != sceneComponent)
                {
                    return false;
                }
                for (std::size_t previous = 0; previous < childIndex; ++previous)
                {
                    if (sceneComponent->m_Children[previous] == child)
                    {
                        return false;
                    }
                }
            }

            const SceneComponent* ancestor = sceneComponent;
            for (std::size_t depth = 0;
                 ancestor != nullptr && depth <= state.m_ComponentGraph.size();
                 ++depth)
            {
                ancestor = ancestor->m_Parent;
                if (ancestor == sceneComponent)
                {
                    return false;
                }
                if (depth == state.m_ComponentGraph.size()
                    && ancestor != nullptr)
                {
                    return false;
                }
            }
        }
        return true;
    }

    bool WorldAuthoringSnapshot::ValidateGraph(
        const World& world,
        const State& state) noexcept
    {
        if (state.m_ActorCount != world.m_PersistentLevel.m_ActorCount
            || state.m_NextFreshActorGeneration
                != world.m_PersistentLevel.m_NextFreshActorGeneration
            || state.m_LevelActorSlots.size()
                != world.m_PersistentLevel.m_ActorSlots.size()
            || state.m_FreeActorSlots != world.m_PersistentLevel.m_FreeActorSlots
            || state.m_RegistryEntries.size()
                != world.m_SceneObjectRegistry.m_LiveEntries.size()
            || state.m_Reservations.size()
                != world.m_SceneObjectRegistry.m_Reservations.size()
            || state.m_Actors.size()
                != world.m_SceneObjectRegistry.m_ActorAuthoredOrder.size()
            || state.m_GlobalComponentOrder
                != world.m_SceneObjectRegistry.m_ComponentAuthoredOrder)
        {
            return false;
        }
        for (std::size_t index = 0; index < state.m_LevelActorSlots.size(); ++index)
        {
            const State::LevelActorSlotFact& expected =
                state.m_LevelActorSlots[index];
            const Level::ActorSlot& actual =
                world.m_PersistentLevel.m_ActorSlots[index];
            if (expected.m_Object != actual.m_Actor.get()
                || expected.m_Generation != actual.m_Generation)
            {
                return false;
            }
        }

        std::size_t registryIndex = 0;
        for (const auto& [id, entry] : world.m_SceneObjectRegistry.m_LiveEntries)
        {
            const State::RegistryEntryFact& expected =
                state.m_RegistryEntries[registryIndex++];
            if (expected.m_Id != id
                || expected.m_Kind != entry.m_Kind
                || expected.m_ActorHandle != entry.m_ActorHandle
                || expected.m_ComponentHandle != entry.m_ComponentHandle)
            {
                return false;
            }
        }
        std::size_t reservationIndex = 0;
        for (const auto& [id, reservation]
            : world.m_SceneObjectRegistry.m_Reservations)
        {
            const State::ReservationFact& expected =
                state.m_Reservations[reservationIndex++];
            if (expected.m_Id != id
                || expected.m_Kind != reservation.m_Kind
                || expected.m_bRestoreInFlight
                    != reservation.m_bRestoreInFlight)
            {
                return false;
            }
        }

        for (std::size_t index = 0; index < state.m_ActorGraph.size(); ++index)
        {
            const State::ActorGraphFact& expected = state.m_ActorGraph[index];
            const Actor* const actor = expected.m_Object;
            if (world.m_SceneObjectRegistry.m_ActorAuthoredOrder[index]
                    != expected.m_Id
                || actor == nullptr
                || actor->m_World != &world
                || actor->m_SceneObjectId != expected.m_Id
                || actor->m_Handle != expected.m_Handle
                || actor->m_RootComponent != expected.m_Root
                || actor->m_ComponentCount != expected.m_ComponentCount
                || actor->m_NextFreshComponentGeneration
                    != expected.m_NextFreshComponentGeneration
                || actor->m_FreeComponentSlots
                    != expected.m_FreeComponentSlots
                || actor->m_ComponentAuthoredOrder
                    != expected.m_ComponentAuthoredOrder
                || actor->m_ComponentSlots.size()
                    != expected.m_ComponentSlots.size()
                || actor->m_ComponentRemovalBlockDepth
                    != expected.m_ComponentRemovalBlockDepth
                || actor->m_ComponentRemovalInProgressDepth
                    != expected.m_ComponentRemovalInProgressDepth
                || actor->m_bRootRemovalWithoutReplacementInProgress
                    != expected.m_bRootRemovalWithoutReplacementInProgress
                || actor->m_bSceneObjectRegistered
                    != expected.m_bSceneObjectRegistered
                || actor->m_bPendingKill != expected.m_bPendingKill
                || actor->m_bEndPlayPending != expected.m_bEndPlayPending
                || actor->m_bHasBegunPlay != expected.m_bHasBegunPlay
                || actor->m_bMutationBatchStructuralSeal
                    != expected.m_bMutationBatchStructuralSeal
                || actor->m_MutationBatchGeneration
                    != expected.m_MutationBatchGeneration
                || actor->m_MutationBatchCandidateAssociation
                    != expected.m_MutationBatchCandidateAssociation
                || actor->m_MutationBatchAuthoredWriteDepth
                    != expected.m_MutationBatchAuthoredWriteDepth)
            {
                return false;
            }
            for (std::size_t slotIndex = 0;
                 slotIndex < expected.m_ComponentSlots.size();
                 ++slotIndex)
            {
                if (expected.m_ComponentSlots[slotIndex].m_Object
                        != actor->m_ComponentSlots[slotIndex].m_Component.get()
                    || expected.m_ComponentSlots[slotIndex].m_Generation
                        != actor->m_ComponentSlots[slotIndex].m_Generation)
                {
                    return false;
                }
            }
            const std::string_view reflectedName =
                world.m_ActorTypeCatalog->GetReflectedTypeName(*actor);
            if (world.m_ActorTypeCatalog->FindType(reflectedName)
                != expected.m_TypeDescriptor)
            {
                return false;
            }
        }

        if (state.m_ComponentGraph.size()
            != world.m_SceneObjectRegistry.m_ComponentAuthoredOrder.size())
        {
            return false;
        }
        for (std::size_t index = 0; index < state.m_ComponentGraph.size(); ++index)
        {
            const State::ComponentGraphFact& expected =
                state.m_ComponentGraph[index];
            const ActorComponent* const component = expected.m_Object;
            if (component == nullptr
                || component->m_Owner != expected.m_Owner
                || component->m_SceneObjectId != expected.m_Id
                || component->m_Handle != expected.m_Handle
                || component->m_bActive != expected.m_bActive
                || component->m_bRegistered != expected.m_bRegistered
                || component->m_bOwnerBegunPlay != expected.m_bOwnerBegunPlay
                || component->m_bMutationBatchStructuralSeal
                    != expected.m_bMutationBatchStructuralSeal
                || component->m_MutationBatchGeneration
                    != expected.m_MutationBatchGeneration
                || component->m_MutationBatchCandidateAssociation
                    != expected.m_MutationBatchCandidateAssociation
                || component->m_MutationBatchAuthoredWriteDepth
                    != expected.m_MutationBatchAuthoredWriteDepth
                || FindSceneComponentTypeDescriptor(
                    *world.m_TypeRegistry,
                    *component) != expected.m_TypeDescriptor)
            {
                return false;
            }
            const auto* const sceneComponent =
                dynamic_cast<const SceneComponent*>(component);
            if (sceneComponent == nullptr)
            {
                if (expected.m_Parent != nullptr
                    || !expected.m_Children.empty())
                {
                    return false;
                }
            }
            else if (sceneComponent->m_Parent != expected.m_Parent
                || sceneComponent->m_Children.size()
                    != expected.m_Children.size())
            {
                return false;
            }
            else
            {
                for (std::size_t childIndex = 0;
                     childIndex < expected.m_Children.size();
                     ++childIndex)
                {
                    if (sceneComponent->m_Children[childIndex]
                        != expected.m_Children[childIndex])
                    {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    WorldAuthoringSnapshotCaptureResult World::CaptureAuthoringSnapshot(
        const Ant::Reflection::TypeRegistry& expectedRegistry,
        const ActorTypeCatalog& expectedCatalog) const noexcept
    {
        WorldAuthoringSnapshotCaptureResult result;
        if (m_LifecycleMode != WorldLifecycleMode::Immediate
            || m_bLifecycleDispatchSuppressed)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::NotImmediate;
            return result;
        }
        if (m_bContentsConsumed || m_bReplacementSourceInFlight)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::ConsumedOrFrozen;
            return result;
        }
        if (m_bContentsReplacementInProgress
            || m_ReplacementPhase != ReplacementPhase::Idle
            || m_MutationBatchPhase != MutationBatchPhase::Idle
            || m_ActiveReplacementPermitId != 0
            || m_ActiveMutationBatchGeneration != 0
            || m_ActiveMutationExternalAuthorizationIdentity != 0
            || m_PublicOperationDepth != 0
            || m_CandidateDiscardDepth != 0
            || m_LifecycleCallbackDepth != 0
            || m_bBeginPlayTraversalActive)
        {
            result.m_Status = WorldAuthoringSnapshotCaptureStatus::WorldBusy;
            return result;
        }
        if (m_bProcessingPendingDestroy
            || m_bPendingDestroyFlushRequested
            || m_bBeginPlayPending
            || m_bEndPlayPending)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::PendingKillObject;
            return result;
        }
        for (const Level::ActorSlot& slot : m_PersistentLevel.m_ActorSlots)
        {
            const Actor* const actor = slot.m_Actor.Get();
            if (actor != nullptr
                && (actor->m_bPendingKill || actor->m_bEndPlayPending))
            {
                result.m_Status =
                    WorldAuthoringSnapshotCaptureStatus::PendingKillObject;
                return result;
            }
        }
        if (m_TypeRegistry != &expectedRegistry
            || m_ActorTypeCatalog != &expectedCatalog
            || !expectedRegistry.IsFrozen()
            || !expectedCatalog.IsFrozenAgainst(expectedRegistry))
        {
            result.m_Status = WorldAuthoringSnapshotCaptureStatus::
                MissingOrMismatchedServices;
            return result;
        }
        if (m_AuthoringSnapshotIdentity == 0 || m_MutationRevision == 0)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::InvalidAuthoringGraph;
            return result;
        }

        try
        {
            Ant::UniquePtr<WorldAuthoringSnapshot::State> state =
                Ant::MakeUnique<WorldAuthoringSnapshot::State>();
            state->m_TypeRegistry = m_TypeRegistry;
            state->m_ActorTypeCatalog = m_ActorTypeCatalog;
            state->m_World = this;
            state->m_WorldIdentity = m_AuthoringSnapshotIdentity;
            state->m_CapturedRevision = m_MutationRevision;
            state->m_NextReplacementPermitId = m_NextReplacementPermitId;
            state->m_ActiveReplacementPermitId =
                m_ActiveReplacementPermitId;
            state->m_NextMutationBatchGeneration =
                m_NextMutationBatchGeneration;
            state->m_ActiveMutationBatchGeneration =
                m_ActiveMutationBatchGeneration;
            state->m_ActiveMutationExternalAuthorizationIdentity =
                m_ActiveMutationExternalAuthorizationIdentity;
            state->m_PublicOperationDepth = m_PublicOperationDepth;
            state->m_CandidateDiscardDepth = m_CandidateDiscardDepth;
            state->m_LifecycleCallbackDepth = m_LifecycleCallbackDepth;
            state->m_LifecycleMode = static_cast<std::uint8_t>(m_LifecycleMode);
            state->m_ReplacementPhase =
                static_cast<std::uint8_t>(m_ReplacementPhase);
            state->m_MutationBatchPhase =
                static_cast<std::uint8_t>(m_MutationBatchPhase);
            state->m_bContentsReplacementInProgress =
                m_bContentsReplacementInProgress;
            state->m_bReplacementSourceInFlight =
                m_bReplacementSourceInFlight;
            state->m_bContentsConsumed = m_bContentsConsumed;
            state->m_bLifecycleDispatchSuppressed =
                m_bLifecycleDispatchSuppressed;
            state->m_bProcessingPendingDestroy =
                m_bProcessingPendingDestroy;
            state->m_bPendingDestroyFlushRequested =
                m_bPendingDestroyFlushRequested;
            state->m_bBeginPlayPending = m_bBeginPlayPending;
            state->m_bBeginPlayTraversalActive =
                m_bBeginPlayTraversalActive;
            state->m_bEndPlayPending = m_bEndPlayPending;
            state->m_bHasBegunPlay = m_bHasBegunPlay;
            state->m_bAuthoredMutationDuringActivation =
                m_bAuthoredMutationDuringActivation;
            if (!WorldAuthoringSnapshot::CaptureGraph(*this, *state))
            {
                result.m_Status =
                    WorldAuthoringSnapshotCaptureStatus::InvalidAuthoringGraph;
                return result;
            }

            result.m_Snapshot = Ant::UniquePtr<WorldAuthoringSnapshot>(
                new WorldAuthoringSnapshot(std::move(state)));
            result.m_Status = WorldAuthoringSnapshotCaptureStatus::Captured;
            return result;
        }
        catch (const std::bad_alloc&)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::AllocationFailed;
            return result;
        }
        catch (...)
        {
            result.m_Status =
                WorldAuthoringSnapshotCaptureStatus::AllocationFailed;
            return result;
        }
    }

    WorldAuthoringSnapshotValidationStatus World::ValidateAuthoringSnapshot(
        const WorldAuthoringSnapshot& snapshot) const noexcept
    {
        const WorldAuthoringSnapshot::State* const state =
            snapshot.m_State.get();
        if (state == nullptr
            || state->m_World != this
            || state->m_WorldIdentity == 0
            || state->m_WorldIdentity != m_AuthoringSnapshotIdentity)
        {
            return WorldAuthoringSnapshotValidationStatus::InvalidToken;
        }
        if (state->m_TypeRegistry != m_TypeRegistry
            || state->m_ActorTypeCatalog != m_ActorTypeCatalog)
        {
            return WorldAuthoringSnapshotValidationStatus::ServicesChanged;
        }
        if (state->m_NextReplacementPermitId != m_NextReplacementPermitId
            || state->m_ActiveReplacementPermitId
                != m_ActiveReplacementPermitId
            || state->m_NextMutationBatchGeneration
                != m_NextMutationBatchGeneration
            || state->m_ActiveMutationBatchGeneration
                != m_ActiveMutationBatchGeneration
            || state->m_ActiveMutationExternalAuthorizationIdentity
                != m_ActiveMutationExternalAuthorizationIdentity
            || state->m_PublicOperationDepth != m_PublicOperationDepth
            || state->m_CandidateDiscardDepth != m_CandidateDiscardDepth
            || state->m_LifecycleCallbackDepth != m_LifecycleCallbackDepth
            || state->m_LifecycleMode
                != static_cast<std::uint8_t>(m_LifecycleMode)
            || state->m_ReplacementPhase
                != static_cast<std::uint8_t>(m_ReplacementPhase)
            || state->m_MutationBatchPhase
                != static_cast<std::uint8_t>(m_MutationBatchPhase)
            || state->m_bContentsReplacementInProgress
                != m_bContentsReplacementInProgress
            || state->m_bReplacementSourceInFlight
                != m_bReplacementSourceInFlight
            || state->m_bContentsConsumed != m_bContentsConsumed
            || state->m_bLifecycleDispatchSuppressed
                != m_bLifecycleDispatchSuppressed
            || state->m_bProcessingPendingDestroy
                != m_bProcessingPendingDestroy
            || state->m_bPendingDestroyFlushRequested
                != m_bPendingDestroyFlushRequested
            || state->m_bBeginPlayPending != m_bBeginPlayPending
            || state->m_bBeginPlayTraversalActive
                != m_bBeginPlayTraversalActive
            || state->m_bEndPlayPending != m_bEndPlayPending
            || state->m_bHasBegunPlay != m_bHasBegunPlay
            || state->m_bAuthoredMutationDuringActivation
                != m_bAuthoredMutationDuringActivation)
        {
            return WorldAuthoringSnapshotValidationStatus::StateChanged;
        }
        if (state->m_CapturedRevision != m_MutationRevision)
        {
            return WorldAuthoringSnapshotValidationStatus::RevisionChanged;
        }
        if (!WorldAuthoringSnapshot::ValidateGraph(*this, *state))
        {
            return WorldAuthoringSnapshotValidationStatus::GraphChanged;
        }
        return WorldAuthoringSnapshotValidationStatus::Valid;
    }
}
