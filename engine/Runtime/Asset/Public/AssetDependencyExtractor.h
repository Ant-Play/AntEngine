#pragma once

#include "AssetData.h"
#include "Misc/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Asset
{
    enum class AssetDependencyExtractionRootKind : std::uint8_t
    {
        RegisteredAsset,
        PathlessAuthoritativeScene,
    };

    struct AssetDependencyExtractionRequest final
    {
        const AssetData& m_AssetData;
        std::span<const std::byte> m_AuthoritativeContent;
        AssetDependencyExtractionRootKind m_RootKind =
            AssetDependencyExtractionRootKind::RegisteredAsset;
    };

    enum class AssetDependencyExtractionErrorCode : std::uint8_t
    {
        None,
        UnsupportedType,
        InvalidContent,
        AllocationFailed,
        ExtractorException,
        // A single source file failed parsing, migration or schema validation.
        InvalidSourceFile,
    };

    struct AssetDependencyExtractionError final
    {
        AssetDependencyExtractionErrorCode m_Code =
            AssetDependencyExtractionErrorCode::None;
        std::string m_Message;
    };

    using AssetDependencyExtractionResult = Ant::Result<
        std::vector<AssetReference>,
        AssetDependencyExtractionError>;

    struct AssetContentDescription final
    {
        std::vector<AssetReference> m_Dependencies;
        AssetId m_EmbeddedId;
    };

    using AssetContentDescriptionResult = Ant::Result<AssetContentDescription, AssetDependencyExtractionError>;

    struct AuthoritativeAssetDependencyPreparation final
    {
        AssetData m_CanonicalData;
        std::vector<AssetReference> m_Dependencies;
        std::span<const std::byte> m_EffectiveContent;
        std::array<std::byte, 32> m_ContentDigest{};
        std::uint64_t m_ExtractorConfigurationRevision = 0;
        bool m_bBorrowedFromCandidate = false;
    };

    using AuthoritativeAssetDependencyPreparationResult = Ant::Result<
        AuthoritativeAssetDependencyPreparation,
        AssetDependencyExtractionError>;

    enum class AssetDependencyExtractorRegistrationStatus : std::uint8_t
    {
        Registered,
        NullExtractor,
        UnknownAssetType,
        TypeConflict,
        DuplicateAssetType,
        RegistryBusy,
        AllocationFailed,
    };

    struct AssetDependencyExtractorRegistrationResult final
    {
        AssetDependencyExtractorRegistrationStatus m_Status =
            AssetDependencyExtractorRegistrationStatus::NullExtractor;
        std::string m_Message;

        [[nodiscard]] bool IsRegistered() const noexcept
        {
            return m_Status == AssetDependencyExtractorRegistrationStatus::Registered;
        }
    };

    class IAssetDependencyExtractor
    {
    public:
        virtual ~IAssetDependencyExtractor() noexcept = default;

        [[nodiscard]] virtual AssetType GetAssetType() const noexcept = 0;
        [[nodiscard]] virtual AssetDependencyExtractionResult ExtractDependencies(
            const AssetDependencyExtractionRequest& request) const = 0;
        [[nodiscard]] virtual AssetContentDescriptionResult DescribeContent(
            const AssetDependencyExtractionRequest& request) const
        {
            auto dependencies = ExtractDependencies(request);
            if (!dependencies.HasValue())
            {
                return AssetContentDescriptionResult::Failure(std::move(dependencies.GetError()));
            }
            return AssetContentDescriptionResult::Success({
                .m_Dependencies = std::move(dependencies.GetValue()),
            });
        }
    };
}
