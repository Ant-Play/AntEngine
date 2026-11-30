#pragma once

#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <cstdint>

namespace Ant::Scene
{
    class World;

    enum class WorldReplacementPrepareError : std::uint8_t
    {
        None,
        SelfReplacement,
        DestinationFrozenOrConsumed,
        DestinationReplacementInProgress,
        DestinationOperationInProgress,
        DestinationLifecycleCallback,
        DestinationDeferredLifecycle,
        DestinationLifecycleRetirement,
        SourceNotDeferred,
        SourceFrozenOrConsumed,
        SourceOperationInProgress,
        TypeRegistryMismatch,
        ActorTypeCatalogMismatch,
        InvalidIdentity,
        InvalidRegistry,
        InvalidAuthoredOrder,
        InvalidRoot,
        InvalidHierarchy,
        UnknownActorType,
        CapacityOverflow,
        AllocationFailed,
    };

    enum class WorldReplacementCommitStatus : std::uint8_t
    {
        InvalidOrConsumedToken,
        WrongDestination,
        StaleDestination,
        TypeSystemChanged,
        DestinationBusy,
        InvalidPublicationHook,
        Published,
    };

    class WorldReplacementCommitPermit;

    class PreparedWorldReplacement final
    {
    public:
        PreparedWorldReplacement(PreparedWorldReplacement&&) noexcept;
        PreparedWorldReplacement& operator=(PreparedWorldReplacement&&) noexcept;
        ~PreparedWorldReplacement() noexcept;

        PreparedWorldReplacement(const PreparedWorldReplacement&) = delete;
        PreparedWorldReplacement& operator=(const PreparedWorldReplacement&) = delete;

        [[nodiscard]] bool IsPrepared() const noexcept;

    private:
        class State;

        explicit PreparedWorldReplacement(Ant::UniquePtr<State> state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class World;
        friend class WorldReplacementCommitPermit;
    };

    class WorldReplacementCommitPermit final
    {
    public:
        WorldReplacementCommitPermit(WorldReplacementCommitPermit&&) noexcept;
        WorldReplacementCommitPermit& operator=(
            WorldReplacementCommitPermit&&) noexcept;
        ~WorldReplacementCommitPermit() noexcept;

        WorldReplacementCommitPermit(
            const WorldReplacementCommitPermit&) = delete;
        WorldReplacementCommitPermit& operator=(
            const WorldReplacementCommitPermit&) = delete;

        [[nodiscard]] bool IsArmed() const noexcept;
        void Abort() noexcept;

    private:
        explicit WorldReplacementCommitPermit(
            Ant::UniquePtr<PreparedWorldReplacement::State> state) noexcept;

        Ant::UniquePtr<PreparedWorldReplacement::State> m_State;

        friend class World;
    };

    struct WorldReplacementPublicationHook final
    {
        using InvokeFn = void (*)(void* context) noexcept;

        [[nodiscard]] static WorldReplacementPublicationHook NoOp() noexcept;
        [[nodiscard]] bool IsValid() const noexcept;

        void* m_Context = nullptr;
        InvokeFn m_Invoke = nullptr;
    };

    using WorldReplacementPreparation = Ant::Result<
        PreparedWorldReplacement,
        WorldReplacementPrepareError>;

    using WorldReplacementCommitPreflight = Ant::Result<
        WorldReplacementCommitPermit,
        WorldReplacementCommitStatus>;
}
