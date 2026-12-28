#pragma once

#include "VirtualAsset.h"

#include <array>
#include <cstdint>

namespace Ant::Render
{
    struct VirtualRenderingOptions final
    {
        bool m_bEnableVirtualTexture = true;
        bool m_bEnableVirtualGeometry = true;
        // VT has distinct linear and sRGB pools, allocated on first use.
        std::uint32_t m_TexturePoolPages = 64;
        std::uint32_t m_GeometryPoolPages = 256;
        std::uint64_t m_UploadBytesPerFrame = 512 * 1024;
        float m_GeometryPixelError = 2;
        bool m_bResolveTexturePages = true;
        bool m_bCoalesceTextureFeedback = true;
        // Combined in-flight reads and ready pages, independent of the upload byte cap.
        std::uint32_t m_PendingPageLimit = 96;
        // Only the opaque static cut with a matching current-frame prepass is eligible.
        bool m_bGeometryOcclusion = true;
        // Filter virtual pages along the texture-space footprint rather than a screen axis.
        bool m_bPrincipalTextureAxis = false;

        friend bool operator==(const VirtualRenderingOptions&, const VirtualRenderingOptions&) = default;
    };

    struct VirtualPagePoolStats final
    {
        std::uint64_t m_PendingReads = 0;
        std::uint64_t m_ReadyPages = 0;
        std::uint64_t m_ResidentPages = 0;
        std::uint64_t m_ReadRequests = 0;
        std::uint64_t m_ReclaimedReadyPages = 0;
        std::uint64_t m_UploadedBytes = 0;
    };

    struct VirtualRenderingStats final
    {
        // Physical pools in order: linear textures, sRGB textures, geometry.
        std::array<VirtualPagePoolStats, 3> m_PagePools{};
        std::uint64_t m_TextureResidentPages = 0;
        std::uint64_t m_TexturePeakResidentBytes = 0;
        std::uint64_t m_TexturePoolBytes = 0;
        std::uint64_t m_TextureAncestorTableBytes = 0;
        std::uint32_t m_TextureTablesCreated = 0;
        std::uint32_t m_TextureTablesPrimed = 0;
        std::uint32_t m_TextureTableWarmHits = 0;
        std::uint32_t m_GeometryTablesCreated = 0;
        // Cumulative across views. Priming occurs before the feedback job.
        std::uint64_t m_GeometryTablesPrimed = 0;
        std::uint64_t m_GeometryTableWarmHits = 0;
        std::uint64_t m_GeometryPrimeUploadBytes = 0;
        std::uint64_t m_TextureFeedbackPages = 0;
        std::uint64_t m_TextureMissingPages = 0;
        std::array<std::uint64_t, 16> m_TextureFeedbackPagesByMip{}, m_TextureMissingPagesByMip{};
        std::uint64_t m_ShadowTextureFeedbackPages = 0;
        std::uint64_t m_ShadowTextureResidentFeedbackPages = 0;
        std::uint64_t m_TextureEvictions = 0;
        std::uint64_t m_TextureUploadedBytes = 0;
        std::uint64_t m_GeometryResidentPages = 0;
        std::uint64_t m_GeometryPeakResidentBytes = 0;
        std::uint64_t m_GeometryPoolBytes = 0;
        std::uint64_t m_GeometryGroupIndexBytes = 0;
        std::uint64_t m_GeometryInputClusters = 0;
        std::uint64_t m_GeometryCandidateClusters = 0;
        std::uint64_t m_GeometrySelectedGroups = 0;
        std::uint64_t m_GeometryGroupTriangles = 0;
        std::uint64_t m_GeometryGroupCoveredClusters = 0;
        std::array<std::uint64_t, Asset::VirtualGeometryGroupLevels> m_GeometryGroupLodTriangles{};
        std::uint64_t m_GeometryFeedbackBytes = 0;
        std::uint64_t m_GeometryWantedPages = 0;
        std::uint64_t m_GeometryAdmittedPages = 0;
        std::uint64_t m_GeometrySelectedClusters = 0;
        std::uint64_t m_GeometryFallbackClusters = 0;
        std::uint64_t m_GeometryHiddenClusters = 0;
        std::uint64_t m_GeometryHiddenTriangles = 0;
        // Selected cluster error bound in pixels, bucket ends at .25, .5, 1, 2, 4, 8, 16 and infinity.
        std::array<std::uint64_t, 8> m_GeometryErrorHistogram{};
        std::uint64_t m_GeometrySelectedTriangles = 0;
        std::array<std::uint64_t, 4> m_GeometryWantedLodTriangles{};
        std::array<std::uint64_t, 4> m_GeometrySelectedLodTriangles{};
        std::uint64_t m_ShadowGeometryInputClusters = 0;
        std::uint64_t m_ShadowGeometryCandidateClusters = 0;
        std::uint64_t m_ShadowGeometrySelectedGroups = 0;
        std::uint64_t m_ShadowGeometryGroupTriangles = 0;
        std::uint64_t m_ShadowGeometryGroupCoveredClusters = 0;
        std::array<std::uint64_t, Asset::VirtualGeometryGroupLevels> m_ShadowGeometryGroupLodTriangles{};
        std::uint64_t m_ShadowGeometrySelectedClusters = 0;
        std::uint64_t m_ShadowGeometryDetailedClusters = 0;
        std::uint64_t m_ShadowGeometryFallbackClusters = 0;
        std::uint64_t m_ShadowGeometrySelectedTriangles = 0;
        std::array<std::uint64_t, 4> m_ShadowGeometrySelectedLodTriangles{};
        std::uint64_t m_GeometryEvictions = 0;
        std::uint64_t m_GeometryUploadedBytes = 0;
        std::uint64_t m_StreamReadBytes = 0;
        std::uint64_t m_StreamFailedPages = 0;
        std::uint64_t m_CurrentView = 0;
        std::uint64_t m_FeedbackFrame = 0;
        std::uint32_t m_FeedbackBlocks = 0;
        std::uint32_t m_FeedbackTextures = 0;
        std::uint64_t m_FeedbackHostBytes = 0;
        double m_FeedbackReadMilliseconds = 0;
        double m_FeedbackProcessMilliseconds = 0;
        std::uint64_t m_FeedbackSkippedViews = 0;
        std::uint64_t m_DeferredTransfers = 0;
    };
}
