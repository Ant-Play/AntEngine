#pragma once

#include "ActorHandle.h"
#include "Identifiers/SceneObjectId.h"
#include "Templates/UniquePtr.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    class Actor;
    class ActorComponent;
    class ActorTypeCatalog;
    class World;
    class WorldAuthoringSnapshotTestAccess;

    enum class WorldAuthoringSnapshotCaptureStatus : std::uint8_t
    {
        Captured,
        AllocationFailed,
        NotImmediate,
        ConsumedOrFrozen,
        WorldBusy,
        PendingKillObject,
        MissingOrMismatchedServices,
        InvalidAuthoringGraph,
    };

    enum class WorldAuthoringSnapshotValidationStatus : std::uint8_t
    {
        Valid,
        InvalidToken,
        RevisionChanged,
        ServicesChanged,
        StateChanged,
        GraphChanged,
    };

    struct WorldAuthoringSnapshotComponent final
    {
        SceneObjectId m_Id;
        ComponentHandle m_Handle;
        SceneObjectId m_OwnerId;
        SceneObjectId m_ParentId;
        std::uint64_t m_SiblingOrder = 0;
        const ActorComponent* m_Object = nullptr;
    };

    struct WorldAuthoringSnapshotActor final
    {
        WorldAuthoringSnapshotActor()
            : m_ComponentIndices(std::size_t{0})
        {
        }

        SceneObjectId m_Id;
        ActorHandle m_Handle;
        SceneObjectId m_RootComponentId;
        const Actor* m_Object = nullptr;
        std::vector<std::size_t> m_ComponentIndices;
    };

    class WorldAuthoringSnapshot final
    {
    public:
        WorldAuthoringSnapshot(WorldAuthoringSnapshot&&) noexcept;
        WorldAuthoringSnapshot& operator=(WorldAuthoringSnapshot&&) noexcept;
        WorldAuthoringSnapshot(const WorldAuthoringSnapshot&) = delete;
        WorldAuthoringSnapshot& operator=(const WorldAuthoringSnapshot&) = delete;
        ~WorldAuthoringSnapshot() noexcept;

        [[nodiscard]] std::uint64_t GetCapturedRevision() const noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry*
        GetTypeRegistry() const noexcept;
        [[nodiscard]] const ActorTypeCatalog*
        GetActorTypeCatalog() const noexcept;
        [[nodiscard]] std::span<const WorldAuthoringSnapshotActor>
        GetActors() const noexcept;
        [[nodiscard]] std::span<const WorldAuthoringSnapshotComponent>
        GetComponents() const noexcept;
        [[nodiscard]] std::span<const SceneObjectId>
        GetGlobalComponentOrder() const noexcept;

    private:
        class State;

        explicit WorldAuthoringSnapshot(Ant::UniquePtr<State> state) noexcept;
        [[nodiscard]] static bool CaptureGraph(
            const World& world,
            State& state);
        [[nodiscard]] static bool ValidateGraph(
            const World& world,
            const State& state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class World;
        friend class WorldAuthoringSnapshotTestAccess;
    };

    struct WorldAuthoringSnapshotCaptureResult final
    {
        WorldAuthoringSnapshotCaptureStatus m_Status =
            WorldAuthoringSnapshotCaptureStatus::InvalidAuthoringGraph;
        Ant::UniquePtr<WorldAuthoringSnapshot> m_Snapshot;
    };
}
