#include "AssetType.h"

#include <algorithm>
#include <cctype>

namespace Ant::Asset
{
    const char* AssetTypeToString(AssetType type) noexcept
    {
        switch (type)
        {
        case AssetType::StaticMesh:
            return "StaticMesh";
        case AssetType::Material:
            return "Material";
        case AssetType::Texture:
            return "Texture";
        case AssetType::Scene:
            return "Scene";
        case AssetType::Script:
            return "Script";
        case AssetType::Prefab:
            return "Prefab";
        case AssetType::Heightfield:
            return "Heightfield";
        case AssetType::Unknown:
        default:
            return "Unknown";
        }
    }

    Ant::Result<AssetType, std::string> ParseAssetType(std::string_view text)
    {
        if (text == "StaticMesh")
        {
            return Ant::Success<AssetType, std::string>(AssetType::StaticMesh);
        }
        if (text == "Material")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Material);
        }
        if (text == "Texture")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Texture);
        }
        if (text == "Scene")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Scene);
        }
        if (text == "Script")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Script);
        }
        if (text == "Prefab")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Prefab);
        }
        if (text == "Heightfield")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Heightfield);
        }
        if (text == "Unknown")
        {
            return Ant::Success<AssetType, std::string>(AssetType::Unknown);
        }
        return Ant::Failure<AssetType, std::string>("unknown asset type '" + std::string(text) + "'");
    }

    AssetType InferAssetTypeFromExtension(const std::filesystem::path& path)
    {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char value)
        {
            return static_cast<char>(std::tolower(value));
        });

        if (extension == ".antmesh")
        {
            return AssetType::StaticMesh;
        }
        if (extension == ".antmat")
        {
            return AssetType::Material;
        }
        if (extension == ".anttex")
        {
            return AssetType::Texture;
        }
        if (extension == ".antscene")
        {
            return AssetType::Scene;
        }
        if (extension == ".antscript" || extension == ".antbc")
        {
            return AssetType::Script;
        }
        if (extension == ".antprefab")
        {
            return AssetType::Prefab;
        }
        if (extension == ".antheight")
        {
            return AssetType::Heightfield;
        }
        return AssetType::Unknown;
    }
}
