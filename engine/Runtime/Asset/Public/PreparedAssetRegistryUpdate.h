#pragma once

#include "AssetData.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace Ant::Asset
{
    class AssetManager;
    class AssetRegistry;

    enum class AssetDiagnosticSeverity
    {
        Warning,
        Error,
    };

    struct AssetDiagnostic final
    {
        AssetDiagnosticSeverity m_Severity = AssetDiagnosticSeverity::Warning;
        std::string m_Message;
        std::filesystem::path m_SourceFile;
        AssetPath m_AssetPath;
    };

    enum class AssetRegistryPrepareErrorCode : std::uint8_t
    {
        None,
        RegistryBusy,
        InvalidRoot,
        FilesystemFailure,
        InvalidAssetPath,
        MetadataIoFailure,
        InvalidAssetType,
        MissingAuthoritativeContent,
        DependencyOpenFailure,
        DependencyExtractionFailure,
        DuplicatePath,
        DuplicatePersistentId,
        CapacityOverflow,
        AllocationFailed,
    };

    struct AssetRegistryPrepareFailure final
    {
        AssetRegistryPrepareErrorCode m_Code = AssetRegistryPrepareErrorCode::None;
        std::vector<AssetDiagnostic> m_Diagnostics;
    };

    enum class AssetRegistryPublishStatus : std::uint8_t
    {
        InvalidOrConsumedToken,
        WrongRegistry,
        StaleSnapshot,
        ExtractorConfigurationChanged,
        RegistryBusy,
        PairedManagerPublicationRequired,
        Published,
    };

    class PreparedAssetRegistryPublication final
    {
    public:
        PreparedAssetRegistryPublication(PreparedAssetRegistryPublication&&) noexcept;
        PreparedAssetRegistryPublication& operator=(
            PreparedAssetRegistryPublication&&) noexcept;
        ~PreparedAssetRegistryPublication() noexcept;

        PreparedAssetRegistryPublication(const PreparedAssetRegistryPublication&) = delete;
        PreparedAssetRegistryPublication& operator=(
            const PreparedAssetRegistryPublication&) = delete;

        [[nodiscard]] bool IsPrepared() const noexcept;
        [[nodiscard]] std::uint64_t GetPublishedRevision() const noexcept;
        [[nodiscard]] const std::vector<AssetDiagnostic>& GetDiagnostics() const noexcept;

    private:
        struct State;

        explicit PreparedAssetRegistryPublication(Ant::UniquePtr<State> state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class AssetManager;
        friend class AssetRegistry;
        friend class PreparedAssetManagerRebind;
        friend class AssetStateCommitPermit;
    };

    using AssetRegistryPublicationPreparation = Ant::Result<
        PreparedAssetRegistryPublication,
        AssetRegistryPrepareFailure>;
}
