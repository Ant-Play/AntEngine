#pragma once

#include "Misc/Result.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace Ant::Asset
{
    enum class AssetType
    {
        Unknown,
        StaticMesh,
        Material,
        Texture,
        Scene,
        Script,
        Prefab,
        Heightfield,
    };

    [[nodiscard]] const char* AssetTypeToString(AssetType type) noexcept;
    [[nodiscard]] Ant::Result<AssetType, std::string> ParseAssetType(std::string_view text);
    [[nodiscard]] AssetType InferAssetTypeFromExtension(const std::filesystem::path& path);
}
