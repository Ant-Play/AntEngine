#include "PackageAssetStream.h"

#include "HeightfieldAsset.h"
#include "MaterialAsset.h"
#include "PrefabDocument.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"
#include "IO/NativeIoPath.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <stop_token>
#include <thread>

namespace Ant::Game
{
    using namespace Ant::Asset;

    namespace
    {
        void ValidateDecoded(const LoadedAsset& asset, const RuntimeAssetEntry& entry,
                             const AssetRegistry& registry)
        {
            std::vector<AssetDependency> references;
            switch (entry.m_Type)
            {
            case AssetType::Scene:
                references = CollectSceneDependencies(*asset.m_SceneDocument);
                break;
            case AssetType::Prefab:
                references = CollectSceneDependencies(asset.m_PrefabDocument->m_Template);
                break;
            case AssetType::Material:
                if (const auto& parent = asset.m_Material->GetParent(); parent.IsValid())
                    references.push_back({parent, AssetType::Material});
                for (auto slot : MaterialTextureSlots)
                {
                    const auto& reference = asset.m_Material->GetTextureReference(slot);
                    if (reference.IsValid())
                        references.push_back({reference, AssetType::Texture});
                }
                break;
            case AssetType::StaticMesh:
                for (const auto& section : asset.m_StaticMesh->GetSections())
                    if (section.m_Material.IsValid())
                        references.push_back({section.m_Material, AssetType::Material});
                break;
            case AssetType::Texture: {
                const auto& texture = asset.m_Texture;
                if (!texture || !texture->GetWidth() || !texture->GetHeight())
                    throw std::runtime_error("invalid texture dimensions");
                const auto pitch = static_cast<std::uint64_t>(texture->GetWidth()) * texture->GetBytesPerPixel();
                if (texture->GetRowPitchInBytes() != pitch ||
                    texture->GetPixels().size() / pitch != texture->GetHeight() ||
                    texture->GetPixels().size() % pitch != 0)
                    throw std::runtime_error("invalid staged texture level-zero layout");
                break;
            }
            case AssetType::Heightfield:
                if (!asset.m_Heightfield)
                    throw std::runtime_error("missing staged heightfield payload");
                break;
            default:
                break;
            }

            std::vector<AssetId> actual;
            for (const auto& reference : references)
                actual.push_back(
                    ResolveAssetReference(registry, reference.m_Reference, reference.m_ExpectedType)
                        .m_Id);
            std::ranges::sort(actual);
            actual.erase(std::unique(actual.begin(), actual.end()), actual.end());
            if (actual != entry.m_Dependencies)
                throw std::runtime_error(
                    "manifest dependencies disagree with staged asset content " +
                    entry.m_LogicalPath.ToString());
        }

        void OpenVirtualAsset(LoadedAsset& asset, const RuntimeAssetEntry& entry,
                              const std::filesystem::path& root)
        {
            if (!entry.m_Virtual)
                return;
            const auto& files = *entry.m_Virtual;
            const auto path = Ant::Core::ToNativeIoPath(ResolveRuntimeFile(root, files.m_Pages.m_Path));
            auto index = LoadVirtualAssetIndex(entry.m_Type, ReadPackageFile(root, files.m_Index), path);
            if (!index)
                throw std::runtime_error(index.GetError());
            if (entry.m_Type == AssetType::Texture)
            {
                const auto& last = index.GetValue().m_TextureMips.back();
                if (asset.m_Texture->GetWidth() != std::max(1u, last.m_Width / 2) ||
                    asset.m_Texture->GetHeight() != std::max(1u, last.m_Height / 2))
                    throw std::runtime_error("mip tail dimensions disagree with the virtual texture index");
            }
            else
            {
                const auto& sections = asset.m_StaticMesh->GetSections();
                std::vector<std::uint64_t> fallbackIndices(std::max<std::size_t>(1, sections.size()));
                std::uint64_t fallbackVertexCount = 0;
                for (const auto& cluster : index.GetValue().m_GeometryClusters)
                {
                    if (cluster.m_Section >= fallbackIndices.size())
                        throw std::runtime_error("invalid virtual geometry material section");
                    fallbackIndices[cluster.m_Section] += cluster.m_Lods.front().m_IndexCount;
                    fallbackVertexCount += cluster.m_Lods.front().m_VertexCount;
                }
                if (!index.GetValue().m_GeometryGroups.empty() && fallbackVertexCount != asset.m_StaticMesh->GetVertexCount())
                    throw std::runtime_error("virtual geometry groups disagree with the fallback vertices");
                for (std::size_t section = 0; section < fallbackIndices.size(); ++section)
                    if (fallbackIndices[section] != (sections.empty()
                        ? asset.m_StaticMesh->GetIndexCount() : sections[section].m_IndexCount))
                        throw std::runtime_error("virtual geometry levels disagree with the fallback mesh");
            }
            asset.m_VirtualAsset = Ant::MakeShared<const VirtualAssetIndex>(std::move(index.GetValue()));
        }

