#pragma once

#include "AssetDocument.h"
#include "SerializationDiagnostics.h"
#include "StaticMeshAsset.h"
#include "Templates/SharedPtr.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Ant::Editor
{
    enum class EditorAssetKind
    {
        Unknown,
        StaticMesh,
        MaterialDocument,
        SceneDocument,
        TextureDocument,
    };

    struct EditorAssetEntry
    {
        std::filesystem::path m_Path;
        std::string m_DisplayName;
        EditorAssetKind m_Kind = EditorAssetKind::Unknown;
    };

    struct EditorAssetLoadResult
    {
        bool m_bSuccess = false;
        Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
        std::string m_ErrorMessage;
    };

    struct EditorMaterialAssetLoadResult
    {
        bool m_bSuccess = false;
        Ant::Serialization::MaterialAssetDocument m_Document;
        Ant::Serialization::SerializationDiagnostics m_Diagnostics;
    };

    class EditorAssetBrowserModel final
    {
    public:
        void SetRoots(std::vector<std::filesystem::path> roots);
        void Refresh();
        [[nodiscard]] const std::vector<EditorAssetEntry>& GetEntries() const noexcept;
        [[nodiscard]] EditorAssetLoadResult LoadMesh(const EditorAssetEntry& entry) const;
        [[nodiscard]] EditorMaterialAssetLoadResult LoadMaterial(const EditorAssetEntry& entry) const;

    private:
        std::vector<std::filesystem::path> m_Roots;
        std::vector<EditorAssetEntry> m_Entries;
    };
}
