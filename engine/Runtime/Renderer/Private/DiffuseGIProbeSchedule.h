#pragma once

#include "MeshShaderLayout.h"
#include "SceneRenderer.h"

#include <span>

namespace Ant::Render
{
    // Extra payload metadata, not part of the primary scheduling decision.
    inline constexpr std::uint32_t GIProbeBlendSecondary = 1u << 29;

    struct GIProbeGrid
    {
        Ant::Math::Vector3 m_Origin;
        std::array<std::uint32_t, 3> m_Size{};
        double m_Spacing = 0;
        std::array<std::uint32_t, 3> m_PhysicalOffset{};

        [[nodiscard]] std::uint32_t Count() const noexcept;
        [[nodiscard]] bool CanReuseStorage(const GIProbeGrid& previous) const noexcept;
    };

    struct GIProbeSource
    {
        RenderPrimitiveId m_Id;
        Ant::Math::Box m_Bounds;
        std::uint64_t m_Signature = 0;
        std::uint64_t m_SurfaceSignature = 0;
        std::uint64_t m_TransformRevision = 0;
        Ant::Math::Vector3 m_InstanceOrigin;
        double m_PoseMotion = 0;
        bool m_bSkinned = false;
        bool m_bPending = false;
        bool m_bMoving = false;
    };

    struct GIProbeRecord
    {
        std::uint64_t m_PendingSince = 0;
        std::uint64_t m_SecondaryPendingSince = 0;
        std::uint8_t m_RadianceAge = 0;
        std::uint8_t m_SkyVisibilityAge = 0; // Zero means the slot has no valid sky visibility.
        std::uint8_t m_ValueBlendAge = 0;
        std::uint8_t m_SecondaryAge = 0;
        bool m_bHasHistory = false;
        bool m_bLocallyInvalidated = false;
    };

    struct GIProbeLocalLight
    {
        std::array<double, 3> m_WorldPosition;
        PackedLocalLight m_Radiance;
        std::uint32_t m_ContributionSlot = ~0u;

        [[nodiscard]] PackedLocalLight PackForTrace(Ant::Math::Vector3 traceOrigin) const noexcept;
    };

    struct GIProbeHistory
    {
        GIProbeGrid m_Grid;
        std::vector<GIProbeRecord> m_Slots;
        std::vector<GIProbeSource> m_Sources;
        std::uint64_t m_DirectionalLightStamp = 0;
        std::uint64_t m_SecondarySkyStamp = 0;
        std::vector<GIProbeLocalLight> m_LocalLights;
        double m_TraceDistance = 0;
        bool m_bSecondBounce = false;
    };

    struct GIProbeSchedule
    {
        struct HistoryCopy
        {
            std::uint32_t m_Source, m_Destination, m_Count;
        };
        GIProbeHistory m_History;
        std::vector<HistoryCopy> m_HistoryCopies;
        std::vector<std::uint32_t> m_Updates;
        std::vector<std::uint32_t> m_PixelStatus;
        std::vector<std::uint32_t> m_LocalInvalidations;
        std::array<std::uint32_t, DiffuseGILocalGroups> m_RemovedLights{};
    };

    [[nodiscard]] GIProbeSchedule ScheduleGIProbes(const GIProbeHistory* previous, GIProbeGrid grid,
        std::vector<GIProbeSource> sources, std::uint64_t directionalLightStamp, Ant::Math::Vector3 sunDirection,
        Ant::Math::Vector3 focus, std::uint64_t frame, std::uint32_t budget, DiffuseGIStats& stats,
        bool exposeSkyVisibility = false, std::span<const LocalLight> localLights = {}, double traceDistance = 0,
        bool secondBounce = false, std::uint64_t secondarySkyStamp = 0, bool secondarySkyEnabled = false);
}
