#pragma once

#include "SceneRenderer.h"

namespace Ant::Render
{
    class DiffuseGIGeometry;
    class DiffuseGIProbeData;
    class DiffuseGIPipeline;
    class DiffuseGIMovingUpload;
    class DiffuseGIRefitWorkers;
    class DiffuseGIWarmup;
    class DiffuseGIStaticCache;
    class DiffuseGIStaticUpload;

    class DiffuseGIViewWork;
    class DiffuseGIProbeWork;

    class DiffuseGIFrame final
    {
      public:
        // Join before any graph pass can consume this view's light constants.
        void FinishProbeSchedule(ForwardLightUniformData&, DiffuseGIStats&);
        [[nodiscard]] Ant::RHI::IRHIBuffer& GetProbeBuffer() const noexcept;
        [[nodiscard]] RenderGraphBufferHandle AddPass(RenderGraphBuilder&) const;
        void Commit() noexcept;

      private:
        friend class DiffuseGI;
        void AddMovingGeometryUploadPass(RenderGraphBuilder&, const std::array<RenderGraphBufferHandle, 4>& moving) const;
        void CommitMovingGeometry() noexcept;
        Ant::SharedPtr<DiffuseGIProbeData> m_Data;
        Ant::SharedPtr<DiffuseGIMovingUpload> m_MovingUpdate;
        Ant::SharedPtr<DiffuseGIStaticUpload> m_StaticUpdate;
        Ant::SharedPtr<DiffuseGIProbeWork> m_ProbeWork;
    };

    class DiffuseGI final
    {
      public:
        void EnablePreviewCache(Ant::SharedPtr<DiffuseGIPreviewCache>& cache, bool level=false);
        void BeginWarmup();
        void PrepareSkinnedMeshes(std::uint64_t ticket, const Asset::ScenePipelineInputs& inputs,
            const Asset::IRenderAssetResolver& assets, float cell, bool virtualTextures);

        // The work borrows the scene only until this view has joined its CPU refit.
        [[nodiscard]] Ant::SharedPtr<DiffuseGIViewWork> BeginView(const RenderScene&, Ant::Math::Vector3 renderOrigin,
            float skinCell, std::uint32_t skinInterval);
        [[nodiscard]] Ant::SharedPtr<DiffuseGIFrame> Prepare(
            Ant::RHI::IRHIDevice&, DiffuseGIViewWork&, float spacing, std::uint32_t probeBudget, bool secondBounce,
            std::span<const LocalLight>, const Ant::Asset::TextureAsset* environment,
            const DaylightSettings*, ForwardLightUniformData&, DiffuseGIStats&);

      private:
        std::array<Ant::SharedPtr<DiffuseGIGeometry>, 2> m_Geometry;
        Ant::SharedPtr<DiffuseGIProbeData> m_Data;
        Ant::SharedPtr<DiffuseGIPipeline> m_Pipeline;
        Ant::Math::Vector3 m_TraceOrigin;
        std::uint64_t m_ProbeFrame = 0;
        std::uint64_t m_MovingFrame = 0;
        bool m_bUnpublishedRefit = false;
        Ant::SharedPtr<DiffuseGIMovingUpload> m_PendingMovingUpdate;
        Ant::SharedPtr<DiffuseGIRefitWorkers> m_RefitWorkers;
        Ant::SharedPtr<DiffuseGIWarmup> m_Warmup;
        Ant::SharedPtr<DiffuseGIStaticCache> m_StaticCache;
        Ant::SharedPtr<DiffuseGIPreviewCache> m_PreviewCache;
    };
}