        LoadedAsset CopyForPublication(const LoadedAsset& decoded)
        {
            LoadedAsset result;
            result.m_Data = decoded.m_Data;
            result.m_Type = decoded.m_Type;
            result.m_StaticMesh = decoded.m_StaticMesh;
            result.m_Texture = decoded.m_Texture;
            result.m_Heightfield = decoded.m_Heightfield;
            result.m_VirtualAsset = decoded.m_VirtualAsset;
            result.m_SceneDocument = decoded.m_SceneDocument;
            result.m_PrefabDocument = decoded.m_PrefabDocument;
            result.m_ScriptProgram = decoded.m_ScriptProgram;
            // AssetManager binds texture handles in its own material instance.
            if (decoded.m_Material)
                result.m_Material = Ant::MakeShared<MaterialAsset>(*decoded.m_Material);
            return result;
        }
    } // namespace

    struct PackageAssetStream::Impl final
    {
        struct Job final
        {
            Job(AssetId id, std::uint64_t work, bool prepareSkinGI)
                : m_Id(id), m_Work(work), m_StopDerivedWork(prepareSkinGI ? std::stop_source{} : std::stop_source{std::nostopstate}) {}
            AssetId m_Id;
            std::uint64_t m_Work;
            std::map<StreamRequestId, StreamPriority> m_Leases;
            StreamRequestState m_State = StreamRequestState::Pending;
            bool m_bInFlight = false;
            std::string m_Error;
            LoadedAsset m_Payload;
            std::stop_source m_StopDerivedWork;
        };

        struct RequestRecord final
        {
            AssetId m_Root;
            StreamPriority m_Priority;
            std::vector<AssetId> m_Assets;
            std::set<AssetId> m_MaterialTextures;
            std::vector<AssetId> m_StaticMeshes;
            std::vector<AssetId> m_Materials;
            std::size_t m_PendingAssets = 0;
            bool m_bDecodeFailed = false;
            bool m_bPreparingTraceAlpha = false;
            bool m_bTraceAlphaReady = false;
            std::string m_TraceAlphaError;
        };

        using Clock = std::chrono::steady_clock;

        static std::uint64_t Micros(Clock::duration duration)
        {
            return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(duration).count());
        }

        void Event(StreamRequestId ticket, AssetId id, StreamPriority priority, StreamStage stage,
                   unsigned thread = 0, Clock::time_point start = Clock::now(), std::uint64_t duration = 0,
                   std::uint64_t work = 0) noexcept
        {
            try
            {
                if (m_Events.size() == 8192)
                {
                    m_Events.pop_front();
                    ++m_Stats.m_DroppedEvents;
                }
                m_Events.push_back({ticket, id, stage, Micros(start - m_Epoch), duration, thread, priority, work});
            }
            catch (...) { ++m_Stats.m_DroppedEvents; }
        }

        Impl(std::filesystem::path root, const RuntimeManifest& manifest,
             const AssetRegistry& registry, AssetImporter decoder, unsigned workerCount, std::optional<float> skinGICell)
            : m_Root(std::move(root)), m_Registry(registry), m_Decoder(std::move(decoder)), m_SkinGICell(skinGICell)
        {
            for (const auto& entry : manifest.m_Assets)
            {
                m_Index.emplace(entry.m_Id, entry);
                m_ReadsByAsset.emplace(entry.m_Id, 0);
            }
            try
            {
                m_Workers.reserve(std::max(1u, workerCount));
                for (unsigned i = 0; i < std::max(1u, workerCount); ++i)
                    m_Workers.emplace_back([this, thread = i + 1] { Run(thread); });
            }
            catch (...)
            {
                Stop();
                throw;
            }
        }

