#include "EditorVirtualPreview.h"

#include "AntMeshLoader.h"
#include "GameBuild.h"
#include "IO/AtomicFileWriter.h"
#include "IO/NativeIoPath.h"
#include "Logging/Log.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace Ant::Editor
{
    using namespace Ant::Asset;
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogEditorVirtualPreview, Log, VeryVerbose);

    namespace
    {
        namespace fs = std::filesystem;
        using Ant::Core::ToNativeIoPath;
        constexpr std::size_t MaximumQueuedPreviewBuilds = 32;

        struct Preview
        {
            Ant::SharedPtr<const VirtualAssetIndex> m_Index;
            Ant::SharedPtr<StaticMeshAsset> m_Mesh;
            Ant::SharedPtr<TextureAsset> m_Texture;
            std::string m_Error;
        };

        struct Build
        {
            AssetData m_Source;
            fs::path m_CacheRoot;
            std::uint64_t m_Ticket = 0;
            std::stop_token m_Stop;
        };

        struct Built
        {
            AssetPath m_Path;
            std::uint64_t m_Ticket;
            Preview m_Preview;
        };

        bool OptedIn(const AssetData& data)
        {
            if (data.m_bPackageEntry || (data.m_Type != AssetType::Texture && data.m_Type != AssetType::StaticMesh))
                return false;
            const auto opt = data.m_Tags.find(data.m_Type == AssetType::Texture ? "VirtualTexture" : "VirtualGeometry");
            return opt != data.m_Tags.end() && opt->second == "true";
        }

        bool SameImportedSource(const AssetData& before, const AssetData& after)
        {
            return before.m_SourceFile == after.m_SourceFile && before.m_Id == after.m_Id &&
                before.m_Tags.contains("AntImportPayloadSHA256") && before.m_Tags == after.m_Tags &&
                before.m_Dependencies == after.m_Dependencies;
        }

        std::string Read(const fs::path& path)
        {
            auto bytes = ReadAssetSourceFile(ToNativeIoPath(path));
            if (!bytes)
                throw std::runtime_error(bytes.GetError());
            return std::move(bytes.GetValue());
        }

        void PublishPageFile(const fs::path& path, std::string_view bytes)
        {
            using namespace Ant::IO;
            fs::create_directories(ToNativeIoPath(path.parent_path()));
            const auto sameBytes = [&] {
                auto existing = ReadAssetSourceFile(ToNativeIoPath(path));
                return existing && existing.GetValue() == bytes;
            };
            if (sameBytes())
                return;
            AtomicFileRequest request;
            request.m_TargetPath = path;
            request.m_Content = bytes;
            request.m_Operation = fs::exists(ToNativeIoPath(path)) ? AtomicFileOperation::ReplaceExisting
                                                                  : AtomicFileOperation::InstallIfAbsent;
            request.m_Validator = [bytes](std::string_view readback) {
                return readback == bytes ? Ant::Status::Success()
                    : Ant::Status::Failure("cached virtual pages differ from the derived record");
            };
            auto prepared = AtomicFileWriter::Prepare(request);
            if (!prepared)
            {
                if (sameBytes())
                    return;
                throw std::runtime_error(prepared.GetError().m_Reason);
            }
            const auto published = AtomicFileWriter::Commit(std::move(prepared.GetValue()));
            if (!published.m_Result.IsCommitted() && !sameBytes())
                throw std::runtime_error(published.m_Result.m_Reason);
        }

        Preview BuildPreview(const Build& work, Ant::GameBuild::DerivedAssetCache& cache, std::stop_token stop)
        {
            const auto& asset = work.m_Source;
            const auto source = Read(asset.m_SourceFile);
            const auto sourceHash = Game::ComputeContentSha256(source);
            if (const auto hash = asset.m_Tags.find("AntImportPayloadSHA256");
                hash != asset.m_Tags.end() && hash->second != sourceHash)
                throw std::runtime_error("native virtual source disagrees with the Blender import receipt");
            std::string metadataHash;
            if (asset.m_bHasPersistentMetadata)
            {
                auto meta = asset.m_SourceFile;
                meta.replace_extension(".antmeta");
                metadataHash = Game::ComputeContentSha256(Read(meta));
            }
            auto result = cache.GetOrBuild(asset, sourceHash, metadataHash, [&] {
                auto built = BuildVirtualAsset(asset.m_Type, source, stop);
                if (!built)
                    throw std::runtime_error(built.GetError());
                auto& value = built.GetValue();
                return Ant::GameBuild::CookedAsset{
                    .m_Bytes = std::move(value.m_Fallback),
                    .m_VirtualIndex = std::move(value.m_Index),
                    .m_VirtualPages = std::move(value.m_Pages),
                };
            }, "virtual-pages");
            const auto pageFile = work.m_CacheRoot / "Pages" / (result.m_CacheKey + ".antvpages");
            if (result.m_CacheKey.empty())
                throw std::logic_error("derived virtual preview record has no cache identity");
            PublishPageFile(pageFile, result.m_VirtualPages);
            auto index = LoadVirtualAssetIndex(asset.m_Type, result.m_VirtualIndex, ToNativeIoPath(pageFile));
            if (!index)
                throw std::runtime_error(index.GetError());
            Preview preview;
            preview.m_Index = Ant::MakeShared<const VirtualAssetIndex>(std::move(index.GetValue()));
            if (asset.m_Type == AssetType::Texture)
            {
                auto tail = LoadAntTexture(result.m_Bytes, asset.m_DisplayName + " Mip tail");
                if (!tail)
                    throw std::runtime_error(tail.GetError());
                preview.m_Texture = Ant::MakeShared<TextureAsset>(std::move(tail.GetValue()));
            }
            else
            {
                std::istringstream fallback(std::move(result.m_Bytes));
                const auto mesh = LoadAntMesh(fallback);
                if (!mesh.IsValid())
                    throw std::runtime_error(mesh.GetErrorMessage());
                preview.m_Mesh = Ant::MakeShared<StaticMeshAsset>(mesh.GetAsset());
            }
            return preview;
        }
    }

    struct EditorVirtualPreview::State
    {
        State(const AssetRegistry& registry, const AssetManager& assets, const Ant::Project::ProjectContext& project)
            : m_Registry(registry), m_Assets(assets), m_Project(project)
        {
        }

        ~State()
        {
            for (auto& [path, request] : m_Requests)
                request.m_Stop.request_stop();
            m_Worker.request_stop();
            m_Wake.notify_all();
        }

        struct Requested
        {
            AssetData m_Source;
            std::uint64_t m_Ticket;
            Preview m_Preview;
            std::stop_source m_Stop;
        };

        void Run(std::stop_token stop)
        {
            std::unique_ptr<Ant::GameBuild::DerivedAssetCache> cache;
            for (;;)
            {
                Build work;
                {
                    std::unique_lock lock(m_Mutex);
                    m_Wake.wait(lock, [&] { return stop.stop_requested() || !m_Queued.empty(); });
                    if (stop.stop_requested())
                        return;
                    work = std::move(m_Queued.front());
                    m_Queued.pop_front();
                    m_ActiveTicket = work.m_Ticket;
                }
                Built result{work.m_Source.m_Path, work.m_Ticket, {}};
                try
                {
                    const auto directory = work.m_CacheRoot / "Records";
                    if (!cache || cache->Directory() != directory)
                        cache = std::make_unique<Ant::GameBuild::DerivedAssetCache>(directory);
                    result.m_Preview = BuildPreview(work, *cache, work.m_Stop);
                }
                catch (const std::exception& error)
                {
                    result.m_Preview.m_Error = error.what();
                }
                std::scoped_lock lock(m_Mutex);
                m_ActiveTicket = 0;
                m_Finished.push_back(std::move(result));
            }
        }

        void Update()
        {
            const auto& project = m_Project.GetProjectRoot();
            if (m_RegistryRevision != m_Registry.GetRevision() || m_ProjectRoot != project)
            {
                const bool projectChanged = m_ProjectRoot != project;
                m_ProjectRoot = project;
                m_RegistryRevision = m_Registry.GetRevision();
                for (auto it = m_Requests.begin(); it != m_Requests.end();)
                {
                    const auto* found = m_Registry.FindByPath(it->first);
                    if (projectChanged || !found || !OptedIn(*found) || !SameImportedSource(it->second.m_Source, *found))
                    {
                        it->second.m_Stop.request_stop();
                        it = m_Requests.erase(it);
                    }
                    else
                        ++it;
                }
                std::scoped_lock lock(m_Mutex);
                std::erase_if(m_Queued, [&](const auto& work) {
                    const auto pending = m_Requests.find(work.m_Source.m_Path);
                    return pending == m_Requests.end() || pending->second.m_Ticket != work.m_Ticket;
                });
                ++m_PublishedRevision;
            }
            if (m_AssetRevision != m_Assets.GetMutationRevision())
            {
                m_AssetRevision = m_Assets.GetMutationRevision();
                ++m_PublishedRevision;
                for (auto it = m_Requests.begin(); it != m_Requests.end();)
                    if (!m_Assets.FindLoadedHandle(it->first).IsValid())
                    {
                        it->second.m_Stop.request_stop();
                        it = m_Requests.erase(it);
                    }
                    else
                        ++it;
            }
            std::deque<Built> finished;
            {
                std::scoped_lock lock(m_Mutex);
                finished.swap(m_Finished);
            }
            for (auto& built : finished)
            {
                const auto pending = m_Requests.find(built.m_Path);
                if (pending == m_Requests.end() || pending->second.m_Ticket != built.m_Ticket)
                    continue;
                pending->second.m_Preview = std::move(built.m_Preview);
                const auto& error = pending->second.m_Preview.m_Error;
                if (!error.empty())
                    ANT_LOG(LogEditorVirtualPreview, Warning, "{}: {}", built.m_Path.ToString(), error);
                ++m_PublishedRevision;
            }
            m_Stats = {};
            for (const auto& [path, request] : m_Requests)
            {
                const auto& preview = request.m_Preview;
                if (preview.m_Index)
                    ++m_Stats.m_Ready;
                else if (!preview.m_Error.empty())
                    ++m_Stats.m_Failed;
                else
                    ++m_Stats.m_Pending;
            }
        }

        const Preview* Find(AssetHandle handle, bool request)
        {
            if (!handle.IsValid() || m_Project.GetProjectRoot().empty())
                return nullptr;
            const auto ref = m_Assets.GetAssetReference(handle);
            const auto item = m_Requests.find(ref.GetAssetPath());
            if (item != m_Requests.end())
                return &item->second.m_Preview;
            if (!request)
                return nullptr;
            const auto* asset = m_Registry.FindByPath(ref.GetAssetPath());
            if (!asset || !OptedIn(*asset))
                return nullptr;
            {
                std::scoped_lock lock(m_Mutex);
                if (m_Queued.size() + static_cast<std::size_t>(m_ActiveTicket != 0) >= MaximumQueuedPreviewBuilds)
                    return nullptr;
                if (!m_Worker.joinable())
                    m_Worker = std::jthread([this](std::stop_token stop) { Run(stop); });
                const auto ticket = ++m_NextTicket;
                std::stop_source stop;
                m_Requests.emplace(asset->m_Path, Requested{*asset, ticket, {}, stop});
                try
                {
                    m_Queued.push_back({*asset,
                        m_Project.GetProjectRoot() / "Saved/DerivedData/VirtualPreview", ticket, stop.get_token()});
                }
                catch (...)
                {
                    m_Requests.erase(asset->m_Path);
                    throw;
                }
                ++m_Stats.m_Pending;
            }
            m_Wake.notify_one();
            return nullptr;
        }

        const AssetRegistry& m_Registry;
        const AssetManager& m_Assets;
        const Ant::Project::ProjectContext& m_Project;
        fs::path m_ProjectRoot;
        std::map<AssetPath, Requested> m_Requests;
        EditorVirtualPreviewStats m_Stats;
        std::uint64_t m_AssetRevision = 0;
        std::uint64_t m_RegistryRevision = 0;
        std::uint64_t m_PublishedRevision = 1;
        std::uint64_t m_NextTicket = 0;
        std::mutex m_Mutex;
        std::condition_variable m_Wake;
        std::deque<Build> m_Queued;
        std::deque<Built> m_Finished;
        std::uint64_t m_ActiveTicket = 0;
        std::jthread m_Worker;
    };

    EditorVirtualPreview::EditorVirtualPreview(
        const AssetRegistry& registry, const AssetManager& assets, const Ant::Project::ProjectContext& project)
        : m_State(std::make_unique<State>(registry, assets, project)) {}
    EditorVirtualPreview::~EditorVirtualPreview() = default;

    Ant::SharedPtr<StaticMeshAsset> EditorVirtualPreview::ResolveStaticMesh(AssetHandle handle) const noexcept
    {
        return m_State->m_Assets.ResolveStaticMesh(handle);
    }

    Ant::SharedPtr<MaterialAsset> EditorVirtualPreview::ResolveMaterial(AssetHandle handle) const noexcept
    {
        return m_State->m_Assets.ResolveMaterial(handle);
    }

    Ant::SharedPtr<TextureAsset> EditorVirtualPreview::ResolveTexture(AssetHandle handle) const noexcept
    {
        return m_State->m_Assets.ResolveTexture(handle);
    }

    AssetHandle EditorVirtualPreview::ResolveMeshSectionMaterial(AssetHandle mesh, std::size_t section) const noexcept
    {
        return m_State->m_Assets.ResolveMeshSectionMaterial(mesh, section);
    }

    Ant::SharedPtr<const VirtualAssetIndex> EditorVirtualPreview::ResolveVirtualAsset(AssetHandle handle) const noexcept
    {
        try
        {
            if (const auto* preview = m_State->Find(handle, true))
                return preview->m_Index;
        }
        catch (const std::exception& error)
        {
            ANT_LOG(LogEditorVirtualPreview, Warning, "virtual preview request failed: {}", error.what());
        }
        return {};
    }

    Ant::SharedPtr<StaticMeshAsset> EditorVirtualPreview::ResolveVirtualMeshFallback(AssetHandle handle) const noexcept
    {
        try
        {
            if (const auto* preview = m_State->Find(handle, false); preview && preview->m_Mesh)
                return preview->m_Mesh;
        }
        catch (const std::exception&) {}
        return ResolveStaticMesh(handle);
    }

    Ant::SharedPtr<TextureAsset> EditorVirtualPreview::ResolveVirtualTextureFallback(AssetHandle handle) const noexcept
    {
        try
        {
            if (const auto* preview = m_State->Find(handle, false); preview && preview->m_Texture)
                return preview->m_Texture;
        }
        catch (const std::exception&) {}
        return ResolveTexture(handle);
    }

    std::uint64_t EditorVirtualPreview::GetMutationRevision() const noexcept
    {
        try { m_State->Update(); }
        catch (const std::exception& error)
        {
            ANT_LOG(LogEditorVirtualPreview, Warning, "virtual preview publication failed: {}", error.what());
        }
        return m_State->m_PublishedRevision;
    }

    EditorVirtualPreviewStats EditorVirtualPreview::GetStats() const noexcept { return m_State->m_Stats; }
}
