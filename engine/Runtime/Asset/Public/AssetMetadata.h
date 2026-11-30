#pragma once

#include "AssetData.h"
#include "Misc/Result.h"

#include <cstdint>
#include <filesystem>
#include <istream>
#include <string>

namespace Ant::Asset
{
    struct AssetMetadata final
    {
        int m_FileVersion = 1;
        AssetId m_Id;
        AssetType m_Type = AssetType::Unknown;
        std::map<std::string, std::string> m_Tags;
        std::vector<AssetReference> m_Dependencies;
    };

    struct AssetMetadataLoadResult final
    {
        AssetMetadata m_Metadata;
        bool m_bSuccess = false;
        bool m_bIoFailure = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] bool IsIoFailure() const noexcept { return m_bIoFailure; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    class AssetMetadataSerializer final
    {
    public:
        enum class DependencySource { Sidecar, AssetContent };
        [[nodiscard]] static AssetMetadataLoadResult LoadFromFile(
            const std::filesystem::path& path, DependencySource dependencies = DependencySource::Sidecar);
        [[nodiscard]] static AssetMetadataLoadResult LoadFromStream(
            std::istream& input,
            const std::string& sourceName = {});
        [[nodiscard]] static AssetMetadataLoadResult LoadFromStream(
            std::istream& input,
            std::uintmax_t expectedByteCount,
            const std::string& sourceName = {});
        [[nodiscard]] static AssetMetadataLoadResult LoadFromText(
            const std::string& text,
            const std::string& sourceName = {},
            DependencySource dependencies = DependencySource::Sidecar);
        [[nodiscard]] static std::string SaveToText(const AssetMetadata& metadata);
        [[nodiscard]] static Ant::Status SaveToFile(
            const std::filesystem::path& path,
            const AssetMetadata& metadata);
    };
}
