#include "PackageAssetStream.h"

#include "MaterialAsset.h"
#include "PrefabDocument.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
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
                const auto pitch = static_cast<std::uint64_t>(texture->GetWidth()) * 4;
                if (texture->GetRowPitchInBytes() != pitch ||
                    texture->GetPixels().size() / pitch != texture->GetHeight() ||
                    texture->GetPixels().size() % pitch != 0)
                    throw std::runtime_error("invalid staged texture level-zero layout");
                break;
            }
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

        LoadedAsset CopyForPublication(const LoadedAsset& decoded)
        {
            LoadedAsset result;
            result.m_Data = decoded.m_Data;
            result.m_Type = decoded.m_Type;
            result.m_StaticMesh = decoded.m_StaticMesh;
            result.m_Texture = decoded.m_Texture;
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
            explicit Job(AssetId id) : m_Id(id) {}
            AssetId m_Id;
            std::size_t m_Leases = 0;
            StreamRequestState m_State = StreamRequestState::Pending;
            std::string m_Error;
            LoadedAsset m_Payload;
        };

        Impl(std::filesystem::path root, const RuntimeManifest& manifest,
             const AssetRegistry& registry, AssetImporter decoder)
            : m_Root(std::move(root)), m_Registry(registry), m_Decoder(std::move(decoder))
        {
            for (const auto& entry : manifest.m_Assets)
            {
                m_Index.emplace(entry.m_Id, entry);
                m_ReadsByAsset.emplace(entry.m_Id, 0);
            }
            m_Worker = std::thread([this] { Run(); });
        }

        ~Impl()
        {
            {
                std::lock_guard lock(m_Mutex);
                m_Stop = true;
            }
            m_Wake.notify_all();
            if (m_Worker.joinable())
                m_Worker.join();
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
            const auto request = m_Requests.find(ticket);
            if (request == m_Requests.end())
                return StreamRequestState::Canceled;
            bool pending = false;
            for (auto id : request->second)
            {
                const auto& job = *m_Jobs.at(id);
                if (job.m_State == StreamRequestState::Failed)
                {
                    error = job.m_Error;
                    return job.m_State;
                }
                pending |= job.m_State == StreamRequestState::Pending;
            }
            return pending ? StreamRequestState::Pending : StreamRequestState::Ready;
        }

        void Run()
        {
            for (;;)
            {
                Ant::SharedPtr<Job> job;
                {
                    std::unique_lock lock(m_Mutex);
                    m_Wake.wait(lock, [&] { return m_Stop || !m_Queue.empty(); });
                    if (m_Stop)
                        return;
                    job = std::move(m_Queue.front());
                    m_Queue.pop_front();
                    if (!job->m_Leases)
                        continue;
                }
                std::uint64_t size = 0;
                std::uint64_t decodeUs = 0, ioUs = 0;
                AssetImportResult result;
                try
                {
                    const auto& entry = m_Index.at(job->m_Id);
                    const auto& data = *m_Registry.FindById(job->m_Id);
                    const auto ioStart = std::chrono::steady_clock::now();
                    auto bytes = ReadPackageFile(m_Root, entry.m_File);
                    ioUs = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - ioStart).count());
                    size = bytes.size();
                    const auto begin = std::chrono::steady_clock::now();
                    if (ReadCookedAssetVersion(entry.m_Type, bytes) != entry.m_File.m_Version)
                        throw std::runtime_error("staged asset version mismatch");
                    result = m_Decoder.Import(data, std::as_bytes(std::span(bytes)));
                    if (!result.IsValid())
                        throw std::runtime_error(result.m_ErrorMessage);
                    ValidateDecoded(result.m_LoadedAsset, entry, m_Registry);
                    decodeUs = static_cast<std::uint64_t>(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::steady_clock::now() - begin)
                            .count());
                }
                catch (const std::exception& e)
                {
                    result.m_bSuccess = false;
                    result.m_ErrorMessage =
                        m_Index.at(job->m_Id).m_LogicalPath.ToString() + ": " + e.what();
                }
                {
                    std::lock_guard lock(m_Mutex);
                    ++m_Stats.m_PayloadReads;
                    ++m_ReadsByAsset.at(job->m_Id);
                    m_Stats.m_PayloadBytes += size;
                    m_Stats.m_DecodeMicroseconds += decodeUs;
                    m_Stats.m_ReadAndVerifyMicroseconds += ioUs;
                    if (job->m_Leases)
                    {
                        job->m_Payload = std::move(result.m_LoadedAsset);
                        job->m_Error = std::move(result.m_ErrorMessage);
                        job->m_State = result.IsValid() ? StreamRequestState::Ready
                                                        : StreamRequestState::Failed;
                    }
                }
                m_Wake.notify_all();
            }
        }

        std::filesystem::path m_Root;
        const AssetRegistry& m_Registry;
        AssetImporter m_Decoder;
        std::map<AssetId, RuntimeAssetEntry> m_Index;
        mutable std::mutex m_Mutex;
        mutable std::condition_variable m_Wake;
        std::map<StreamRequestId, std::vector<AssetId>> m_Requests;
        std::map<AssetId, Ant::SharedPtr<Job>> m_Jobs;
        std::deque<Ant::SharedPtr<Job>> m_Queue;
        std::map<AssetId,std::uint64_t> m_ReadsByAsset;
        PackageStreamStats m_Stats;
        StreamRequestId m_Next = 1;
        bool m_Stop = false;
        std::thread m_Worker;
    };

    PackageAssetStream::PackageAssetStream(std::filesystem::path root,
                                           const RuntimeManifest& manifest,
                                           const AssetRegistry& registry, AssetImporter decoder)
        : m_Impl(Ant::MakeUnique<Impl>(std::move(root), manifest, registry, std::move(decoder)))
    {
    }
    PackageAssetStream::~PackageAssetStream() = default;

    StreamRequestId PackageAssetStream::Request(AssetId root)
    {
        const auto ids = m_Impl->Closure(root);
        std::lock_guard lock(m_Impl->m_Mutex);
        if (!m_Impl->m_Next)
            throw std::overflow_error("stream request IDs exhausted");
        const auto ticket = m_Impl->m_Next++;
        auto& acquired = m_Impl->m_Requests[ticket];
        try
        {
            acquired.reserve(ids.size());
            for (auto id : ids)
            {
                auto found = m_Impl->m_Jobs.find(id);
                if (found == m_Impl->m_Jobs.end())
                {
                    auto job = Ant::MakeShared<Impl::Job>(id);
                    m_Impl->m_Queue.push_back(job);
                    found = m_Impl->m_Jobs.emplace(id, std::move(job)).first;
                }
                else
                    ++m_Impl->m_Stats.m_Coalesced;
                ++found->second->m_Leases;
                acquired.push_back(id);
            }
        }
        catch (...)
        {
            for (auto id : acquired)
                if (--m_Impl->m_Jobs.at(id)->m_Leases == 0)
                    m_Impl->m_Jobs.erase(id);
            m_Impl->m_Requests.erase(ticket);
            throw;
        }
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
        return m_Impl->m_Requests.at(ticket);
    }

    void PackageAssetStream::Release(StreamRequestId ticket) noexcept
    {
        std::lock_guard lock(m_Impl->m_Mutex);
        const auto it = m_Impl->m_Requests.find(ticket);
        if (it == m_Impl->m_Requests.end())
            return;
        for (auto id : it->second)
        {
            auto job = m_Impl->m_Jobs.find(id);
            if (--job->second->m_Leases == 0)
            {
                if (job->second->m_State == StreamRequestState::Pending)
                    ++m_Impl->m_Stats.m_Canceled;
                m_Impl->m_Jobs.erase(job);
            }
        }
        m_Impl->m_Requests.erase(it);
        m_Impl->m_Wake.notify_all();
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
        stats.m_ResidentAssets = m_Impl->m_Jobs.size();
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
