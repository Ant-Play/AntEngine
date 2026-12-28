#pragma once

#include "AssetId.h"
#include "AssetPath.h"
#include "AssetType.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::ContentImport
{
    inline constexpr unsigned ImporterVersion = 2;

    struct ImportRequest final
    {
        std::filesystem::path m_Source;
        std::filesystem::path m_Destination;
        std::filesystem::path m_MappingFile;
        bool m_bLinearTexture = false;
        std::string m_AssetPrefix;
        std::filesystem::path m_IdentitySeedFile;
    };

    struct ImportedAsset final
    {
        std::string m_Key;
        std::string m_Locator;
        Ant::Asset::AssetId m_Id;
        std::filesystem::path m_File;
        Ant::Asset::AssetPath m_AssetPath;
        Ant::Asset::AssetType m_Type = Ant::Asset::AssetType::Unknown;
        std::string m_DisplayName;
    };

    struct ImportSourceDependency final
    {
        std::filesystem::path m_File;
        std::string m_Digest;
    };

    struct ImportResult final
    {
        bool m_bPublished = false;
        std::string m_ErrorMessage;
        std::vector<ImportedAsset> m_Assets;
        std::vector<ImportSourceDependency> m_SourceDependencies;
        std::optional<std::vector<std::string>> m_UnusedIdentitySeedKeys;
    };

    [[nodiscard]] ImportResult Import(const ImportRequest& request);
    [[nodiscard]] std::string WriteImportResult(const ImportResult& result);
} // namespace Ant::ContentImport
