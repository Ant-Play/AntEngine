#pragma once

#include "AssetImporter.h"
#include "RuntimePackage.h"
#include "Templates/UniquePtr.h"

#include <cstdint>

namespace Ant::Game
{
    using StreamRequestId = std::uint64_t;

    enum class StreamPriority : std::uint8_t { Prefetch, Normal, Interactive };
    enum class StreamStage : std::uint8_t { Requested, DependsOn, Read, Decode, Released, Published, Failed };

    struct PackageStreamEvent final
    {
        StreamRequestId m_Request = 0;
        Ant::Asset::AssetId m_Asset;
        StreamStage m_Stage = StreamStage::Requested;
        std::uint64_t m_Microseconds = 0;
        std::uint64_t m_DurationMicroseconds = 0;
        std::uint64_t m_Thread = 0;
        StreamPriority m_Priority = StreamPriority::Normal;
        std::uint64_t m_Work = 0;
    };

    enum class StreamRequestState
    {
        Pending,
        Ready,
        Failed,
        Canceled
    };

    struct PackageStreamStats final
    {
        std::uint64_t m_PayloadReads = 0;
        std::uint64_t m_PayloadBytes = 0;
        std::uint64_t m_DecodeMicroseconds = 0;
        std::uint64_t m_SkinGIPreparedMeshes = 0;
        std::uint64_t m_SkinGIPrepareMicroseconds = 0;
        std::uint64_t m_TraceAlphaPreparedTextures = 0;
        std::uint64_t m_TraceAlphaPrepareBytes = 0;
        std::uint64_t m_TraceAlphaPrepareMicroseconds = 0;
        std::uint64_t m_ReadAndVerifyMicroseconds = 0;
        std::uint64_t m_BlockingWaitMicroseconds = 0;
        std::uint64_t m_Coalesced = 0;
        std::uint64_t m_Canceled = 0;
        // Ready decoded payloads with live leases. LeasedJobs also includes pending and failed jobs.
        std::uint64_t m_ResidentAssets = 0;
        std::uint64_t m_RetiringAssets = 0;
        std::uint64_t m_DroppedEvents = 0;
        std::uint64_t m_LeasedJobs = 0;
        std::uint64_t m_QueuedJobs = 0;
        // Includes work detached from the live job map by cancellation.
        std::uint64_t m_InFlightJobs = 0;
        std::uint64_t m_CanceledInFlightJobs = 0;
        std::uint64_t m_FailedJobs = 0;
        // Live request owners, including requests that have already published.
        std::uint64_t m_ActiveTickets = 0;
    };

    // Request/Release acquire independent leases on a dependency closure. The worker owns
    // file I/O and native decoding. Only the consumer thread publishes handles to its World.
    class PackageAssetStream final : public Ant::Asset::IAssetDecoder
    {
      public:
        PackageAssetStream(std::filesystem::path root, const RuntimeManifest& manifest,
                           const Ant::Asset::AssetRegistry& registry,
                           Ant::Asset::AssetImporter decoder, unsigned workerCount = 2,
                           std::optional<float> skinGICell = std::nullopt);
        ~PackageAssetStream() override;
        PackageAssetStream(const PackageAssetStream&) = delete;
        PackageAssetStream& operator=(const PackageAssetStream&) = delete;

        [[nodiscard]] StreamRequestId Request(Ant::Asset::AssetId root,
                                               StreamPriority priority = StreamPriority::Normal);
        [[nodiscard]] StreamRequestState State(StreamRequestId ticket, std::string& error) const;
        [[nodiscard]] StreamRequestState Wait(StreamRequestId ticket, std::string& error) const;
        [[nodiscard]] std::vector<Ant::Asset::AssetId> Assets(StreamRequestId ticket) const;
        // Available during a pending request. The returned payloads own their verified bytes.
        [[nodiscard]] std::vector<Ant::SharedPtr<const Ant::Asset::TextureAsset>> ReadyMaterialTextures(
            StreamRequestId ticket) const;
        [[nodiscard]] std::vector<Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> ReadyStaticMeshes(
            StreamRequestId ticket) const;
        // Leases are always released immediately. A region can hold a final CPU
        // reference through one scene sync so proxy removal never frees a large
        // decoded payload on the render thread.
        void Release(StreamRequestId ticket, bool throughSceneSync = false) noexcept;
        void AdvanceRegionFrame() noexcept;
        void Published(StreamRequestId ticket) noexcept;
        [[nodiscard]] std::vector<PackageStreamEvent> DrainEvents();
        [[nodiscard]] PackageStreamStats GetStats() const noexcept;
        [[nodiscard]] std::uint64_t ReadsFor(Ant::Asset::AssetId asset) const noexcept;

        [[nodiscard]] Ant::Asset::AssetImportResult Import(
            const Ant::Asset::AssetData& data,
            std::optional<std::span<const std::byte>> authoritativeContent =
                std::nullopt) const override;
        [[nodiscard]] bool HasImporter(Ant::Asset::AssetType type,
                                       const std::filesystem::path& sourceFile) const override;

      private:
        struct Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Game
