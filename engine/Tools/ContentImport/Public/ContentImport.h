#pragma once

#include "AssetId.h"
#include "AssetPath.h"
#include "AssetType.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::ContentImport
{
    inline constexpr unsigned ImporterVersion = 1;

    struct ImportRequest final
    {
        std::filesystem::path m_Source;
        std::filesystem::path m_Destination;
        std::filesystem::path m_MappingFile;
        bool m_bLinearTexture = false;
        std::string m_AssetPrefix;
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
    };

    [[nodiscard]] ImportResult Import(const ImportRequest& request);
    [[nodiscard]] std::string WriteImportResult(const ImportResult& result);
} // namespace Ant::ContentImport
