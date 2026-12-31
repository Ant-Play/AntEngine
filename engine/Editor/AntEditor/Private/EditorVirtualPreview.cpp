#include "EditorVirtualPreview.h"
#include "EditorAssetViewer.h"
#include "Templates/WeakPtr.h"

#include "AntMeshLoader.h"
#include "GameBuild.h"
#include "IO/AtomicFileWriter.h"
#include "IO/NativeIoPath.h"
#include "Logging/Log.h"
#include "ProjectRenderSettings.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <utility>
#include <algorithm>
#include <array>
#include <fstream>
#if defined(_WIN32)
#include <windows.h>
#endif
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
        constexpr std::size_t PreviewTicketsPerWorker = 32;
        constexpr std::size_t MaximumWorkers=3;

        bool TrackPublications()
        {
#if defined(_WIN32)
            wchar_t value[2]{};
            if (GetEnvironmentVariableW(L"ANT_EDITOR_PREVIEW_DELTAS", value, 2) == 1 && value[0] == L'0')
                return false;
#endif
            return true;
        }

        std::size_t WorkerLimit()
        {
            const auto cpus=std::thread::hardware_concurrency();
            auto limit=cpus>=16?2u:1u;
#if defined(_WIN32)
            MEMORYSTATUSEX memory{};
            memory.dwLength=sizeof(memory);
            constexpr auto headroom=8ull*1024*1024*1024;
            if(!GlobalMemoryStatusEx(&memory) || memory.ullAvailPhys<headroom || memory.ullAvailPageFile<headroom)
                return 1;
            // Parallel builds have much larger temporary payloads than reads.
            // Only use the third slot on roomy workstations.
            if(cpus>=20 && memory.ullAvailPhys>=2*headroom && memory.ullAvailPageFile>=2*headroom)
                limit=3;
            wchar_t option[3]{};
            if(GetEnvironmentVariableW(L"ANT_EDITOR_PREVIEW_WORKERS",option,3)==1 &&
                option[0]>=L'1' && option[0]<=L'3') limit=unsigned(option[0]-L'0');
#endif
            return std::min(MaximumWorkers,std::size_t(limit));
        }


        struct Preview
        {
            Ant::SharedPtr<const VirtualAssetIndex> m_Index;
            Ant::SharedPtr<StaticMeshAsset> m_Mesh;
            Ant::SharedPtr<TextureAsset> m_Texture;
            std::string m_Error;
            bool m_CacheHit=false;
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

        bool SamePages(const fs::path& path, std::string_view bytes)
        {
            // A page file can be hundreds of megabytes. Compare every
            // byte without keeping a second complete copy in the process.
            std::ifstream file(ToNativeIoPath(path),std::ios::binary|std::ios::ate);
            if(!file || file.tellg()!=static_cast<std::streamoff>(bytes.size()) || !file.seekg(0)) return false;
            std::array<char,64*1024> block;
            for(std::size_t pos=0;pos<bytes.size();pos+=block.size())
            {
                const auto n=std::min(bytes.size()-pos,block.size());
                if(!file.read(block.data(),static_cast<std::streamsize>(n)) ||
                    std::string_view(block.data(),n)!=bytes.substr(pos,n)) return false;
            }
            return file.peek()==std::char_traits<char>::eof() && !file.bad();
        }

        void PublishPageFile(const fs::path& path, std::string_view bytes)
        {
            using namespace Ant::IO;
            fs::create_directories(ToNativeIoPath(path.parent_path()));
            const auto sameBytes = [&] { return SamePages(path, bytes); };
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

        Preview DecodePreview(const AssetData& asset, Ant::GameBuild::CookedAsset result, const fs::path& pageFile)
        {
            std::string{}.swap(result.m_VirtualPages);
            auto index = LoadVirtualAssetIndex(asset.m_Type, result.m_VirtualIndex, ToNativeIoPath(pageFile));
            if (!index)
                throw std::runtime_error(index.GetError());
            Preview preview;
            preview.m_CacheHit = result.m_CacheDisposition=="hit";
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
                auto mesh = LoadAntMeshBytes(result.m_Bytes);
                if (!mesh.IsValid())
                    throw std::runtime_error(mesh.GetErrorMessage());
                preview.m_Mesh = Ant::MakeShared<StaticMeshAsset>(mesh.TakeAsset());
            }
            return preview;
        }

        Preview BuildPreview(const Build& work, Ant::GameBuild::DerivedAssetCache& cache, std::stop_token stop)
        {
            const auto& asset = work.m_Source;
            if(stop.stop_requested()) return {};
            auto source = Read(asset.m_SourceFile);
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
            std::string{}.swap(source);
            if(stop.stop_requested()) return {};
            const auto pageFile = work.m_CacheRoot / "Pages" / (result.m_CacheKey + ".antvpages");
            if (result.m_CacheKey.empty())
                throw std::logic_error("derived virtual preview record has no cache identity");
            PublishPageFile(pageFile, result.m_VirtualPages);
            return DecodePreview(asset, std::move(result), pageFile);
        }
    }

    // Lives only during a document-open transaction. Workers have only
    // snapshots and file paths. An abandoned transaction publishes nothing.
    class StartupGeometryReads final
    {
    public:
        struct Stamp
        {
            std::uintmax_t bytes;
            fs::file_time_type modified;
            bool operator==(const Stamp&) const = default;
        };
        static Stamp Inspect(const fs::path& path)
        {
            const auto native = ToNativeIoPath(path);
            return {fs::file_size(native), fs::last_write_time(native)};
        }
        struct Task
        {
            AssetData source;
            fs::path meta, pages;
            Stamp sourceStamp{}, metaStamp{}, pagesStamp{};
            Preview preview;
        };

        ~StartupGeometryReads() { Stop(); }
        void Stop()
        {
            for (auto& worker : workers) worker.request_stop();
            workers.clear();
        }

        std::vector<std::size_t> TakeReady(bool drain)
        {
            // A worker may still be validating a large file. Never join it
            // on the way to the first frame. Explicit drains are for tests.
            for (auto& worker : workers)
            {
                if (drain) worker.join();
                else worker.request_stop();
            }
            if (drain) workers.clear();
            std::scoped_lock lock(mutex);
            return std::move(complete);
        }

        void ReadOne(Task& item, std::stop_token stop)
        {
            const auto& asset = item.source;
            item.sourceStamp = Inspect(asset.m_SourceFile);
            if (item.sourceStamp.bytes > 256ull * 1024 * 1024) return;
            item.meta = asset.m_SourceFile;
            item.meta.replace_extension(".antmeta");
            item.metaStamp = Inspect(item.meta);
            const auto& expected = asset.m_Tags.at("AntImportPayloadSHA256");
            // A receipt is a lookup hint only. Prove the source and page
            // content independently before making a hit available to the scene.
            auto record = GameBuild::DerivedAssetCache::TryReadVirtualPreview(root / "Records", asset,
                expected, Game::ComputeContentSha256(Read(item.meta)));
            if (!record || stop.stop_requested()) return;
            if (Game::ComputeContentSha256(Read(asset.m_SourceFile)) != expected || stop.stop_requested()) return;
            item.pages = root / "Pages" / (record->m_CacheKey + ".antvpages");
            item.pagesStamp = Inspect(item.pages);
            if (!SamePages(item.pages, record->m_VirtualPages) || stop.stop_requested()) return;
            const auto bytes = record->m_Bytes.size() + record->m_VirtualIndex.size();
            if (retained.fetch_add(bytes) + bytes > MaxRetained)
            {
                retained.fetch_sub(bytes);
                return;
            }
            item.preview = DecodePreview(asset, std::move(*record), item.pages);
        }

        void Run(std::stop_token stop)
        {
#if defined(_WIN32)
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif
            while (!stop.stop_requested())
            {
                const auto i = next.fetch_add(1);
                if (i >= tasks.size()) break;
                try
                {
                    ReadOne(tasks[i], stop);
                    if (tasks[i].preview.m_Index && !stop.stop_requested())
                    {
                        std::scoped_lock lock(mutex);
                        complete.push_back(i);
                    }
                }
                catch (const std::exception&) { /* The regular demand path owns reporting and repair. */ }
            }
            --active;
        }

        std::size_t MaxRetained = 256 * 1024 * 1024;
        std::mutex mutex;
        std::vector<std::size_t> complete;
        std::atomic_size_t active{0};
        std::atomic_size_t next{0}, retained{0};
        fs::path root;
        std::vector<Task> tasks;
        std::vector<std::jthread> workers;
    };

    struct EditorVirtualPreview::State
    {
        State(const AssetRegistry& registry, const AssetManager& assets, const Ant::Project::ProjectContext& project,
              const EditorAssetViewer& viewer)
            : m_Registry(registry), m_Assets(assets), m_Project(project),m_Viewer(viewer)
        {
        }

        ~State()
        {
            for (auto& [path, request] : m_Requests)
                request.m_Stop.request_stop();
            {
                std::scoped_lock lock(m_Mutex);
                for(auto& worker:m_Workers) worker.request_stop();
            }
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
#if defined(_WIN32)
            SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
#endif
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
                    ++m_Active;
                }
                Built result{work.m_Source.m_Path, work.m_Ticket, {}};
                try
                {
                    const auto directory = work.m_CacheRoot / "Records";
                    if (!cache || cache->Directory() != directory)
                        cache = std::make_unique<Ant::GameBuild::DerivedAssetCache>(directory,
                            Ant::GameBuild::DerivedAssetCache::Identity::EditorVirtualPreview);
                    result.m_Preview = BuildPreview(work, *cache, work.m_Stop);
                }
                catch (const std::exception& error)
                {
                    result.m_Preview.m_Error = error.what();
                }
                std::scoped_lock lock(m_Mutex);
                --m_Active;
                if(!work.m_Stop.stop_requested()) m_Finished.push_back(std::move(result));
                if(m_Queued.empty() && !m_Active) m_Drained.notify_all();
            }
        }

        void Update(bool drain = false)
        {
            if (m_Retiring && !m_Retiring->active.load()) m_Retiring.reset();
            const auto before = m_PublishedRevision;
            const auto overlay=m_Viewer.LevelOverride();
            if(m_OverrideHandle!=overlay.handle || m_Override.Lock()!=overlay.surface)
            {
                m_OverrideHandle=overlay.handle;
                m_Override=overlay.surface;
                ++m_PublishedRevision;
            }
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
            // No revision or stats work on a settled scene. Invalidation always
            // runs first, including removal of unloaded tickets.
            if (before == m_PublishedRevision && !m_Stats.m_Pending && m_Waiting.empty() && m_Staged.empty())
                return;
            const bool virtualOnly = before == m_PublishedRevision;
            if (!virtualOnly)
                m_Publication = {};
            std::deque<Built> finished;
            {
                std::scoped_lock lock(m_Mutex);
                std::erase_if(m_Queued,[](const Build& item){return item.m_Stop.stop_requested();});
                finished.swap(m_Finished);
            }
            // This queue belongs to the editor thread. Keep the original resource
            // visible until its replacement can be consumed without a driver wait.
            // Never hold the worker lock across validation, logging or destruction.
            if (m_Staged.empty())
                m_Staged.swap(finished);
            else
                for (auto& entry : finished)
                    m_Staged.push_back(std::move(entry));
            auto keep = m_Staged.begin();
            for (auto& built : m_Staged)
            {
                const auto pending = m_Requests.find(built.m_Path);
                if (pending == m_Requests.end() || pending->second.m_Ticket != built.m_Ticket)
                    continue;
                // Allow geometry to make progress during texture-pipeline preparation.
                // Errors are actionable immediately and do not consume a publication.
                if (!drain && built.m_Preview.m_Index)
                {
                    if (m_Remaining == 0 || (built.m_Preview.m_Texture && !m_TexturePipelinesReady))
                    {
                        if (&*keep != &built)
                            *keep = std::move(built);
                        ++keep;
                        continue;
                    }
                    --m_Remaining;
                }
                if (virtualOnly && m_TrackPublications)
                {
                    if (before == m_PublishedRevision)
                    {
                        m_Publication.m_From = before;
                        m_Publication.m_Changed.clear();
                    }
                    const auto handle = m_Assets.FindLoadedHandle(built.m_Path);
                    if (handle.IsValid())
                        m_Publication.m_Changed.push_back(handle);
                    else
                        m_Publication.m_From = 0;
                    m_Publication.m_To = m_PublishedRevision + 1;
                }
                pending->second.m_Preview = std::move(built.m_Preview);
                const auto& error = pending->second.m_Preview.m_Error;
                if (!error.empty())
                    ANT_LOG(LogEditorVirtualPreview, Warning, "{}: {}", built.m_Path.ToString(), error);
                ++m_PublishedRevision;
            }
            m_Staged.erase(keep, m_Staged.end());
            DispatchWaiting();
            m_Stats = {};
            m_Stats.m_Staged = m_Staged.size();
            for (const auto& [path, request] : m_Requests)
            {
                const auto& preview = request.m_Preview;
                if (preview.m_Index)
                {
                    ++m_Stats.m_Ready;
                    if(preview.m_CacheHit) ++m_Stats.m_CacheHits;
                }
                else if (!preview.m_Error.empty())
                    ++m_Stats.m_Failed;
                else
                    ++m_Stats.m_Pending;
            }
        }

        void DispatchWaiting()
        {
            if (m_Waiting.empty()) return;
            std::scoped_lock lock(m_Mutex);
            while (!m_Waiting.empty())
            {
                const auto& [path, ticket] = m_Waiting.front();
                const auto pending = m_Requests.find(path);
                if (pending != m_Requests.end() && pending->second.m_Ticket == ticket)
                {
                    const auto count = m_Queued.size() + m_Active;
                    if (count + m_Finished.size() + m_Staged.size() >= PreviewTicketsPerWorker * m_Limit)
                        break;
                    auto& slot = m_Workers[std::min(count, m_Limit - 1)];
                    if (!slot.joinable())
                        slot = std::jthread([this](std::stop_token stop){ Run(stop); });
                    m_Queued.push_back({pending->second.m_Source,
                        m_Project.GetProjectRoot() / "Saved/DerivedData/VirtualPreview", ticket, pending->second.m_Stop.get_token()});
                    m_Wake.notify_one();
                }
                m_Waiting.pop_front();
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

            // Record each distinct intent once. Admission of the next ticket must
            // not depend on another full scene scan or a visible instance.
            const auto ticket = ++m_NextTicket;
            m_Requests.emplace(asset->m_Path, Requested{*asset, ticket, {}, std::stop_source{}});
            try
            {
                m_Waiting.emplace_back(asset->m_Path, ticket);
            }
            catch (...)
            {
                m_Requests.erase(asset->m_Path);
                throw;
            }
            ++m_Stats.m_Pending;
            DispatchWaiting();
            return nullptr;
        }

        const AssetRegistry& m_Registry;
        const AssetManager& m_Assets;
        const Ant::Project::ProjectContext& m_Project;
        const EditorAssetViewer& m_Viewer;
        AssetHandle m_OverrideHandle;
        Ant::WeakPtr<MaterialAsset> m_Override;
        fs::path m_ProjectRoot;
        std::map<AssetPath, Requested> m_Requests;
        std::shared_ptr<StartupGeometryReads> m_Retiring;
        std::deque<std::pair<AssetPath, std::uint64_t>> m_Waiting;
        const bool m_TrackPublications = TrackPublications();
        VirtualAssetPublication m_Publication;
        EditorVirtualPreviewStats m_Stats;
        std::uint64_t m_AssetRevision = 0;
        std::uint64_t m_RegistryRevision = 0;
        std::uint64_t m_PublishedRevision = 1;
        std::uint64_t m_NextTicket = 0;
        std::mutex m_Mutex;
        std::condition_variable m_Wake,m_Drained;
        std::deque<Build> m_Queued;
        std::deque<Built> m_Staged;
        std::size_t m_Remaining = std::numeric_limits<std::size_t>::max();
        bool m_TexturePipelinesReady = true;
        std::deque<Built> m_Finished;
        std::size_t m_Active=0;
        const std::size_t m_Limit=WorkerLimit();
        std::array<std::jthread,MaximumWorkers> m_Workers;
    };

    std::shared_ptr<StartupGeometryReads> EditorVirtualPreview::BeginStartupReads(
        std::span<const AssetData* const> data) noexcept
    try
    {
        if (m_State->m_Retiring || !m_State->m_Requests.empty() || m_State->m_Limit < 2 || data.empty()) return {};
#if defined(_WIN32)
        wchar_t option[2]{};
        if (GetEnvironmentVariableW(L"ANT_EDITOR_GEOMETRY_READAHEAD",option,2)==1 && option[0]==L'0') return {};
#endif
        const auto& project = m_State->m_Project.GetProjectRoot();
        if (project.empty()) return {};
        const auto root = project / "Saved/DerivedData/VirtualPreview";
        if (!fs::is_directory(ToNativeIoPath(root / "Records")) ||
            !fs::is_directory(ToNativeIoPath(root / "Pages"))) return {};
        const auto options = EditorLightingPreview{}.LoadProject(project).m_Virtual;
        if (!options.m_bEnableVirtualGeometry || !options.m_GeometryPoolPages) return {};

        auto plan = std::make_shared<StartupGeometryReads>();
        plan->root = root;
        for (const auto* asset : data)
        {
            if (asset && asset->m_Type == AssetType::StaticMesh && asset->m_bHasPersistentMetadata &&
                !asset->m_StagedContent && OptedIn(*asset) && asset->m_Tags.contains("AntImportPayloadSHA256"))
                plan->tasks.push_back({*asset});
            if (plan->tasks.size() >= PreviewTicketsPerWorker * m_State->m_Limit) break;
        }
        if (plan->tasks.empty()) return {};
        if (m_State->m_Limit >= 3) plan->MaxRetained = 1024ull * 1024 * 1024;
        const auto count = std::min(plan->tasks.size(),m_State->m_Limit);
        plan->active = count;
        plan->complete.reserve(plan->tasks.size());
        for (std::size_t i = 0; i < count; ++i)
            plan->workers.emplace_back([batch=plan.get()](std::stop_token stop){ batch->Run(stop); });
        return plan;
    }
    catch (const std::exception&) { return {}; }

    void EditorVirtualPreview::PublishStartupReads(std::shared_ptr<StartupGeometryReads> reads, bool drain) noexcept
    try
    {
        if (!reads) return;
        const auto begin = std::chrono::steady_clock::now();
        const auto ready = reads->TakeReady(drain);
        auto& state = *m_State;
        state.m_Retiring = reads;
        state.Update();
        if (!state.m_Requests.empty() || reads->root != state.m_ProjectRoot / "Saved/DerivedData/VirtualPreview") return;
        std::size_t accepted = 0;
        for (auto index : ready)
        {
            auto& task = reads->tasks[index];
            if (!task.preview.m_Index || !task.preview.m_Mesh) continue;
            const auto* live = state.m_Registry.FindByPath(task.source.m_Path);
            if (!live || !OptedIn(*live) || !SameImportedSource(task.source, *live) ||
                !state.m_Assets.FindLoadedHandle(task.source.m_Path).IsValid()) continue;
            try
            {
                if (reads->Inspect(live->m_SourceFile) != task.sourceStamp ||
                    reads->Inspect(task.meta) != task.metaStamp || reads->Inspect(task.pages) != task.pagesStamp) continue;
            }
            catch (const std::exception&) { continue; }
            if (state.m_Requests.emplace(live->m_Path, State::Requested{*live, ++state.m_NextTicket,
                std::move(task.preview), std::stop_source{}}).second)
            {
                ++accepted;
                ++state.m_Stats.m_Ready;
                ++state.m_Stats.m_CacheHits;
                ++state.m_PublishedRevision;
                state.m_Publication = {};
            }
        }
        ANT_LOG(LogEditorVirtualPreview, Display,
            "Startup geometry candidates={} accepted={} retainedBytes={} joinMs={:.3f}",
            reads->tasks.size(), accepted, reads->retained.load(),
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-begin).count());
    }
    catch (const std::exception& error)
    {
        ANT_LOG(LogEditorVirtualPreview, Warning, "Startup geometry read interrupted: {}", error.what());
    }

    EditorVirtualPreview::EditorVirtualPreview(
        const AssetRegistry& registry, const AssetManager& assets, const Ant::Project::ProjectContext& project,
        const EditorAssetViewer& viewer)
        : m_State(std::make_unique<State>(registry, assets, project,viewer)) {}
    EditorVirtualPreview::~EditorVirtualPreview() = default;

    Ant::SharedPtr<StaticMeshAsset> EditorVirtualPreview::ResolveStaticMesh(AssetHandle handle) const noexcept
    {
        return m_State->m_Assets.ResolveStaticMesh(handle);
    }

    Ant::SharedPtr<MaterialAsset> EditorVirtualPreview::ResolveMaterial(AssetHandle handle) const noexcept
    {
        const auto overlay=m_State->m_Viewer.LevelOverride();
        if(overlay.surface && overlay.handle==handle) return overlay.surface;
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

    bool EditorVirtualPreview::MayPublishVirtualTexture(AssetHandle handle) const
    {
        if(!handle.IsValid()) return false;
        const auto ref=m_State->m_Assets.GetAssetReference(handle);
        const auto* data=m_State->m_Registry.FindByPath(ref.GetAssetPath());
        return data && data->m_Type==AssetType::Texture && OptedIn(*data);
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

    const VirtualAssetPublication* EditorVirtualPreview::LastVirtualPublication() const noexcept
    {
        return m_State->m_TrackPublications ? &m_State->m_Publication : nullptr;
    }

    std::uint64_t EditorVirtualPreview::GetMutationRevision() const noexcept
    {
        try { m_State->Update(); }
        catch (const std::exception& error)
        {
            m_State->m_Publication = {};
            ANT_LOG(LogEditorVirtualPreview, Warning, "virtual preview publication failed: {}", error.what());
        }
        return m_State->m_PublishedRevision;
    }

    void EditorVirtualPreview::BeginFrame(bool texturePipelinesReady) noexcept
    {
        // One shared allowance across multiple resolver revisions and views.
        m_State->m_Remaining = 2;
        m_State->m_TexturePipelinesReady = texturePipelinesReady;
    }

    Ant::Status EditorVirtualPreview::WaitForBuilds(std::chrono::steady_clock::time_point deadline)
    {
        // A bounded capture drains the queue in batches. Newly admitted work
        // shares the original deadline. No payload is published by a worker.
        do
        {
            std::unique_lock lock(m_State->m_Mutex);
            if (!m_State->m_Drained.wait_until(lock, deadline, [&] {
                return m_State->m_Queued.empty() && m_State->m_Active == 0;
            })) return Ant::Status::Failure("Timed out preparing virtual assets for capture");
            lock.unlock();
            try { m_State->Update(true); }
            catch (const std::exception& error) { return Ant::Status::Failure(error.what()); }
        } while (m_State->m_Stats.m_Pending && std::chrono::steady_clock::now() < deadline);
        if(m_State->m_Stats.m_Failed || m_State->m_Stats.m_Pending)
            return Ant::Status::Failure("Virtual asset previews did not complete. See the editor log.");
        return Ant::Status::Success();
    }

    EditorVirtualPreviewStats EditorVirtualPreview::GetStats() const noexcept { return m_State->m_Stats; }
}