        ~Impl() { Stop(); }

        void Stop() noexcept
        {
            {
                std::lock_guard lock(m_Mutex);
                m_Stop = true;
                for (const auto& [id, job] : m_Jobs)
                    if (job->m_bInFlight) job->m_StopDerivedWork.request_stop();
            }
            m_Wake.notify_all();
            for (auto& worker : m_Workers) worker.join();
        }

        std::vector<AssetId> Closure(AssetId root) const
        {
            std::vector<AssetId> pending{root};
            std::vector<AssetId> result;
            std::set<AssetId> visited;
            while (!pending.empty())
            {
                const auto id = pending.back();
                pending.pop_back();
                if (!visited.insert(id).second)
                    continue;
                const auto it = m_Index.find(id);
                if (it == m_Index.end())
                    throw std::runtime_error("unknown staged asset " + id.ToString());
                result.push_back(id);
                pending.insert(pending.end(), it->second.m_Dependencies.begin(),
                               it->second.m_Dependencies.end());
            }
            return result;
        }

        StreamRequestState Inspect(StreamRequestId ticket, std::string& error) const
        {
            error.clear();
            const auto request = m_Requests.find(ticket);
            if (request == m_Requests.end())
                return StreamRequestState::Canceled;
            bool pending = false;
            for (auto id : request->second.m_Assets)
            {
                const auto& job = *m_Jobs.at(id);
                if (job.m_State == StreamRequestState::Failed)
                {
                    error = job.m_Error;
                    return job.m_State;
                }
                pending |= job.m_State == StreamRequestState::Pending;
            }
            if (!request->second.m_TraceAlphaError.empty())
            {
                error = request->second.m_TraceAlphaError;
                return StreamRequestState::Failed;
            }
            return pending || (!request->second.m_Materials.empty() && !request->second.m_bTraceAlphaReady)
                ? StreamRequestState::Pending : StreamRequestState::Ready;
        }

        StreamRequestId FindTraceAlphaRequest() const
        {
            StreamRequestId selected = 0;
            StreamPriority priority = StreamPriority::Prefetch;
            for (const auto& [id, request] : m_Requests)
            {
                if (request.m_Materials.empty() || request.m_PendingAssets || request.m_bDecodeFailed ||
                    request.m_bPreparingTraceAlpha || request.m_bTraceAlphaReady || !request.m_TraceAlphaError.empty())
                    continue;
                if (!selected || request.m_Priority > priority)
                {
                    selected = id;
                    priority = request.m_Priority;
                }
            }
            return selected;
        }

