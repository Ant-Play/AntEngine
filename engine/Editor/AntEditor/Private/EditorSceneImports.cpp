#include "EditorSceneImports.h"

#include "EditorContext.h"
#include "EditorVirtualPreview.h"
#include "IO/NativeIoPath.h"
#include "Logging/Log.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <thread>
#include <utility>
#if defined(_WIN32)
#  include <Windows.h>
#endif

namespace Ant::Editor
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogEditorSceneImports, Log, VeryVerbose);

    namespace
    {
        constexpr std::uintmax_t MiB = 1024u * 1024u;

        std::size_t DecodeWindow(std::uintmax_t& maxBytes)
        {
            const auto processors = std::thread::hardware_concurrency();
            if (processors < 6) return 0;
            std::size_t limit = std::clamp(processors / 3, 2u, 6u);
            maxBytes = 192 * MiB;
#if defined(_WIN32)
            MEMORYSTATUSEX memory{};
            memory.dwLength = sizeof(memory);
            if (!GlobalMemoryStatusEx(&memory)) return 0;
            const auto headroom = std::min(memory.ullAvailPhys, memory.ullAvailPageFile);
            if (headroom < 4096 * MiB) return 0;
            if (headroom < 8192 * MiB) limit = 2;
            if (headroom >= 16384 * MiB)
            {
                maxBytes = 1024 * MiB;
                if (processors >= 24) limit = 8;
            }
            // Profiling override, always bounded by available physical and
            // commit headroom. This controls overlap, never asset admission.
            wchar_t window[6]{};
            if (GetEnvironmentVariableW(L"ANT_EDITOR_DECODE_MIB",window,6) < 6 && headroom >= 16384 * MiB)
            {
                const std::wstring_view value(window);
                for (const unsigned candidate : {256u, 512u, 1024u, 1536u, 2048u})
                    if (value == std::to_wstring(candidate) && candidate * MiB <= headroom / 12)
                        maxBytes = candidate * MiB;
            }
            wchar_t option[2]{};
            if (GetEnvironmentVariableW(L"ANT_EDITOR_DECODE_WORKERS", option, 2) == 1 &&
                option[0] >= L'1' && option[0] <= L'8')
                limit = static_cast<std::size_t>(option[0] - L'0');
#endif
            return limit == 1 ? 0 : limit;
        }
    }

    EditorSceneImports::EditorSceneImports(EditorContext& editor, bool allow) : m_Context(editor)
    {
        if (allow && !editor.m_Decoder.batch)
        {
            editor.m_LastImportStats = {};
            m_Limit = DecodeWindow(m_MaxBytes);
            if (m_Limit) editor.m_Decoder.batch = this;
        }
    }

    EditorSceneImports::~EditorSceneImports()
    {
        if (m_Context.m_Decoder.batch != this) return;
        m_Context.m_Decoder.batch = nullptr;
        // Cancellation and failed validation must never let a file read escape
        // the lifetime of this operation or publish speculative resources.
        {
            std::lock_guard lock(m_Mutex);
            for (auto& worker : m_Workers)
                worker.request_stop();
        }
        m_Wake.notify_all();
        m_Workers.clear();
        const auto& stats = m_Context.m_LastImportStats;
        if (stats.scheduled)
            ANT_LOG(LogEditorSceneImports, Display,
                "Scene decode jobs={} used={} workers={} sourceBytes={} peakWindowBytes={} waitMs={:.3f} "
                "meshWaitMs={:.3f} meshDecodeMs={:.3f} textureDecodeMs={:.3f} longestWaitMs={:.3f}",
                stats.scheduled, stats.consumed, stats.workers, stats.sourceBytes, stats.peakWindowBytes, stats.waitMs,
                m_MeshWaitMs, m_MeshDecodeMs, m_TextureDecodeMs, m_LongestWaitMs);
    }

    std::optional<EditorSceneImports::FileStamp> EditorSceneImports::Stamp(const std::filesystem::path& file)
    {
        const auto native = Core::ToNativeIoPath(file);
        std::error_code error;
        const auto bytes = std::filesystem::file_size(native, error);
        if (error) return {};
        const auto time = std::filesystem::last_write_time(native, error);
        if (error) return {};
        return FileStamp{bytes, time};
    }

    void EditorSceneImports::Schedule(const Asset::AssetData& scene)
    {
        if (m_Started || scene.m_Type != Asset::AssetType::Scene || scene.m_bPackageEntry) return;
        m_Started = true;
        if (scene.m_Dependencies.size() < 8) return;
        const auto& registry = m_Context.GetAssetRegistry();
        const auto& manager = m_Context.GetAssetManager();
        std::set<Asset::AssetPath> seen;
        // Mirror the asset manager's traversal only to determine the read order.
        // The manager remains the authority on missing references, cycles,
        // identity conflicts, types and ownership.
        const auto visit = [&](auto& self, const Asset::AssetReference& ref, int depth) -> void {
            if (!ref.IsValid() || depth >= 64) return;
            const auto* data = ref.IsPersistent() ? registry.FindById(ref.GetId()) :
                registry.FindByPath(ref.GetAssetPath());
            if (!data || data->m_bPackageEntry || data->m_StagedContent ||
                !seen.insert(data->m_Path).second || manager.FindLoadedHandle(data->m_Path).IsValid())
                return;
            const bool mesh = data->m_Type == Asset::AssetType::StaticMesh;
            if (mesh || data->m_Type == Asset::AssetType::Texture)
            {
                const auto stamp = Stamp(data->m_SourceFile);
                if (stamp && stamp->size >= 128 * 1024 && stamp->size <= m_MaxBytes)
                {
                    m_Index.emplace(data->m_Path, m_Queue.size());
                    m_Queue.push_back({data, *stamp});
                }
            }
            if (mesh || data->m_Type == Asset::AssetType::Material)
                for (const auto& dep : data->m_Dependencies) self(self, dep, depth + 1);
        };
        for (const auto& dependency : scene.m_Dependencies) visit(visit, dependency, 0);
        if (m_Queue.size() < 4)
        {
            m_Queue.clear();
            m_Index.clear();
            return;
        }
        if (m_Context.m_StartupGeometryReads)
        {
            std::vector<const Job*> meshes;
            for (const auto& job : m_Queue)
                if (job.input->m_Type == Asset::AssetType::StaticMesh &&
                    job.input->m_Tags.contains("AntImportPayloadSHA256") &&
                    job.input->m_Tags.contains("VirtualGeometry"))
                    meshes.push_back(&job);
            if (!meshes.empty())
            {
                std::stable_sort(meshes.begin(), meshes.end(), [](const auto* a, const auto* b) {
                    return a->stamp.size > b->stamp.size;
                });
                std::vector<const Asset::AssetData*> data;
                for (const auto* job : meshes) data.push_back(job->input);
                m_Geometry=m_Context.m_VirtualPreview->BeginStartupReads(data);
            }
        }
        m_Limit = std::min(m_Limit, m_Queue.size());
        m_Workers.reserve(m_Limit);
        for (std::size_t i = 0; i < m_Limit; ++i)
            m_Workers.emplace_back([this](std::stop_token stop) { Run(stop); });
        m_Context.m_LastImportStats.workers = m_Limit;
        FillWindow();
    }

    void EditorSceneImports::PublishPreviews() noexcept
    {
        if (m_Geometry) m_Context.m_VirtualPreview->PublishStartupReads(std::move(m_Geometry));
    }

    void EditorSceneImports::Run(std::stop_token stop)
    {
        while (!stop.stop_requested())
        {
            Decode decode;
            {
                std::unique_lock lock(m_Mutex);
                m_Wake.wait(lock, [&] { return stop.stop_requested() || !m_Work.empty(); });
                if (stop.stop_requested()) return;
                decode = std::move(m_Work.front());
                m_Work.pop_front();
            }
            decode();
        }
    }

    void EditorSceneImports::FillWindow()
    {
        auto& stats = m_Context.m_LastImportStats;
        // A large mesh may be consumed before its small neighbours. Let
        // finished workers move ahead without unbounding retained results.
        while (m_Active < 3 * m_Limit && m_Next < m_Queue.size())
        {
            auto& job = m_Queue[m_Next];
            if (!job.visited && job.stamp.size > m_MaxBytes - m_InFlightBytes) break;
            ++m_Next;
            if (job.visited) continue;
            // Copy immutable metadata. No worker has access to the registry,
            // manager, world, progress callbacks or any registered importer.
            Decode jobTask([asset = *job.input, duration = &job.decodeMs] {
                const auto before = std::chrono::steady_clock::now();
                const auto decoder = Asset::AssetImporter::CreateDefault();
                auto decoded = decoder.Import(asset);
                // The job vector is frozen before worker launch. The owner
                // reads this slot only after the corresponding future resolves.
                *duration = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-before).count();
                return decoded;
            });
            job.result = jobTask.get_future();
            {
                std::lock_guard lock(m_Mutex);
                m_Work.push_back(std::move(jobTask));
            }
            m_Wake.notify_one();
            ++m_Active;
            ++stats.scheduled;
            m_InFlightBytes += job.stamp.size;
            stats.peakWindowBytes = std::max(stats.peakWindowBytes, m_InFlightBytes);
        }
    }

    std::optional<Asset::AssetImportResult> EditorSceneImports::Take(const Asset::AssetData& asset)
    {
        if (m_Index.empty() || asset.m_bPackageEntry || asset.m_StagedContent) return {};
        const auto it = m_Index.find(asset.m_Path);
        if (it == m_Index.end()) return {};
        auto& job = m_Queue[it->second];
        job.visited = true;
        if (!job.result.valid()) return {};
        const auto start = std::chrono::steady_clock::now();
        auto result = job.result.get();
        auto& stats = m_Context.m_LastImportStats;
        const double wait = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        stats.waitMs += wait;
        m_LongestWaitMs = std::max(m_LongestWaitMs, wait);
        if (asset.m_Type == Asset::AssetType::StaticMesh)
        {
            m_MeshWaitMs += wait;
            m_MeshDecodeMs += job.decodeMs;
        }
        else m_TextureDecodeMs += job.decodeMs;
        --m_Active;
        m_InFlightBytes -= job.stamp.size;
        if (asset.m_Id != job.input->m_Id || asset.m_Type != job.input->m_Type ||
            asset.m_SourceFile != job.input->m_SourceFile || Stamp(asset.m_SourceFile) != job.stamp)
            return Asset::AssetImportResult{.m_ErrorMessage = "Asset source changed during scene opening"};
        ++stats.consumed;
        stats.sourceBytes += job.stamp.size;
        if (result.IsValid()) FillWindow();
        return result;
    }
}
