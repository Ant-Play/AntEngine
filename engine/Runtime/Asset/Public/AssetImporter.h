#pragma once

#include "AssetHandle.h"

#include <filesystem>
#include <functional>
#include <map>
#include <string>

namespace Ant::Asset
{
    struct AssetImportRequest final
    {
        AssetData m_Data;
    };

    struct AssetImportResult final
    {
        bool m_bSuccess = false;
        std::string m_ErrorMessage;
        LoadedAsset m_LoadedAsset;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
    };

    using AssetImportCallback = std::function<AssetImportResult(const AssetImportRequest&)>;

    class AssetImporter final
    {
    public:
        static AssetImporter CreateDefault();

        void Register(AssetType type, std::string extension, AssetImportCallback callback);
        [[nodiscard]] AssetImportResult Import(const AssetData& data) const;
        [[nodiscard]] bool HasImporter(AssetType type, const std::filesystem::path& sourceFile) const;

    private:
        [[nodiscard]] std::string MakeKey(AssetType type, const std::filesystem::path& sourceFile) const;

        std::map<std::string, AssetImportCallback> m_Callbacks;
    };
}