        void PrepareRequestTraceAlpha(StreamRequestId id)
        {
            const auto start = Clock::now();
            std::uint64_t bytes = 0;
            std::uint64_t texturesPrepared = 0;
            std::string error;
            try
            {
                std::map<AssetId, Ant::SharedPtr<const MaterialAsset>> materials;
                std::map<AssetId, Ant::SharedPtr<const TextureAsset>> textures;
                {
                    std::lock_guard lock(m_Mutex);
                    const auto observed = m_Requests.find(id);
                    if (observed == m_Requests.end())
                        return;
                    for (const auto asset : observed->second.m_Materials)
                        materials.emplace(asset, m_Jobs.at(asset)->m_Payload.m_Material);
                    for (const auto asset : observed->second.m_MaterialTextures)
                        textures.emplace(asset, m_Jobs.at(asset)->m_Payload.m_Texture);
                }

                std::map<AssetId, MaterialAsset> effective;
                std::set<AssetId> resolving;
                const auto resolve = [&](const auto& self, AssetId asset) -> const MaterialAsset& {
                    if (const auto found = effective.find(asset); found != effective.end())
                        return found->second;
                    if (!resolving.insert(asset).second)
                        throw std::runtime_error("material inheritance cycle in decoded package");
                    const auto& material = *materials.at(asset);
                    const auto& reference = material.GetParent();
                    auto resolved = reference.IsValid()
                        ? material.WithResolvedParent(self(self, ResolveAssetReference(m_Registry, reference, AssetType::Material).m_Id))
                        : material;
                    resolving.erase(asset);
                    return effective.emplace(asset, std::move(resolved)).first->second;
                };
                std::set<AssetId> alphaSources;
                for (const auto& entry : materials)
                {
                    const auto& material = resolve(resolve, entry.first);
                    const auto& surface = material.GetSurfaceParameters();
                    const auto& albedo = material.GetAlbedoTextureReference();
                    if (surface.m_bAlphaMasked && surface.m_AlphaCutoff > 0 && albedo.IsValid())
                        alphaSources.insert(ResolveAssetReference(m_Registry, albedo, AssetType::Texture).m_Id);
                }
                for (const auto asset : alphaSources)
                {
                    // This is also the decoded mip tail when the texture uses virtual pages.
                    const auto lookup = textures.at(asset)->PrepareTraceAlpha(true);
                    bytes += lookup.m_ExtractedBytes;
                    texturesPrepared += lookup.m_ExtractedBytes != 0;
                }
            }
            catch (const std::exception& e)
            {
                error = std::string("could not prepare package material trace alpha: ") + e.what();
            }
            {
                std::lock_guard lock(m_Mutex);
                m_Stats.m_TraceAlphaPreparedTextures += texturesPrepared;
                m_Stats.m_TraceAlphaPrepareBytes += bytes;
                m_Stats.m_TraceAlphaPrepareMicroseconds += Micros(Clock::now() - start);
                if (const auto request = m_Requests.find(id); request != m_Requests.end())
                {
                    request->second.m_bTraceAlphaReady = error.empty();
                    request->second.m_TraceAlphaError = std::move(error);
                }
            }
            m_Wake.notify_all();
        }

        void BindDecodedTextureIdentity(TextureAsset& texture, const RuntimeAssetEntry& entry)
        {
            texture.SetVerifiedNativePayloadSha256(entry.m_File.m_Sha256);
            std::lock_guard lock(m_Mutex);
            auto& slot = m_TraceAlphaCaches[entry.m_File.m_Sha256];
            if (auto shared = slot.Lock())
                texture.m_TraceAlphaCache = std::move(shared);
            else
                slot = texture.m_TraceAlphaCache;
        }

        void ReleaseLease(AssetId id, StreamRequestId ticket, bool recordCancellation, bool throughSceneSync = false) noexcept
        {
            const auto found = m_Jobs.find(id);
            auto& job = *found->second;
            job.m_Leases.erase(ticket);
            if (!job.m_Leases.empty()) return;
            if (job.m_State == StreamRequestState::Ready)
                --m_Stats.m_ResidentAssets;
            else if (job.m_State == StreamRequestState::Failed)
                --m_Stats.m_FailedJobs;
            else
            {
                if (recordCancellation) ++m_Stats.m_Canceled;
                if (job.m_bInFlight)
                {
                    job.m_StopDerivedWork.request_stop();
                    ++m_Stats.m_CanceledInFlightJobs;
                }
            }
            // Remove the lease and all observable residency immediately. Large decoded
            // arrays can then die outside the stream lock, on an existing IO worker.
            // A fixed bound keeps cancellation noexcept, even under memory pressure.
            if (job.m_State == StreamRequestState::Ready && (m_RetiredCount + m_AfterSyncCount) < m_Retired.size())
            {
                if (throughSceneSync)
                    m_AfterSync[m_AfterSyncCount++] = std::move(found->second);
                else
                    m_Retired[m_RetiredCount++] = std::move(found->second);
            }
            m_Jobs.erase(found);
        }

