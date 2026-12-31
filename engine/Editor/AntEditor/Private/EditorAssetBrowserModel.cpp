#include "EditorAssetBrowserModel.h"

#include "AssetSerializer.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        EditorAssetKind ToEditorAssetKind(Ant::Asset::AssetType type) noexcept
        {
            switch (type)
            {
            case Ant::Asset::AssetType::StaticMesh:
                return EditorAssetKind::StaticMesh;
            case Ant::Asset::AssetType::Material:
                return EditorAssetKind::MaterialDocument;
            case Ant::Asset::AssetType::Scene:
                return EditorAssetKind::SceneDocument;
            case Ant::Asset::AssetType::Texture:
                return EditorAssetKind::TextureDocument;
            case Ant::Asset::AssetType::Prefab:
                return EditorAssetKind::PrefabDocument;
            case Ant::Asset::AssetType::Unknown:
            default:
                return EditorAssetKind::Unknown;
            }
        }
    }

    void EditorAssetBrowserModel::SetRegistry(const Ant::Asset::AssetRegistry* registry)
    {
        m_Registry = registry;
    }

    void EditorAssetBrowserModel::SetAssetManager(Ant::Asset::AssetManager* assetManager)
    {
        if (m_AssetManager == assetManager) return;
        if (m_AssetManager && m_Preview.IsValid()) (void)m_AssetManager->Release(m_Preview);
        m_Preview = {};
        m_AssetManager = assetManager;
    }

    EditorAssetBrowserModel::~EditorAssetBrowserModel()
    {
        SetAssetManager(nullptr);
    }

    void EditorAssetGraph::Build(std::span<const EditorAssetEntry> entries)
    {
        m_Nodes.clear();
        m_Nodes.resize(entries.size());
        m_ByPath.clear();
        std::map<std::string,std::size_t,std::less<>> ids;
        for(std::size_t n=0;n<entries.size();++n)
        {
            m_ByPath.emplace(entries[n].m_AssetPathText,n);
            if(!entries[n].m_IdText.empty()) ids.emplace(entries[n].m_IdText,n);
        }
        for(std::size_t n=0;n<entries.size();++n)
        {
            auto& node=m_Nodes[n];
            for(const auto& reference:entries[n].m_Data.m_Dependencies)
            {
                // Do not link a replacement asset at a stale path when the persistent ID is gone.
                const auto& index=reference.IsPersistent()?ids:m_ByPath;
                const auto key=reference.IsPersistent()?reference.GetId().ToString():reference.GetAssetPath().ToString();
                const auto found=index.find(key);
                const auto hint=reference.GetTypeHint();
                if(found==index.end() || (hint!=Asset::AssetType::Unknown && entries[found->second].m_Type!=hint))
                {
                    const auto& path=reference.GetPath();
                    node.m_Missing.push_back((found==index.end()?"Missing   ":"Wrong type   ")+
                                             (path.empty()?key:path));
                    continue;
                }
                node.m_Dependencies.push_back(found->second);
            }
            auto unique=[](auto& list){
                std::sort(list.begin(),list.end());
                list.erase(std::unique(list.begin(),list.end()),list.end());
            };
            unique(node.m_Dependencies);
            unique(node.m_Missing);
            for(const auto target:node.m_Dependencies) m_Nodes[target].m_Referencers.push_back(n);
        }
    }

    std::optional<std::size_t> EditorAssetGraph::Find(std::string_view path) const
    {
        if(const auto it=m_ByPath.find(path);it!=m_ByPath.end()) return it->second;
        return std::nullopt;
    }

    std::vector<EditorAssetGraph::Link> EditorAssetGraph::Traverse(std::size_t root,bool incoming,unsigned depth) const
    {
        std::vector<Link> result;
        if(root>=m_Nodes.size() || !depth) return result;
        std::vector<bool> discovered(m_Nodes.size(),false);
        discovered[root]=true;
        std::vector<std::size_t> queue{root};
        std::size_t cursor=0;
        for(unsigned level=1;level<=depth && cursor<queue.size();++level)
        {
            const auto end=queue.size();
            for(;cursor<end;++cursor)
            {
                const auto index=queue[cursor];
                const auto& node=m_Nodes[index];
                for(const auto next:incoming?node.m_Referencers:node.m_Dependencies)
                {
                    if(discovered[next]) continue;
                    discovered[next]=true;
                    queue.push_back(next);
                    result.push_back({next,level,index,{}});
                }
                if(!incoming)
                    for(const auto& problem:node.m_Missing)
                        result.push_back({m_Nodes.size(),level,index,problem});
            }
        }
        return result;
    }

    void EditorAssetBrowserModel::RefreshFromRegistry()
    {
        ++m_Revision;
        m_Entries.clear();
        if (m_Registry == nullptr)
        {
            return;
        }

        const std::vector<Ant::Asset::AssetData> assets = m_Registry->EnumerateAssets();
        m_Entries.reserve(assets.size());
        for (const Ant::Asset::AssetData& asset : assets)
        {
            const Ant::Asset::AssetHandle loadedHandle =
                m_AssetManager != nullptr
                    ? m_AssetManager->FindLoadedHandle(asset.m_Path)
                    : Ant::Asset::AssetHandle{};
            const bool bLoaded = loadedHandle.IsValid();
            m_Entries.push_back(EditorAssetEntry{
                .m_Path = asset.m_SourceFile,
                .m_DisplayName = asset.m_DisplayName,
                .m_Kind = ToEditorAssetKind(asset.m_Type),
                .m_Data = asset,
                .m_Type = asset.m_Type,
                .m_AssetPathText = asset.m_Path.ToString(),
                .m_IdText = asset.m_Id.IsPersistent() ? asset.m_Id.ToString() : std::string(),
                .m_bHasPersistentMetadata = asset.m_bHasPersistentMetadata,
                .m_bLoaded = bLoaded,
                .m_bHasWarning = !asset.m_Id.IsPersistent() || !asset.m_SourceContentError.empty(),
            });
        }

        std::sort(
            m_Entries.begin(),
            m_Entries.end(),
            [](const EditorAssetEntry& lhs, const EditorAssetEntry& rhs)
            {
                if (lhs.m_AssetPathText != rhs.m_AssetPathText)
                {
                    return lhs.m_AssetPathText < rhs.m_AssetPathText;
                }
                return lhs.m_DisplayName < rhs.m_DisplayName;
            });
    }

    void EditorAssetBrowserModel::Refresh()
    {
        RefreshFromRegistry();
    }

    const std::vector<EditorAssetEntry>& EditorAssetBrowserModel::GetEntries() const noexcept
    {
        return m_Entries;
    }

    std::size_t EditorAssetBrowserModel::GetDiagnosticsCount() const noexcept
    {
        return m_Registry != nullptr ? m_Registry->GetDiagnostics().size() : 0;
    }

    EditorAssetLoadResult EditorAssetBrowserModel::LoadAsset(const EditorAssetEntry& entry)
    {
        if (m_AssetManager == nullptr)
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = "asset manager is not available" };
        }

        Ant::Asset::AssetLoadResult loadResult = m_AssetManager->Load(entry.m_Data.m_Path);
        if (!loadResult.IsValid())
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = loadResult.GetErrorMessage() };
        }

        return EditorAssetLoadResult{
            .m_bSuccess = true,
            .m_Handle = loadResult.m_Handle,
            .m_Type = entry.m_Data.m_Type,
        };
    }

    EditorAssetLoadResult EditorAssetBrowserModel::PreviewAsset(const EditorAssetEntry& entry)
    {
        if (m_AssetManager && m_Preview.IsValid() && m_AssetManager->FindLoadedHandle(entry.m_Data.m_Path) == m_Preview)
            return { .m_bSuccess = true, .m_Handle = m_Preview, .m_Type = entry.m_Type };
        auto result = LoadAsset(entry);
        if (result.m_bSuccess)
        {
            if (m_Preview.IsValid()) (void)m_AssetManager->Release(m_Preview);
            m_Preview = result.m_Handle;
        }
        return result;
    }

    EditorAssetLoadResult EditorAssetBrowserModel::LoadMesh(const EditorAssetEntry& entry)
    {
        if (entry.m_Type != Ant::Asset::AssetType::StaticMesh)
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = "asset is not a static mesh" };
        }
        return LoadAsset(entry);
    }

    EditorMaterialAssetLoadResult EditorAssetBrowserModel::LoadMaterial(const EditorAssetEntry& entry)
    {
        EditorMaterialAssetLoadResult result;
        if (entry.m_Type != Ant::Asset::AssetType::Material)
        {
            result.m_Diagnostics.AddError("asset is not a material");
            return result;
        }

        std::ifstream input(entry.m_Data.m_SourceFile, std::ios::binary);
        if (!input)
        {
            result.m_Diagnostics.AddError("failed to open material document");
            return result;
        }

        const std::string text{
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>() };
        Ant::Serialization::MaterialAssetLoadResult documentLoad =
            Ant::Serialization::AssetSerializer::LoadMaterial(
                text,
                entry.m_Data.m_SourceFile.string());
        result.m_Document = std::move(documentLoad.m_Document);
        result.m_Diagnostics = std::move(documentLoad.m_Diagnostics);
        if (result.m_Diagnostics.HasErrors())
        {
            return result;
        }

        EditorAssetLoadResult loadResult = PreviewAsset(entry);
        result.m_bSuccess = loadResult.m_bSuccess;
        if (!loadResult.m_bSuccess)
        {
            result.m_Diagnostics.AddError(loadResult.m_ErrorMessage);
        }
        return result;
    }
}
