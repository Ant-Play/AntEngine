#pragma once

#include "ActorHandle.h"
#include "Identifiers/SceneObjectId.h"
#include "TypeId.h"

#include <map>
#include <vector>

namespace Ant::Scene
{
    class WorldAuthoringSnapshotTestAccess;
    class WorldMutationPublicationImage;
    class Actor;
    class ActorComponent;
    class PreparedWorldReplacementTestAccess;
    class World;
    class WorldActorHandleRemapCollection;
    class WorldMutationBatch;
    class WorldAuthoringSnapshot;

    enum class SceneObjectKind
    {
        Actor,
        Component,
    };

    enum class SceneObjectResolveStatus
    {
        Resolved,
        NotFound,
        KindMismatch,
        OwnerMismatch,
        StaleRuntimeHandle,
        AuthoredIdMismatch,
        ReflectedTypeUnavailable,
        ReflectedTypeMismatch,
    };

    enum class SceneObjectTypeValidation
    {
        NotRequested,
        Matched,
        Unavailable,
        Mismatched,
    };

    struct SceneObjectResolveResult final
    {
        SceneObjectResolveStatus m_Status = SceneObjectResolveStatus::NotFound;
        SceneObjectTypeValidation m_TypeValidation =
            SceneObjectTypeValidation::NotRequested;
        const Actor* m_Actor = nullptr;
        const ActorComponent* m_Component = nullptr;
        Ant::Reflection::TypeId m_ReflectedType;

        [[nodiscard]] bool IsResolved() const noexcept
        {
            return m_Status == SceneObjectResolveStatus::Resolved;
        }
    };

    class SceneObjectRegistry final
    {
    public:
        SceneObjectRegistry(const SceneObjectRegistry&) = delete;
        SceneObjectRegistry& operator=(const SceneObjectRegistry&) = delete;
        SceneObjectRegistry(SceneObjectRegistry&&) = delete;
        SceneObjectRegistry& operator=(SceneObjectRegistry&&) = delete;

        [[nodiscard]] SceneObjectResolveResult ResolveActor(
            SceneObjectId id,
            Ant::Reflection::TypeId expectedType = {}) const noexcept;
        [[nodiscard]] SceneObjectResolveResult ResolveComponent(
            SceneObjectId id,
            ActorHandle expectedOwner = {},
            Ant::Reflection::TypeId expectedType = {}) const noexcept;

        [[nodiscard]] std::vector<SceneObjectId>
        GetActorAuthoredOrderSnapshot() const;
        [[nodiscard]] std::vector<SceneObjectId>
        GetComponentAuthoredOrderSnapshot() const;
        [[nodiscard]] bool IsReserved(SceneObjectId id) const noexcept;

    private:
        friend class Actor;
        friend class PreparedWorldReplacementTestAccess;
        friend class WorldAuthoringSnapshotTestAccess;
        friend class World;
        friend class WorldMutationBatch;
        friend class WorldMutationPublicationImage;
        friend class WorldAuthoringSnapshot;

        struct Entry final
        {
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            ActorHandle m_ActorHandle;
            ComponentHandle m_ComponentHandle;
        };

        struct Reservation final
        {
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            bool m_bRestoreInFlight = false;
        };

        explicit SceneObjectRegistry(World& world);

        [[nodiscard]] bool RegisterActor(
            SceneObjectId id,
            ActorHandle handle,
            bool bConsumeReservation);
        [[nodiscard]] bool RegisterComponent(
            SceneObjectId id,
            ActorHandle owner,
            ComponentHandle handle,
            bool bConsumeReservation);
        void UnregisterActor(
            SceneObjectId id,
            ActorHandle expectedHandle) noexcept;
        void UnregisterComponent(
            SceneObjectId id,
            ActorHandle expectedOwner,
            ComponentHandle expectedHandle) noexcept;
        [[nodiscard]] bool Reserve(SceneObjectId id) noexcept;
        [[nodiscard]] bool ReleaseReservation(SceneObjectId id) noexcept;
        [[nodiscard]] bool BeginRestore(
            SceneObjectId id,
            SceneObjectKind kind) noexcept;
        void CancelRestore(SceneObjectId id, SceneObjectKind kind) noexcept;
        [[nodiscard]] bool ConsumeReservation(
            SceneObjectId id,
            SceneObjectKind kind) noexcept;
        void ClearLiveEntries() noexcept;
        void RemapActorHandle(ActorHandle oldHandle, ActorHandle newHandle) noexcept;
        void RemapActorHandles(const WorldActorHandleRemapCollection& sortedRemaps) noexcept;
        void SwapContents(SceneObjectRegistry& other) noexcept;

        World* m_World = nullptr;
        std::map<SceneObjectId, Entry> m_LiveEntries;
        std::map<SceneObjectId, Reservation> m_Reservations;
        std::vector<SceneObjectId> m_ActorAuthoredOrder;
        std::vector<SceneObjectId> m_ComponentAuthoredOrder;
    };
}