        void Run(unsigned thread)
        {
            for (;;)
            {
                Ant::SharedPtr<Job> job;
                StreamRequestId traceAlphaRequest = 0;
                StreamRequestId ticket = 0;
                StreamPriority priority = StreamPriority::Prefetch;
                {
                    std::unique_lock lock(m_Mutex);
                    m_Wake.wait(lock, [&] {
                        traceAlphaRequest = FindTraceAlphaRequest();
                        return m_Stop || traceAlphaRequest || !m_Queue.empty() || m_RetiredCount;
                    });
                    if (m_Stop)
                        return;
                    if (m_RetiredCount && !traceAlphaRequest && m_Queue.empty())
                    {
                        auto retired = std::move(m_Retired[--m_RetiredCount]);
                        lock.unlock();
                        retired.Reset();
                        continue;
                    }
                    auto selected = m_Queue.end();
                    for (auto candidate = m_Queue.begin(); candidate != m_Queue.end(); ++candidate)
                    {
                        for (const auto& [lease, leasePriority] : (*candidate)->m_Leases)
                        {
                            if (ticket && leasePriority <= priority) continue;
                            selected = candidate;
                            ticket = lease;
                            priority = leasePriority;
                        }
                        if (priority == StreamPriority::Interactive) break;
                    }
                    if (traceAlphaRequest && (!ticket || m_Requests.at(traceAlphaRequest).m_Priority >= priority))
                        m_Requests.at(traceAlphaRequest).m_bPreparingTraceAlpha = true;
                    else
                    {
                        traceAlphaRequest = 0;
                        if (selected == m_Queue.end()) continue;
                        job = std::move(*selected);
                        m_Queue.erase(selected);
                        job->m_bInFlight = true;
                        ++m_Stats.m_InFlightJobs;
                    }
                }
                if (traceAlphaRequest)
                {
                    PrepareRequestTraceAlpha(traceAlphaRequest);
                    continue;
                }
                std::uint64_t size = 0;
                std::uint64_t decodeUs = 0, ioUs = 0;
                std::uint64_t skinGIUs = 0;
                AssetImportResult result;
                const auto ioStart = Clock::now();
                auto decodeStart = ioStart;
                bool startedDecode = false;
                bool skipDecode = false;
                try
                {
                    const auto& entry = m_Index.at(job->m_Id);
                    const auto& data = *m_Registry.FindById(job->m_Id);
                    const auto maxBytes = entry.m_Type == AssetType::Heightfield
                        ? MaxAntHeightfieldBytes : std::numeric_limits<std::size_t>::max();
                    auto bytes = ReadPackageFile(m_Root, entry.m_File, maxBytes);
                    decodeStart = Clock::now();
                    ioUs = Micros(decodeStart - ioStart);
                    size = bytes.size();
                    {
                        std::lock_guard lock(m_Mutex);
                        skipDecode = m_Stop || job->m_Leases.empty();
                    }
                    if (!skipDecode)
                    {
                        startedDecode = true;
                        if (ReadCookedAssetVersion(entry.m_Type, bytes) != entry.m_File.m_Version)
                            throw std::runtime_error("staged asset version mismatch");
                        result = m_Decoder.Import(data, std::as_bytes(std::span(bytes)));
                        if (!result.IsValid()) throw std::runtime_error(result.m_ErrorMessage);
                        ValidateDecoded(result.m_LoadedAsset, entry, m_Registry);
                        if (m_SkinGICell && entry.m_Type == AssetType::StaticMesh &&
                            !result.m_LoadedAsset.m_StaticMesh->GetSkinVertices().empty())
                        {
                            const auto skinGIBegin = Clock::now();
                            result.m_LoadedAsset.m_StaticMesh->PrepareVerifiedSkinGITrace(
                                *m_SkinGICell, job->m_StopDerivedWork.get_token());
                            skinGIUs = Micros(Clock::now() - skinGIBegin);
                        }
                        if (entry.m_Type == AssetType::Texture)
                            BindDecodedTextureIdentity(*result.m_LoadedAsset.m_Texture, entry);
                        OpenVirtualAsset(result.m_LoadedAsset, entry, m_Root);
                    }
                }
                catch (const std::exception& e)
                {
                    result.m_bSuccess = false;
                    result.m_ErrorMessage =
                        m_Index.at(job->m_Id).m_LogicalPath.ToString() + ": " + e.what();
                }
                const auto completed = Clock::now();
                if (startedDecode) decodeUs = Micros(completed - decodeStart);
                else if (!skipDecode) ioUs = Micros(completed - ioStart);
                if (!result.IsValid()) result.m_LoadedAsset = {};
                {
                    std::unique_lock lock(m_Mutex);
                    if (job->m_Leases.empty() && result.IsValid())
                    {
                        // Detached jobs cannot gain new leases. Retire their decoded result outside the lock.
                        lock.unlock();
                        result.m_LoadedAsset = {};
                        lock.lock();
                    }
                    ++m_Stats.m_PayloadReads;
                    ++m_ReadsByAsset.at(job->m_Id);
                    m_Stats.m_PayloadBytes += size;
                    m_Stats.m_DecodeMicroseconds += decodeUs;
                    m_Stats.m_SkinGIPrepareMicroseconds += skinGIUs;
                    if (result.IsValid() && result.m_LoadedAsset.m_StaticMesh &&
                        result.m_LoadedAsset.m_StaticMesh->GetPreparedSkinGITrace())
                        ++m_Stats.m_SkinGIPreparedMeshes;
                    m_Stats.m_ReadAndVerifyMicroseconds += ioUs;
                    Event(ticket, job->m_Id, priority, StreamStage::Read, thread, ioStart, ioUs, job->m_Work);
                    if (startedDecode) Event(ticket, job->m_Id, priority, StreamStage::Decode, thread, decodeStart, decodeUs, job->m_Work);
                    if (!skipDecode && !result.IsValid())
                        Event(ticket, job->m_Id, priority, StreamStage::Failed, thread, completed, 0, job->m_Work);
                    job->m_bInFlight = false;
                    --m_Stats.m_InFlightJobs;
                    if (job->m_Leases.empty())
                        --m_Stats.m_CanceledInFlightJobs;
                    else if (!skipDecode)
                    {
                        job->m_Payload = std::move(result.m_LoadedAsset);
                        job->m_Error = std::move(result.m_ErrorMessage);
                        job->m_State = result.IsValid() ? StreamRequestState::Ready
                                                        : StreamRequestState::Failed;
                        for (const auto& lease : job->m_Leases)
                        {
                            auto& request = m_Requests.at(lease.first);
                            --request.m_PendingAssets;
                            request.m_bDecodeFailed |= !result.IsValid();
                        }
                        if (result.IsValid()) ++m_Stats.m_ResidentAssets;
                        else ++m_Stats.m_FailedJobs;
                    }
                }
                m_Wake.notify_all();
            }
        }

