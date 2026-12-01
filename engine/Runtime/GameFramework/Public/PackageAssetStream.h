#pragma once

#include "AssetImporter.h"
#include "RuntimePackage.h"
#include "Templates/UniquePtr.h"

#include <cstdint>

namespace Ant::Game
{
    using StreamRequestId = std::uint64_t;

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
        std::uint64_t m_ReadAndVerifyMicroseconds = 0;
        std::uint64_t m_BlockingWaitMicroseconds = 0;
        std::uint64_t m_Coalesced = 0;
        std::uint64_t m_Canceled = 0;
        std::uint64_t m_ResidentAssets = 0;
    };

    // Request/Release acquire independent leases on a dependency closure. The worker owns
    // file I/O and native decoding. Only the consumer thread publishes handles to its World.
    class PackageAssetStream final : public Ant::Asset::IAssetDecoder
    {
      public:
        PackageAssetStream(std::filesystem::path root, const RuntimeManifest& manifest,
                           const Ant::Asset::AssetRegistry& registry,
                           Ant::Asset::AssetImporter decoder);
        ~PackageAssetStream() override;
        PackageAssetStream(const PackageAssetStream&) = delete;
        PackageAssetStream& operator=(const PackageAssetStream&) = delete;

        [[nodiscard]] StreamRequestId Request(Ant::Asset::AssetId root);
        [[nodiscard]] StreamRequestState State(StreamRequestId ticket, std::string& error) const;
        [[nodiscard]] StreamRequestState Wait(StreamRequestId ticket, std::string& error) const;
        [[nodiscard]] std::vector<Ant::Asset::AssetId> Assets(StreamRequestId ticket) const;
        void Release(StreamRequestId ticket) noexcept;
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
