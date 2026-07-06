#pragma once

#include "StaticMeshAsset.h"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace Ant::Editor
{
    struct EditorAssetEntry
    {
        std::filesystem::path m_Path;
        std::string m_DisplayName;
    };

    struct EditorAssetLoadResult
    {
        bool m_bSuccess = false;
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
        std::string m_ErrorMessage;
    };

    class EditorAssetBrowserModel final
    {
    public:
        void SetRoots(std::vector<std::filesystem::path> roots);
        void Refresh();
        [[nodiscard]] const std::vector<EditorAssetEntry>& GetEntries() const noexcept;
        [[nodiscard]] EditorAssetLoadResult LoadMesh(const EditorAssetEntry& entry) const;

    private:
        std::vector<std::filesystem::path> m_Roots;
        std::vector<EditorAssetEntry> m_Entries;
    };
}
