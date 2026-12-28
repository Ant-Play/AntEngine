#include "MotionVectors.h"
#include "MeshShaderLayout.h"
#include "SceneDrawSubmission.h"
#include "ShaderArtifact.h"
#include "TemporalLighting.h"

#include <algorithm>
#include <array>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace Ant::Render
{
    using namespace Ant::RHI;
    using namespace Ant::Math;

    namespace
    {
        struct alignas(16) MotionTransform
        {
            float m_Model[16], m_OldModel[16], m_VP[16], m_OldVP[16];
            float m_Wind[4]{}, m_OldWind[4]{}, m_Control[4]{};
        };
        static_assert(sizeof(MotionTransform) == 304);
        static_assert(sizeof(MeshSkinPalette::m_Matrices) == 4096);

        void CopyTransform(const Matrix4x4& matrix, float (&out)[16])
        {
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 4; ++col)
                    out[row*4+col] = static_cast<float>(matrix.At(row,col));
        }

        struct MotionDraw
        {
            RenderGraphProgrammableDraw m_Desc;
            MotionTransform m_Transform;
            const MeshSkinPalette* m_Current = nullptr;
            const MeshSkinPalette* m_Previous = nullptr;
        };
    }

    MotionPipelines::MotionPipelines(IRHIDevice& device)
    {
        const auto pixel = LoadBuiltinShaderBytecode(BuiltinShader::ObjectMotionPixel);
        const auto make = [&](BuiltinShader shader, std::span<const VertexElement> layout, const char* name) {
            const auto vertex = LoadBuiltinShaderBytecode(shader);
            auto pipeline = device.CreateGraphicsPipeline({
                .m_VertexShader = {std::as_bytes(std::span(vertex))},
                .m_PixelShader = {std::as_bytes(std::span(pixel))},
                .m_ColorFormat = Format::R16G16B16A16Float, .m_bDepthWrite = false,
                .m_CullMode = CullMode::None, .m_VertexElements = layout, .m_DebugName = name});
            if (!pipeline) throw std::runtime_error("could not create motion vector graphics pipeline");
            return pipeline;
        };
        constexpr auto joints = static_cast<std::uint32_t>(offsetof(PackedSkinnedMeshVertex, m_Joints));
        const std::array rigid{
            VertexElement{"POSITION", 0, VertexElementFormat::Float3, 0},
            VertexElement{"TEXCOORD", 0, VertexElementFormat::Float2, offsetof(PackedStaticMeshVertex, m_UV)}};
        const std::array skinned{
            VertexElement{"POSITION", 0, VertexElementFormat::Float3, 0},
            VertexElement{"BLENDINDICES", 0, VertexElementFormat::Uint, joints},
            VertexElement{"BLENDINDICES", 1, VertexElementFormat::Uint, joints + 4},
            VertexElement{"BLENDWEIGHT", 0, VertexElementFormat::Float4, offsetof(PackedSkinnedMeshVertex, m_Weights)}};
        m_Rigid = make(BuiltinShader::ObjectMotionVertex, rigid, "Motion.Rigid");
        m_Skinned = make(BuiltinShader::SkinnedMotionVertex, skinned, "Motion.Skinned");
    }

    RenderGraphTextureHandle SceneDrawSubmission::AddMotionVectors(RenderGraphBuilder& graph,
        RenderGraphTextureHandle depth, RenderGraphTextureHandle requested, const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        if (!m_Radiance || !m_Radiance->m_Objects) return {};
        auto& now = *m_Radiance->m_Objects;
        const auto* previous = m_Radiance->m_PreviousObjects.Get();
        now.m_Origin = m_Radiance->m_Origin;
        now.m_Projection = m_Radiance->m_ViewProjection;
        now.m_Wind = {m_View.m_WindPhase, m_View.m_FlutterPhase, m_View.m_WindTravel};
        now.m_Objects.reserve(m_Stats.m_VisiblePrimitiveCount);

        RenderGraphRasterPassDesc pass{.m_Name = "Temporal.ObjectMotion"};
        pass.m_ReadTextures.push_back(depth);
        std::vector<MotionDraw> draws;
        std::unordered_map<IRHIBuffer*, RenderGraphBufferHandle> imported;
        const auto buffer = [&](IRHIBuffer* resource, ResourceAccess usage) {
            const auto [it, fresh] = imported.try_emplace(resource);
            if (fresh)
            {
                it->second = graph.ImportBuffer({.m_Buffer = resource,
                    .m_UploadDependency = resource->GetUploadDependency()});
                pass.m_BufferUses.push_back({it->second, usage});
            }
            return it->second;
        };
        const auto submit = [&](const BasePacket& packet, bool glass)
        {
            const auto& primitive = packet.m_Primitive;
            const std::uint64_t id = (std::uint64_t{primitive.m_PrimitiveGeneration} << 32) | primitive.m_PrimitiveIndex;
            const auto [slot, fresh] = now.m_Objects.try_emplace(id);
            if (fresh)
                slot->second = {packet.m_Mesh, primitive.m_LocalToWorld, packet.m_SkinPalette};
            if (!previous) return;
            const auto match = previous->m_Objects.find(id);
            const bool continuous = match != previous->m_Objects.end() &&
                match->second.m_Mesh.Lock() == packet.m_Mesh &&
                bool(match->second.m_Palette) == bool(packet.m_SkinPalette);
            const auto& old = continuous ? match->second : slot->second;
            const auto& current = slot->second;
            const auto& material = packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{};
            const bool wind = !packet.m_SkinPalette && material.m_AlphaCutoff >= 0 && material.m_DiffuseWrap > 0 &&
                (now.m_Wind[2] > 0 || previous->m_Wind[2] > 0);
            // Rigid objects at rest use the full-screen camera reprojection.
            // Rebase both endpoints before comparing to avoid marking the entire
            // visible town as moving each time the camera takes a step.
            const bool moved = continuous && !(old.m_LocalToRender *
                Matrix4x4::Translation(previous->m_Origin - now.m_Origin)).IsNearlyEqual(current.m_LocalToRender,1e-7);
            if (continuous && !moved && !wind && !packet.m_SkinPalette) return;
            m_Stats.m_MotionWind += wind;
            m_Stats.m_MotionSkinned += bool(packet.m_SkinPalette);
            m_Stats.m_MotionRigid += moved && !packet.m_SkinPalette;
            m_Stats.m_MotionDiscontinuities += !continuous;
            m_Stats.m_MotionReactive += glass;

            MotionTransform uniform{};
            CopyTransform(current.m_LocalToRender, uniform.m_Model);
            CopyTransform(old.m_LocalToRender, uniform.m_OldModel);
            CopyTransform(m_View.m_ViewProjectionMatrix, uniform.m_VP);
            CopyTransform(previous->m_Projection, uniform.m_OldVP);
            if (wind)
            {
                std::ranges::copy(now.m_Wind, uniform.m_Wind);
                std::ranges::copy(previous->m_Wind, uniform.m_OldWind);
            }
            uniform.m_Control[0] = m_View.m_TemporalJitterX;
            uniform.m_Control[1] = m_View.m_TemporalJitterY;
            uniform.m_Control[2] = continuous ? 1.0f : -1.0f;
            uniform.m_Control[3] = glass ? 1.0f : 0.0f;
            const auto surface = GetSurfaceMesh(packet);
            std::array<GeometrySubmission, 3> batch;
            std::uint32_t count = 1;
            if (m_VirtualRendering && packet.m_VirtualDraw.UsesGeometry())
                count = m_VirtualRendering->GatherGeometry(packet.m_VirtualDraw, surface, batch);
            else
                batch[0].m_Mesh = surface.ToDrawMeshDesc();
            for (std::uint32_t i = 0; i < count; ++i)
            {
                const auto& spec = batch[i];
                const auto& mesh = spec.m_Mesh;
                auto& draw = draws.emplace_back();
                draw.m_Current = current.m_Palette.Get();
                draw.m_Previous = old.m_Palette.Get();
                draw.m_Transform = uniform;
                auto& desc = draw.m_Desc;
                const auto& pipelines = *m_Radiance->m_MotionPipelines;
                desc.m_Pipeline = packet.m_SkinPalette ? pipelines.m_Skinned.Get() : pipelines.m_Rigid.Get();
                desc.m_VertexBuffer = buffer(mesh.m_VertexBuffer, ResourceAccess::VertexOrIndexBuffer);
                desc.m_IndexBuffer = buffer(mesh.m_IndexBuffer, ResourceAccess::VertexOrIndexBuffer);
                desc.m_VertexStrideInBytes = mesh.m_VertexStrideInBytes;
                desc.m_VertexCount = mesh.m_VertexCount;
                desc.m_StartIndex = mesh.m_StartIndex;
                desc.m_IndexCount = mesh.m_IndexCount;
                desc.m_BaseVertex = mesh.m_BaseVertex;
                if (spec.m_Arguments)
                {
                    desc.m_IndirectArguments = buffer(spec.m_Arguments, ResourceAccess::IndirectArgument);
                    desc.m_IndirectOffset = spec.m_Offset;
                    desc.m_MaxIndirectCount = spec.m_Count;
                }
            }
        };
        for (const auto& packet : m_Visible) submit(packet, false);
        for (const auto& packet : m_Transparent) submit(packet, true);
        if (draws.empty() && !requested.IsValid()) return {};
        const auto width = static_cast<std::uint32_t>(m_View.m_ViewportWidth);
        const auto height = static_cast<std::uint32_t>(m_View.m_ViewportHeight);
        const auto motion = requested.IsValid() ? requested : graph.CreateTexture({.m_Width = width, .m_Height = height,
            .m_Format = Format::R16G16B16A16Float,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
            .m_DebugName = "Temporal.ObjectMotion"});
        m_Stats.m_MotionBytes = std::uint64_t{width} * height * 8;
        m_Stats.m_MotionDraws = static_cast<std::uint32_t>(draws.size());
        pass.m_ColorTarget = motion;
        pass.m_ColorClear = ClearColor(0,0,0,0);
        pass.m_Viewport = ViewportDesc(float(width), float(height));
        graph.AddRasterPass(std::move(pass), [owner, depth, draws = std::move(draws)](RenderGraphRasterEncoder& encoder) {
            // Owner holds the two pose snapshots, including their palette arrays.
            (void)owner;
            for (const auto& draw : draws)
            {
                std::array<RenderGraphShaderBinding, 4> bindings{
                    RenderGraphShaderBinding{.m_Name = "MotionTransform",
                        .m_Constants = std::as_bytes(std::span(&draw.m_Transform,1))},
                    RenderGraphShaderBinding{.m_Name = "MotionDepth", .m_Texture = depth}};
                if (draw.m_Current)
                {
                    bindings[2] = {.m_Name = "PoseNow",
                        .m_Constants = std::as_bytes(std::span(draw.m_Current->m_Matrices))};
                    bindings[3] = {.m_Name = "PoseBefore",
                        .m_Constants = std::as_bytes(std::span(draw.m_Previous->m_Matrices))};
                }
                auto desc = draw.m_Desc;
                desc.m_Bindings = std::span(bindings).first(draw.m_Current ? 4 : 2);
                encoder.DrawProgrammable(desc);
            }
        });
        return motion;
    }
}
