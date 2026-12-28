#include "SceneDrawSubmission.h"
#include "ShaderArtifact.h"
#include "TemporalLighting.h"
#include <stdexcept>
#include <algorithm>

namespace Ant::Render
{
    using namespace Ant::RHI;

    ScreenOcclusionPipeline::ScreenOcclusionPipeline(IRHIDevice& device)
    {
        const auto code = LoadBuiltinShaderBytecode(BuiltinShader::ScreenOcclusionCompute);
        m_Pipeline = device.CreateComputePipeline({{std::as_bytes(std::span(code))}, "ScreenOcclusion.Horizons"});
        const auto bounce = LoadBuiltinShaderBytecode(BuiltinShader::ScreenRadianceCompute);
        m_RadiancePipeline = device.CreateComputePipeline({{std::as_bytes(std::span(bounce))}, "ScreenOcclusion.Radiance"});
        if (!m_Pipeline || !m_RadiancePipeline)
            throw std::runtime_error("could not create screen occlusion pipeline");
    }

    void SceneDrawSubmission::SetScreenOcclusion(Ant::SharedPtr<const ScreenOcclusionPipeline> pipeline,
        float radius, float strength, float contactLength, float bounce)
    {
        m_ScreenOcclusion = std::move(pipeline);
        m_ObscuranceRadius = radius;
        m_ObscuranceStrength = strength;
        m_ContactLength = contactLength;
        m_ScreenDiffuseStrength = bounce;
    }

    RenderGraphBufferHandle SceneDrawSubmission::AddScreenOcclusion(RenderGraphBuilder& graph,
        const ViewportDesc& viewport, RenderGraphTextureHandle cameraDepth, RenderGraphTextureHandle history,
        const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        const auto width = static_cast<std::uint32_t>(viewport.m_Width);
        const auto height = static_cast<std::uint32_t>(viewport.m_Height);
        const auto halfWidth = (width + 1) / 2, halfHeight = (height + 1) / 2;
        RenderGraphRasterPassDesc depth;
        depth.m_Name = "ScreenOcclusion.CameraDepth";
        depth.m_DepthTarget = cameraDepth;
        depth.m_DepthAttachment.m_bEnabled = true;
        depth.m_DepthAttachment.m_bCameraDepth = true;
        depth.m_DepthAttachment.m_Format = Format::D32Float;
        depth.m_Viewport = viewport;
        DeclareInputs(graph, depth, PacketPass::CameraDepth);
        graph.AddRasterPass(std::move(depth), [owner](RenderGraphRasterEncoder& encoder) { owner->DrawCameraDepth(encoder); });

        struct Constants
        {
            float projection[16], inverseProjection[16];
            float controls[4];
            float sunDirection[4];
            float toPrevious[16];
            float jitter[4];
        } data{};
        static_assert(offsetof(Constants, toPrevious) == 160 && sizeof(data) == 240);
        // Both variants share the depth and horizon samples. The first frame
        // after a cut uses the original visibility-only layout.
        const bool bounce = m_ScreenDiffuseStrength > 0 && m_Radiance && history.IsValid();
        if (bounce)
        {
            const auto& temporal = m_Radiance->m_Data;
            std::copy_n(temporal.m_ClipToPrevious, 16, data.toPrevious);
            data.jitter[0] = temporal.m_PixelStepAndJitter[2];
            data.jitter[1] = temporal.m_PixelStepAndJitter[3];
            data.controls[3] = m_ScreenDiffuseStrength;
            m_Stats.m_ScreenDiffuseStrength = m_ScreenDiffuseStrength;
        }
        const auto inverse = m_View.m_ProjectionMatrix.Inverse();
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
            {
                data.projection[row * 4 + col] = static_cast<float>(m_View.m_ProjectionMatrix.At(row, col));
                data.inverseProjection[row * 4 + col] = static_cast<float>(inverse.At(row, col));
            }
        data.controls[0] = m_ObscuranceRadius;
        data.controls[1] = m_ObscuranceStrength;
        data.controls[2] = m_ContactLength;
        const auto sun = m_View.m_ViewMatrix.TransformVector(m_Light.m_Direction).Normalized();
        data.sunDirection[0] = static_cast<float>(sun.X());
        data.sunDirection[1] = static_cast<float>(sun.Y());
        data.sunDirection[2] = static_cast<float>(sun.Z());
        const auto buffer = graph.CreateBuffer({16ull + (bounce ? 12ull : 8ull) * halfWidth * halfHeight,
            BufferUsage::Storage, "ScreenOcclusion.Visibility"});
        RenderGraphComputePassDesc pass{.m_Name = bounce ? "ScreenOcclusion.Radiance" : "ScreenOcclusion.Horizons",
            .m_TextureUses = {{cameraDepth, ResourceAccess::ShaderResource}},
            .m_BufferUses = {{buffer, ResourceAccess::UnorderedAccess}}};
        if (bounce) pass.m_TextureUses.push_back({history,ResourceAccess::ShaderResource});
        graph.AddComputePass(std::move(pass),
            [pipeline = m_ScreenOcclusion, cameraDepth, history, bounce, buffer, data, halfWidth, halfHeight](RenderGraphComputeEncoder& encoder) {
                const auto bytes = std::as_bytes(std::span(&data,1)).first(bounce ? sizeof(Constants) : offsetof(Constants,toPrevious));
                const std::array bindings{
                    RenderGraphShaderBinding{.m_Name = "ScreenOcclusionView", .m_Constants = bytes},
                    RenderGraphShaderBinding{.m_Name = "CameraDepth", .m_Texture = cameraDepth},
                    RenderGraphShaderBinding{.m_Name = "OcclusionOutput", .m_Buffer = buffer},
                    RenderGraphShaderBinding{.m_Name = "BounceRadiance", .m_Texture = history}};
                auto& shader = bounce ? pipeline->m_RadiancePipeline : pipeline->m_Pipeline;
                encoder.DispatchProgrammable(*shader, std::span(bindings).first(bounce ? 4u : 3u),
                    (halfWidth + 7) / 8, (halfHeight + 7) / 8, 1);
            });
        m_Stats.m_ScreenOcclusionWidth = halfWidth;
        m_Stats.m_ScreenOcclusionHeight = halfHeight;
        m_Stats.m_ScreenAORadius = m_ObscuranceRadius;
        m_Stats.m_SunContactLength = m_ContactLength;
        return buffer;
    }
}
