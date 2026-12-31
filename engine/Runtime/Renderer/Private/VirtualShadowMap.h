#pragma once

#include "SceneRenderer.h"

#include <span>
#include <vector>

namespace Ant::Render
{
    [[nodiscard]] bool UseShadowCoverageKeys() noexcept;

    inline constexpr double VirtualShadowNearViewDistance = 40.0;

    struct VirtualShadowReceiver
    {
        Ant::Math::Vector3 m_Min;
        Ant::Math::Vector3 m_Max;
        double m_ClosestViewDepth = 0;
    };
    class VirtualShadowAtlas;
    class VirtualShadowPlan;

    struct VirtualShadowTile
    {
        Ant::RHI::ViewportDesc m_Viewport;
        Ant::Math::Matrix4x4 m_RenderToClip;
        std::vector<RenderPrimitiveId> m_Casters;
        bool m_bMovingLayer = false;
        bool m_bStaticFill = false, m_bRestoreStatic = false;
    };

    class VirtualShadowFrame final
    {
      public:
        [[nodiscard]] Ant::RHI::IRHITexture& GetAtlas() const noexcept;
        [[nodiscard]] Ant::RHI::IRHIBuffer& GetPageTable() const noexcept;
        [[nodiscard]] std::span<const std::uint32_t> GetPageTableUpdate() const noexcept;
        [[nodiscard]] Ant::Math::Vector2 FitCoarseExtent(Ant::Math::Vector2 requested) noexcept;
        [[nodiscard]] Ant::Math::Vector2 GetWorldDepthRange() const noexcept;
        [[nodiscard]] double GetBiasReferenceDepth() const noexcept;
        void Commit() noexcept;

        std::vector<VirtualShadowTile> m_Tiles;
        bool m_bClearAtlas = false;

      private:
        friend class VirtualShadowMap;
        Ant::SharedPtr<VirtualShadowPlan> m_Plan;
    };

    // Local lights keep six independent perspective depth faces. A face is
    // published only with the command list that actually filled it.
    struct LocalShadowState;
    struct LocalShadowFrame
    {
        Ant::SharedPtr<LocalShadowState> m_State;
        std::vector<VirtualShadowTile> m_Tiles;
        static constexpr std::size_t LightCapacity = 128;
        static constexpr std::size_t AtlasCapacity = 64;
        std::array<std::uint64_t, 12 * AtlasCapacity> m_Signatures{};
        std::array<std::uint64_t, AtlasCapacity> m_Sources{};
        std::array<std::uint64_t, 6 * AtlasCapacity> m_StaticSignatures{};
        bool m_bStaticFill = false, m_bRestoreStatic = false;
        Ant::RHI::IRHITexture& GetStationaryAtlas() const noexcept;
        const Ant::RHI::IRHIPipeline& GetRestorePipeline() const noexcept;
        std::array<std::uint8_t, LightCapacity> m_Slots{}; // one-based physical slot, 0 means unshadowed
        std::array<std::uint8_t, LightCapacity> m_MovingFaces{};
        bool m_bWind = false;
        bool m_bClear = false;
        Ant::RHI::IRHITexture& GetAtlas() const noexcept;
        void Commit() noexcept;
    };

    class LocalShadowCache final
    {
      public:
        Ant::SharedPtr<LocalShadowFrame> Prepare(Ant::RHI::IRHIDevice&, const RenderScene&,
            std::span<const LocalLight>, Ant::Math::Vector3 origin, const Ant::Math::Matrix4x4& renderToClip,
            std::uint32_t size, SceneRenderStats&, float windTravel = 0, double time = 0);
      private:
        Ant::SharedPtr<LocalShadowState> m_State;
    };

    class VirtualShadowMap final
    {
      public:
        [[nodiscard]] Ant::SharedPtr<VirtualShadowFrame> Prepare(
            Ant::RHI::IRHIDevice&, const RenderScene&, const Ant::Math::Matrix4x4& lightView,
            Ant::Math::Vector3 renderOrigin, Ant::Math::Vector3 receiverMin,
            Ant::Math::Vector3 receiverMax, std::span<const VirtualShadowReceiver> nearReceivers,
            Ant::Math::Vector3 viewForward, bool hasDistantReceivers,
            std::uint32_t resolution, std::uint32_t requestedCapacity,
            const VirtualSceneFrame* virtualResources, std::uint32_t shadowUpdatesAvailable,
            std::uint64_t frameNumber, bool smoothTransitions, ForwardLightUniformData&,
            VirtualShadowStats&, float windTravel = 0, double worldTimeSeconds = 0);

      private:
        Ant::SharedPtr<VirtualShadowAtlas> m_Atlas;
    };
}
