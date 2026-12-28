#pragma once

#include "AssetHandle.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>

namespace Ant::Asset
{
    [[nodiscard]] Ant::Result<std::string, std::string> ReadAssetSourceFile(
        const std::filesystem::path& source, std::size_t maxBytes = std::numeric_limits<std::size_t>::max());

    struct AssetImportRequest final
    {
        AssetData m_Data;
        std::span<const std::byte> m_AuthoritativeContent;
        bool m_bHasAuthoritativeContent = false;

        [[nodiscard]] Ant::Result<std::string, std::string> ReadText() const;
    };

    struct AssetImportResult final
    {
        bool m_bSuccess = false;
        std::string m_ErrorMessage;
        LoadedAsset m_LoadedAsset;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
    };

    using AssetImportCallback = std::function<AssetImportResult(const AssetImportRequest&)>;

    class IAssetDecoder
    {
    public:
        virtual ~IAssetDecoder() = default;
        [[nodiscard]] virtual AssetImportResult Import(const AssetData& data,
            std::optional<std::span<const std::byte>> authoritativeContent = std::nullopt) const = 0;
        [[nodiscard]] virtual bool HasImporter(AssetType type, const std::filesystem::path& sourceFile) const = 0;
    };

    class AssetImporter final : public IAssetDecoder
    {
    public:
        static AssetImporter CreateDefault();

        void Register(AssetType type, std::string extension, AssetImportCallback callback);
        [[nodiscard]] AssetImportResult Import(
            const AssetData& data,
            std::optional<std::span<const std::byte>> authoritativeContent = std::nullopt) const override;
        [[nodiscard]] bool HasImporter(AssetType type, const std::filesystem::path& sourceFile) const override;

    private:
        [[nodiscard]] std::string MakeKey(AssetType type, const std::filesystem::path& sourceFile) const;

        std::map<std::string, AssetImportCallback> m_Callbacks;
    };
}
