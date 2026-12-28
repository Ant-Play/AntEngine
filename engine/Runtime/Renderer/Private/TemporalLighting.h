#pragma once
#include <array>

#include "SceneRenderer.h"
#include "ViewUniformData.h"
#include "RenderGraphPass.h"
#include <chrono>

namespace Ant::Render
{
    struct RadianceState;
    struct MotionHistory;
    struct MotionPipelines;
    struct TemporalConstants
    {
        float m_ClipToPrevious[16]{};
        float m_DepthTransform[4]{};
        float m_PixelStepAndJitter[4]{};
        float m_Controls[4]{};
    };
    static_assert(sizeof(TemporalConstants) == 112);

    struct CameraConstants
    {
        float m_Meter[4]{}, m_Lens[4]{}, m_Gate[4]{};
    };
    static_assert(sizeof(CameraConstants) == 48);

    struct RadianceFrame
    {
        Ant::SharedPtr<RadianceState> m_State;
        Ant::SharedPtr<MotionHistory> m_Objects;
        Ant::SharedPtr<const MotionHistory> m_PreviousObjects;
        Ant::SharedPtr<const MotionPipelines> m_MotionPipelines;
        TemporalConstants m_Data;
        CameraConstants m_Camera;
        bool m_bCamera = false;
        std::chrono::steady_clock::time_point m_SampleTime;
        double m_WorldSeconds = 0;
        Ant::Math::Matrix4x4 m_ViewProjection, m_Previous, m_Projection;
        Ant::Math::Vector3 m_Origin, m_Sun;
        float m_Intensity = 0, m_Exposure = 0, m_Indirect = -1;
        std::array<float, 4> m_Environment{};
        std::uint64_t m_Frame = 0;
        std::uint32_t m_Write = 0, m_Age = 0;
        bool m_bTemporal = false, m_bReflect = false, m_bValid = false;
        Ant::RHI::IRHITexture* Previous() const noexcept;
        void Commit() noexcept;
        static RenderGraphTextureHandle SnapshotOpaque(RenderGraphBuilder& graph, const Ant::SharedPtr<RadianceFrame>&,
            RenderGraphTextureHandle hdr, RenderGraphTextureHandle depth);
        static RenderGraphTextureHandle Resolve(RenderGraphBuilder& graph, const Ant::SharedPtr<RadianceFrame>&,
            RenderGraphTextureHandle hdr, RenderGraphTextureHandle depth, RenderGraphTextureHandle history,
            RenderGraphTextureHandle motion);
    };

    struct RadianceCache
    {
        Ant::SharedPtr<RadianceState> m_State;
        Ant::SharedPtr<RadianceFrame> Prepare(Ant::RHI::IRHIDevice&, const RenderCamera&, const ForwardLightUniformData&,
            const SceneBasePassGraphDesc&, bool temporal, bool reflections, float exposure, const SceneLightingOptions& settings);
    };
}
