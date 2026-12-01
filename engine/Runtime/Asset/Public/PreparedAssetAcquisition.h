#pragma once

#include "AssetHandle.h"
#include "Misc/Result.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace Ant::Asset
{
    class AssetManager;
    class AssetRegistry;
    class AssetStateCommitPermit;

    struct AssetAcquisitionRecord final
    {
        AssetReference m_Reference;
        AssetHandle m_Handle;
    };

    enum class AssetAcquisitionLedgerKind : std::uint8_t
    {
        Empty,
        SceneRooted,
        PathlessSceneDependencies,
    };

    class AssetAcquisitionLedger final
    {
    public:
        AssetAcquisitionLedger() noexcept;
        AssetAcquisitionLedger(AssetAcquisitionLedger&&) noexcept;
        AssetAcquisitionLedger& operator=(AssetAcquisitionLedger&&) noexcept;
        ~AssetAcquisitionLedger() noexcept;

        AssetAcquisitionLedger(const AssetAcquisitionLedger&) = delete;
        AssetAcquisitionLedger& operator=(const AssetAcquisitionLedger&) = delete;

        [[nodiscard]] bool IsEmpty() const noexcept;
        [[nodiscard]] AssetAcquisitionLedgerKind GetKind() const noexcept;
        [[nodiscard]] const AssetAcquisitionRecord* GetScene() const noexcept;
        [[nodiscard]] std::span<const AssetAcquisitionRecord>
        GetDependencies() const noexcept;

    private:
        struct State;

        explicit AssetAcquisitionLedger(Ant::SharedPtr<State> state) noexcept;

        Ant::SharedPtr<State> m_State;

        friend class AssetManager;
        friend class AssetStateCommitPermit;
        friend class PreparedAssetAcquisitionPublication;
    };

    struct AssetAcquisitionBatchRequest final
    {
        std::optional<AssetReference> m_Scene;
        std::span<const std::byte> m_AuthoritativeSceneContent;
        const AssetAcquisitionLedger* m_CurrentLedger = nullptr;
    };

    struct PrefabContentUpdateRequest final
    {
        AssetRegistry* m_Registry = nullptr;
        AssetReference m_Asset;
        std::span<const std::byte> m_AuthoritativeContent;
    };

    struct PathlessSceneDependencyAcquisitionRequest final
    {
        std::span<const std::byte> m_AuthoritativeSceneContent;
        const AssetAcquisitionLedger* m_CurrentLedger = nullptr;
        const PrefabContentUpdateRequest* m_PrefabUpdate = nullptr;
    };

    enum class AssetAcquisitionPrepareErrorCode : std::uint8_t
    {
        None,
        InvalidSceneReference,
        AuthoritativeSceneContentRequired,
        CandidateAuthoritativeContentMismatch,
        DependencyExtractionFailed,
        RegistryMutationViolation,
        InvalidDependencyReference,
        DuplicateRequestedIdentity,
        MissingRegistryEntry,
        TypeMismatch,
        MissingImporter,
        ImportFailure,
        ImporterOwnershipViolation,
        DependencyCycle,
        DependencyDepthExceeded,
        WrongCurrentLedger,
        CurrentLedgerAlreadyRetired,
        ManagerBusy,
        DeferredCleanupPending,
        RegistryChanged,
        CacheConflict,
        ReferenceCountOverflow,
        HandleCapacityOverflow,
        AllocationFailed,
    };

    struct AssetAcquisitionPrepareFailure final
    {
        AssetAcquisitionPrepareErrorCode m_Code =
            AssetAcquisitionPrepareErrorCode::None;
        AssetReference m_FailingReference;
        std::string m_Message;
    };

    class PreparedAssetAcquisitionPublication final
    {
    public:
        PreparedAssetAcquisitionPublication(
            PreparedAssetAcquisitionPublication&&) noexcept;
        PreparedAssetAcquisitionPublication& operator=(
            PreparedAssetAcquisitionPublication&&) noexcept;
        ~PreparedAssetAcquisitionPublication() noexcept;

        PreparedAssetAcquisitionPublication(
            const PreparedAssetAcquisitionPublication&) = delete;
        PreparedAssetAcquisitionPublication& operator=(
            const PreparedAssetAcquisitionPublication&) = delete;

        [[nodiscard]] bool IsPrepared() const noexcept;
        [[nodiscard]] AssetAcquisitionLedgerKind GetPreparedLedgerKind() const noexcept;
        [[nodiscard]] const AssetAcquisitionRecord* GetPreparedScene() const noexcept;
        [[nodiscard]] std::span<const AssetAcquisitionRecord>
        GetPreparedDependencies() const noexcept;
        [[nodiscard]] std::span<const std::byte>
        GetOwnedAuthoritativeSceneContent() const noexcept;
        [[nodiscard]] std::array<std::byte, 32>
        GetAuthoritativeSceneContentDigest() const noexcept;
        void Abort() noexcept;

    private:
        struct State;

        explicit PreparedAssetAcquisitionPublication(Ant::UniquePtr<State> state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class AssetManager;
        friend class AssetStateCommitPermit;
    };

    using AssetAcquisitionPreparation = Ant::Result<
        PreparedAssetAcquisitionPublication,
        AssetAcquisitionPrepareFailure>;
}
