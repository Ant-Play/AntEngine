#pragma once

#include "AssetDocument.h"
#include "SerializationResult.h"

#include <optional>
#include <string_view>

namespace Ant::Serialization
{
    class AssetSerializer final
    {
    public:
        [[nodiscard]] static AssetSaveResult SaveMaterial(const MaterialAssetDocument& document);
        [[nodiscard]] static MaterialAssetLoadResult LoadMaterial(const std::string& text);
        [[nodiscard]] static MaterialAssetLoadResult LoadMaterial(
            const std::string& text,
            const std::string& sourceName);
        [[nodiscard]] static Ant::Status EditMaterialOverride(MaterialAssetDocument& document,
            std::string_view name, std::optional<std::string_view> value);
    };
}
