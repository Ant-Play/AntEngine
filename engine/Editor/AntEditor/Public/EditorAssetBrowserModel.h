#pragma once

#include "AssetData.h"
#include "AssetDocument.h"
#include "AssetHandle.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "SerializationDiagnostics.h"

#include <filesystem>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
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

    // Indices refer to a single browser revision. Saved references are indexed without loading assets.
    class EditorAssetGraph final
    {
    public:
        struct Link
        {
            std::size_t m_Index;
            unsigned m_Depth;
            std::size_t m_Via;
            std::string m_Error;
        };
        void Build(std::span<const EditorAssetEntry> entries);
        [[nodiscard]] std::optional<std::size_t> Find(std::string_view path) const;
        [[nodiscard]] std::vector<Link> Traverse(std::size_t root,bool incoming,unsigned depth) const;
    private:
        struct Neighbors
        {
            std::vector<std::size_t> m_Referencers,m_Dependencies;
            std::vector<std::string> m_Missing;
        };
        std::map<std::string,std::size_t,std::less<>> m_ByPath;
        std::vector<Neighbors> m_Nodes;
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
        [[nodiscard]] std::uint64_t Revision() const noexcept { return m_Revision; }
        // LoadAsset transfers one manager acquisition to the caller. PreviewAsset
        // borrows its result from a single browser-owned preview slot.
        [[nodiscard]] EditorAssetLoadResult LoadAsset(const EditorAssetEntry& entry);
        [[nodiscard]] EditorAssetLoadResult PreviewAsset(const EditorAssetEntry& entry);
        [[nodiscard]] EditorAssetLoadResult LoadMesh(const EditorAssetEntry& entry);
        [[nodiscard]] EditorMaterialAssetLoadResult LoadMaterial(const EditorAssetEntry& entry);

    private:
        const Ant::Asset::AssetRegistry* m_Registry = nullptr;
        Ant::Asset::AssetManager* m_AssetManager = nullptr;
        std::uint64_t m_Revision=0;
        std::vector<EditorAssetEntry> m_Entries;
        Ant::Asset::AssetHandle m_Preview;
    };
}