        std::filesystem::path m_Root;
        const AssetRegistry& m_Registry;
        AssetImporter m_Decoder;
        const std::optional<float> m_SkinGICell;
        std::map<AssetId, RuntimeAssetEntry> m_Index;
        mutable std::mutex m_Mutex;
        mutable std::condition_variable m_Wake;
        std::map<StreamRequestId, RequestRecord> m_Requests;
        std::map<AssetId, Ant::SharedPtr<Job>> m_Jobs;
        std::map<std::string, Ant::WeakPtr<TextureAsset::TraceAlphaCache>> m_TraceAlphaCaches;
        std::array<Ant::SharedPtr<Job>, 512> m_Retired, m_AfterSync;
        std::size_t m_RetiredCount = 0, m_AfterSyncCount = 0;
        std::deque<Ant::SharedPtr<Job>> m_Queue;
        std::map<AssetId,std::uint64_t> m_ReadsByAsset;
        PackageStreamStats m_Stats;
        Clock::time_point m_Epoch = Clock::now();
        std::deque<PackageStreamEvent> m_Events;
        StreamRequestId m_Next = 1;
        std::uint64_t m_NextWork = 1;
        bool m_Stop = false;
        std::vector<std::thread> m_Workers;
    };

    PackageAssetStream::PackageAssetStream(std::filesystem::path root,
                                           const RuntimeManifest& manifest,
                                           const AssetRegistry& registry, AssetImporter decoder, unsigned workerCount,
                                           std::optional<float> skinGICell)
        : m_Impl(Ant::MakeUnique<Impl>(std::move(root), manifest, registry, std::move(decoder), workerCount, skinGICell))
    {
    }
    PackageAssetStream::~PackageAssetStream() = default;

    StreamRequestId PackageAssetStream::Request(AssetId root, StreamPriority priority)
    {
        const auto ids = m_Impl->Closure(root);
        std::set<AssetId> materialTextures;
        std::vector<AssetId> staticMeshes;
        std::vector<AssetId> materials;
        for (const auto id : ids)
        {
            const auto& entry = m_Impl->m_Index.at(id);
            if (entry.m_Type == AssetType::StaticMesh)
                staticMeshes.push_back(id);
            if (entry.m_Type == AssetType::Material)
            {
                materials.push_back(id);
                for (const auto dependency : entry.m_Dependencies)
                    if (m_Impl->m_Index.at(dependency).m_Type == AssetType::Texture)
                        materialTextures.insert(dependency);
            }
        }
        std::lock_guard lock(m_Impl->m_Mutex);
        if (!m_Impl->m_Next)
            throw std::overflow_error("stream request IDs exhausted");
        const auto ticket = m_Impl->m_Next++;
        auto& request = m_Impl->m_Requests.emplace(ticket,
            Impl::RequestRecord{root, priority, {}, std::move(materialTextures),
                std::move(staticMeshes), std::move(materials)}).first->second;
        auto& acquired = request.m_Assets;
        try
        {
            acquired.reserve(ids.size());
            for (auto id : ids)
            {
                auto found = m_Impl->m_Jobs.find(id);
                if (found == m_Impl->m_Jobs.end())
                {
                    if (!m_Impl->m_NextWork) throw std::overflow_error("stream work IDs exhausted");
                    const auto prepareSkinGI = m_Impl->m_SkinGICell && m_Impl->m_Index.at(id).m_Type == AssetType::StaticMesh;
                    auto job = Ant::MakeShared<Impl::Job>(id, m_Impl->m_NextWork++, prepareSkinGI);
                    job->m_Leases.emplace(ticket, priority);
                    m_Impl->m_Jobs.emplace(id, job);
                    acquired.push_back(id);
                    m_Impl->m_Queue.push_back(std::move(job));
                    ++request.m_PendingAssets;
                    continue;
                }
                found->second->m_Leases.emplace(ticket, priority);
                request.m_PendingAssets += found->second->m_State == StreamRequestState::Pending;
                request.m_bDecodeFailed |= found->second->m_State == StreamRequestState::Failed;
                ++m_Impl->m_Stats.m_Coalesced;
                acquired.push_back(id);
            }
        }
        catch (...)
        {
            for (auto id : acquired)
                m_Impl->ReleaseLease(id, ticket, false);
            std::erase_if(m_Impl->m_Queue, [](const auto& job) { return job->m_Leases.empty(); });
            m_Impl->m_Requests.erase(ticket);
            throw;
        }
        m_Impl->Event(ticket, root, priority, StreamStage::Requested);
        for (auto id : acquired)
            m_Impl->Event(ticket, id, priority, StreamStage::DependsOn, 0, Impl::Clock::now(), 0, m_Impl->m_Jobs.at(id)->m_Work);
        m_Impl->m_Wake.notify_all();
        return ticket;
    }

    StreamRequestState PackageAssetStream::State(StreamRequestId ticket, std::string& error) const
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        return m_Impl->Inspect(ticket, error);
    }

    StreamRequestState PackageAssetStream::Wait(StreamRequestId ticket, std::string& error) const
    {
        std::unique_lock lock(m_Impl->m_Mutex);
        StreamRequestState state;
        const auto start = std::chrono::steady_clock::now();
        m_Impl->m_Wake.wait(lock, [&] {
            state = m_Impl->Inspect(ticket, error);
            return state != StreamRequestState::Pending;
        });
        m_Impl->m_Stats.m_BlockingWaitMicroseconds += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count());
        return state;
    }

    std::vector<AssetId> PackageAssetStream::Assets(StreamRequestId ticket) const
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        return m_Impl->m_Requests.at(ticket).m_Assets;
    }

    std::vector<Ant::SharedPtr<const TextureAsset>> PackageAssetStream::ReadyMaterialTextures(
        StreamRequestId ticket) const
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto request = m_Impl->m_Requests.find(ticket);
        if (request == m_Impl->m_Requests.end())
            return {};
        std::vector<Ant::SharedPtr<const TextureAsset>> ready;
        ready.reserve(request->second.m_MaterialTextures.size());
        for (const auto id : request->second.m_MaterialTextures)
        {
            const auto& job = *m_Impl->m_Jobs.at(id);
            if (job.m_State == StreamRequestState::Ready)
                ready.push_back(job.m_Payload.m_Texture);
        }
        return ready;
    }

    std::vector<Ant::SharedPtr<const StaticMeshAsset>> PackageAssetStream::ReadyStaticMeshes(
        StreamRequestId ticket) const
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto request = m_Impl->m_Requests.find(ticket);
        if (request == m_Impl->m_Requests.end())
            return {};
        std::vector<Ant::SharedPtr<const StaticMeshAsset>> ready;
        ready.reserve(request->second.m_StaticMeshes.size());
        for (const auto id : request->second.m_StaticMeshes)
        {
            const auto& job = *m_Impl->m_Jobs.at(id);
            if (job.m_State == StreamRequestState::Ready)
            {
                // For virtual geometry the package's decoded mesh is its ordinary fallback draw.
                ready.push_back(job.m_Payload.m_StaticMesh);
            }
        }
        return ready;
    }

    void PackageAssetStream::AdvanceRegionFrame() noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        if (!m_Impl->m_AfterSyncCount) return;
        while (m_Impl->m_AfterSyncCount)
            m_Impl->m_Retired[m_Impl->m_RetiredCount++] = std::move(m_Impl->m_AfterSync[--m_Impl->m_AfterSyncCount]);
        m_Impl->m_Wake.notify_all();
    }

    void PackageAssetStream::Release(StreamRequestId ticket, bool throughSceneSync) noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto it = m_Impl->m_Requests.find(ticket);
        if (it == m_Impl->m_Requests.end())
            return;
        m_Impl->Event(ticket, it->second.m_Root, it->second.m_Priority, StreamStage::Released);
        for (auto id : it->second.m_Assets)
            m_Impl->ReleaseLease(id, ticket, true, throughSceneSync);
        std::erase_if(m_Impl->m_Queue, [](const auto& job) { return job->m_Leases.empty(); });
        m_Impl->m_Requests.erase(it);
        m_Impl->m_Wake.notify_all();
    }

    void PackageAssetStream::Published(StreamRequestId ticket) noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto request = m_Impl->m_Requests.find(ticket);
        if (request != m_Impl->m_Requests.end())
            m_Impl->Event(ticket, request->second.m_Root, request->second.m_Priority, StreamStage::Published);
    }

    std::vector<PackageStreamEvent> PackageAssetStream::DrainEvents()
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        std::vector<PackageStreamEvent> events(m_Impl->m_Events.begin(), m_Impl->m_Events.end());
        m_Impl->m_Events.clear();
        return events;
    }

    std::uint64_t PackageAssetStream::ReadsFor(AssetId id) const noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto found = m_Impl->m_ReadsByAsset.find(id);
        return found == m_Impl->m_ReadsByAsset.end() ? 0 : found->second;
    }

    PackageStreamStats PackageAssetStream::GetStats() const noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        auto stats = m_Impl->m_Stats;
        stats.m_LeasedJobs = m_Impl->m_Jobs.size();
        stats.m_RetiringAssets = m_Impl->m_RetiredCount + m_Impl->m_AfterSyncCount;
        stats.m_QueuedJobs = m_Impl->m_Queue.size();
        stats.m_ActiveTickets = m_Impl->m_Requests.size();
        return stats;
    }

    bool PackageAssetStream::HasImporter(AssetType type, const std::filesystem::path& file) const
    {
        return m_Impl->m_Decoder.HasImporter(type, file);
    }

    AssetImportResult PackageAssetStream::Import(
        const AssetData& data, std::optional<std::span<const std::byte>> authoritativeContent) const
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto job = m_Impl->m_Jobs.find(data.m_Id);
        if (authoritativeContent || job == m_Impl->m_Jobs.end() ||
            job->second->m_State != StreamRequestState::Ready)
            return {.m_ErrorMessage =
                        "verified asset is not ready for publication: " + data.m_Path.ToString()};
        return {.m_bSuccess = true, .m_LoadedAsset = CopyForPublication(job->second->m_Payload)};
    }
} // namespace Ant::Game
