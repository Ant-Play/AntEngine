#pragma once

#include "AssetData.h"
#include "Handles/Handle.h"
#include "Templates/SharedPtr.h"

#include <cstdint>
#include <vector>

namespace Ant::Asset
{
    class HeightfieldAsset;
    class MaterialAsset;
    class StaticMeshAsset;
    class TextureAsset;
    struct VirtualAssetIndex;
}

namespace Ant::Serialization
{
    struct SceneDocument;
    struct PrefabDocument;
}

namespace Ant::Script
{
    struct ScriptProgram;
}

namespace Ant::Asset
{
    struct AssetHandleTag final
    {
    };

    using AssetHandle = Ant::Core::Handle<AssetHandleTag>;

    struct LoadedAsset final
    {
        LoadedAsset() = default;
        LoadedAsset(LoadedAsset&&) noexcept = default;
        LoadedAsset& operator=(LoadedAsset&&) noexcept = default;

        LoadedAsset(const LoadedAsset&) = delete;
        LoadedAsset& operator=(const LoadedAsset&) = delete;

        AssetData m_Data;
        AssetType m_Type = AssetType::Unknown;
        Ant::SharedPtr<StaticMeshAsset> m_StaticMesh;
        Ant::SharedPtr<MaterialAsset> m_Material;
        Ant::SharedPtr<TextureAsset> m_Texture;
        Ant::SharedPtr<const HeightfieldAsset> m_Heightfield;
        Ant::SharedPtr<const VirtualAssetIndex> m_VirtualAsset;
        Ant::SharedPtr<const Ant::Serialization::SceneDocument> m_SceneDocument;
        Ant::SharedPtr<const Ant::Script::ScriptProgram> m_ScriptProgram;
        Ant::SharedPtr<const Ant::Serialization::PrefabDocument> m_PrefabDocument;
        std::vector<AssetHandle> m_DependentHandles;
        std::vector<AssetHandle> m_MeshSectionMaterials;
        std::uint32_t m_ReferenceCount = 1;
    };
}
