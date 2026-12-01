#pragma once

#include "AssetData.h"
#include "AssetDocument.h"
#include "AssetHandle.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "SerializationDiagnostics.h"

#include <filesystem>
#include <map>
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
        PrefabDocument,
    };

    struct EditorAssetEntry
    {
        std::filesystem::path m_Path;
        std::string m_DisplayName;
        EditorAssetKind m_Kind = EditorAssetKind::Unknown;
        Ant::Asset::AssetData m_Data;
        Ant::Asset::AssetType m_Type = Ant::Asset::AssetType::Unknown;
        std::string m_AssetPathText;
        std::string m_IdText;
        bool m_bHasPersistentMetadata = false;
        bool m_bLoaded = false;
        bool m_bHasWarning = false;
    };

    struct EditorAssetLoadResult
    {
        bool m_bSuccess = false;
        Ant::Asset::AssetHandle m_Handle;
        Ant::Asset::AssetType m_Type = Ant::Asset::AssetType::Unknown;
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
        EditorAssetBrowserModel() = default;
        ~EditorAssetBrowserModel();
        EditorAssetBrowserModel(const EditorAssetBrowserModel&) = delete;
        EditorAssetBrowserModel& operator=(const EditorAssetBrowserModel&) = delete;
        void SetRegistry(const Ant::Asset::AssetRegistry* registry);
        void SetAssetManager(Ant::Asset::AssetManager* assetManager);
        void RefreshFromRegistry();
        void Refresh();
        [[nodiscard]] const std::vector<EditorAssetEntry>& GetEntries() const noexcept;
        [[nodiscard]] std::size_t GetDiagnosticsCount() const noexcept;
        // LoadAsset transfers one manager acquisition to the caller. PreviewAsset
        // borrows its result from a single browser-owned preview slot.
        [[nodiscard]] EditorAssetLoadResult LoadAsset(const EditorAssetEntry& entry);
        [[nodiscard]] EditorAssetLoadResult PreviewAsset(const EditorAssetEntry& entry);
        [[nodiscard]] EditorAssetLoadResult LoadMesh(const EditorAssetEntry& entry);
        [[nodiscard]] EditorMaterialAssetLoadResult LoadMaterial(const EditorAssetEntry& entry);

    private:
        const Ant::Asset::AssetRegistry* m_Registry = nullptr;
        Ant::Asset::AssetManager* m_AssetManager = nullptr;
        std::vector<EditorAssetEntry> m_Entries;
        Ant::Asset::AssetHandle m_Preview;
    };
}
