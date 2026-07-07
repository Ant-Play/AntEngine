#include "EditorAssetBrowserModel.h"

#include "AntMeshLoader.h"
#include "AssetSerializer.h"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <utility>

namespace Ant::Editor
{
    void EditorAssetBrowserModel::SetRoots(std::vector<std::filesystem::path> roots)
    {
        m_Roots = std::move(roots);
    }

    void EditorAssetBrowserModel::Refresh()
    {
        m_Entries.clear();
        for (const std::filesystem::path& root : m_Roots)
        {
            std::error_code error;
            if (!std::filesystem::exists(root, error) || !std::filesystem::is_directory(root, error))
            {
                continue;
            }

            for (const std::filesystem::directory_entry& entry :
                std::filesystem::recursive_directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, error))
            {
                if (error)
                {
                    break;
                }

                if (!entry.is_regular_file(error) || error)
                {
                    error.clear();
                    continue;
                }

                const std::filesystem::path path = entry.path();
                EditorAssetKind kind = EditorAssetKind::Unknown;
                if (path.extension() == ".antmesh")
                {
                    kind = EditorAssetKind::StaticMesh;
                }
                else if (path.extension() == ".antmat")
                {
                    kind = EditorAssetKind::MaterialDocument;
                }
                else if (path.extension() == ".antscene")
                {
                    kind = EditorAssetKind::SceneDocument;
                }
                else if (path.extension() == ".anttex")
                {
                    kind = EditorAssetKind::TextureDocument;
                }

                if (kind != EditorAssetKind::Unknown)
                {
                    m_Entries.push_back(EditorAssetEntry{
                        .m_Path = path,
                        .m_DisplayName = path.filename().string(),
                        .m_Kind = kind,
                    });
                }
            }
        }

        std::sort(
            m_Entries.begin(),
            m_Entries.end(),
            [](const EditorAssetEntry& lhs, const EditorAssetEntry& rhs)
            {
                return lhs.m_DisplayName < rhs.m_DisplayName;
            });
    }

    const std::vector<EditorAssetEntry>& EditorAssetBrowserModel::GetEntries() const noexcept
    {
        return m_Entries;
    }

    EditorAssetLoadResult EditorAssetBrowserModel::LoadMesh(const EditorAssetEntry& entry) const
    {
        Ant::Asset::AntMeshLoadResult loadResult = Ant::Asset::LoadAntMesh(entry.m_Path);
        if (!loadResult.IsValid())
        {
            return EditorAssetLoadResult{
                .m_bSuccess = false,
                .m_StaticMesh = nullptr,
                .m_ErrorMessage = loadResult.GetErrorMessage(),
            };
        }

        return EditorAssetLoadResult{
            .m_bSuccess = true,
            .m_StaticMesh = std::make_shared<Ant::Asset::StaticMeshAsset>(loadResult.GetAsset()),
            .m_ErrorMessage = {},
        };
    }

    EditorMaterialAssetLoadResult EditorAssetBrowserModel::LoadMaterial(const EditorAssetEntry& entry) const
    {
        std::ifstream input(entry.m_Path);
        if (!input)
        {
            EditorMaterialAssetLoadResult result;
            result.m_Diagnostics.AddError("failed to open material document: " + entry.m_Path.string());
            return result;
        }

        const std::string text{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>() };
        Ant::Serialization::MaterialAssetLoadResult loadResult =
            Ant::Serialization::AssetSerializer::LoadMaterial(text, entry.m_Path.string());
        return EditorMaterialAssetLoadResult{
            .m_bSuccess = !loadResult.m_Diagnostics.HasErrors(),
            .m_Document = loadResult.m_Document,
            .m_Diagnostics = std::move(loadResult.m_Diagnostics),
        };
    }
}
