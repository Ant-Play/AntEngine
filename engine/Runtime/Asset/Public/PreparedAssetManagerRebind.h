#pragma once

#include "PreparedAssetAcquisition.h"
#include "PreparedAssetRegistryUpdate.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace Ant::Asset
{
    class AssetManager;
    class AssetRegistry;

    struct AssetManagerRebindRequest final
    {
        const AssetAcquisitionBatchRequest* m_AcquisitionReplacement = nullptr;
        bool m_bRefreshImportedAssets = false;
    };

    enum class AssetManagerRebindPrepareError : std::uint8_t
    {
        None,
        InvalidRegistryPublication,
        WrongRegistry,
        ManagerBusy,
        DeferredCleanupPending,
        StaleRegistry,
        CorruptCacheBijection,
        MissingLoadedIdentity,
        LoadedTypeChanged,
        IncompatibleTransientIdentity,
        BrokenLoadedDependencyClosure,
        AcquisitionPreparationFailed,
        AcquisitionRequiresAdditiveCandidate,
        ReferenceCountUnderflow,
        CapacityOverflow,
        AllocationFailed,
        ImportedPayloadRefreshFailed,
    };

    struct AssetManagerRebindPrepareFailure final
    {
        AssetManagerRebindPrepareError m_Code = AssetManagerRebindPrepareError::None;
        std::optional<AssetAcquisitionPrepareFailure> m_AcquisitionFailure;
        std::string m_Message;
    };

    enum class AssetStateCommitPermitStatus : std::uint8_t
    {
        InvalidOrConsumedToken,
        WrongManager,
        WrongRegistry,
        MismatchedPublication,
        StaleRegistry,
        StaleManager,
        Busy,
        DeferredCleanupPending,
        WrongCurrentLedger,
        PermitAcquired,
    };

    class PreparedAssetManagerRebind final
    {
    public:
        PreparedAssetManagerRebind(PreparedAssetManagerRebind&&) noexcept;
        PreparedAssetManagerRebind& operator=(PreparedAssetManagerRebind&&) noexcept;
        ~PreparedAssetManagerRebind() noexcept;

        PreparedAssetManagerRebind(const PreparedAssetManagerRebind&) = delete;
        PreparedAssetManagerRebind& operator=(const PreparedAssetManagerRebind&) = delete;

        [[nodiscard]] bool IsPrepared() const noexcept;
        [[nodiscard]] bool HasPreparedAcquisitionReplacement() const noexcept;
        [[nodiscard]] const AssetAcquisitionRecord* GetPreparedScene() const noexcept;
        [[nodiscard]] std::span<const AssetAcquisitionRecord>
        GetPreparedDependencies() const noexcept;

    private:
        struct State;

        static void DetachFromRegistryStateDestruction(
            void* pairedManagerPlan,
            PreparedAssetRegistryPublication::State* registryPublication) noexcept;

        explicit PreparedAssetManagerRebind(Ant::UniquePtr<State> state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class AssetManager;
        friend class PreparedAssetAcquisitionPublication;
        friend class AssetStateCommitPermit;
    };

    class AssetStateCommitPermit final
    {
    public:
        AssetStateCommitPermit() noexcept;
        AssetStateCommitPermit(AssetStateCommitPermit&&) noexcept;
        AssetStateCommitPermit& operator=(AssetStateCommitPermit&&) noexcept;
        ~AssetStateCommitPermit() noexcept;

        AssetStateCommitPermit(const AssetStateCommitPermit&) = delete;
        AssetStateCommitPermit& operator=(const AssetStateCommitPermit&) = delete;

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] bool HasLedgerReplacement() const noexcept;
        void PublishLedgerReplacementAtCommitHook(
            AssetAcquisitionLedger& liveLedger) noexcept;
        void PublishWithoutLedgerReplacementAtCommitHook() noexcept;
        void CompleteAfterActivation() noexcept;
        void AbortBeforePublication() noexcept;

    private:
        struct State;

        explicit AssetStateCommitPermit(Ant::UniquePtr<State> state) noexcept;
        void PublishRegistryRebind() noexcept;

        Ant::UniquePtr<State> m_State;

        friend class AssetManager;
        friend class PreparedAssetAcquisitionPublication;
        friend class PreparedAssetManagerRebind;
    };

    struct AssetStateCommitPermitResult final
    {
        AssetStateCommitPermitStatus m_Status =
            AssetStateCommitPermitStatus::InvalidOrConsumedToken;
        AssetStateCommitPermit m_Permit;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_Status == AssetStateCommitPermitStatus::PermitAcquired;
        }
    };
}
