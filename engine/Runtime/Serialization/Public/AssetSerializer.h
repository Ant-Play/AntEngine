#pragma once

#include "AssetDocument.h"
#include "SerializationResult.h"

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
    };
}
