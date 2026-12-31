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

    MotionPipelines::MotionPipelines(IRHIDevice& device, Purpose purpose)
    {
        const bool selection=purpose==Purpose::Selection;
        const auto pixel = LoadBuiltinShaderBytecode(selection ?
            BuiltinShader::EditorSelectionPixel : BuiltinShader::ObjectMotionPixel);
        const auto make = [&](BuiltinShader shader, std::span<const VertexElement> layout, const char* name) {
            const auto vertex = LoadBuiltinShaderBytecode(shader);
            auto pipeline = device.CreateGraphicsPipeline({
                .m_VertexShader = {std::as_bytes(std::span(vertex))},
                .m_PixelShader = {std::as_bytes(std::span(pixel))},
                .m_ColorFormat = selection ? Format::B8G8R8A8Unorm : Format::R16G16B16A16Float,
                .m_bDepthWrite = false,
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
        m_Rigid = make(BuiltinShader::ObjectMotionVertex, rigid, selection ? "Selection.Rigid" : "Motion.Rigid");
        m_Skinned = make(BuiltinShader::SkinnedMotionVertex, skinned, selection ? "Selection.Skinned" : "Motion.Skinned");
        if (selection)
        {
            const auto vertex=LoadBuiltinShaderBytecode(BuiltinShader::TonemapVertex);
            const auto outline=LoadBuiltinShaderBytecode(BuiltinShader::EditorOutlinePixel);
            m_Composite=device.CreateGraphicsPipeline({
                .m_VertexShader={std::as_bytes(std::span(vertex))},
                .m_PixelShader={std::as_bytes(std::span(outline))},
                .m_ColorFormat=Format::B8G8R8A8Unorm,.m_bDepthWrite=false,
                .m_CullMode=CullMode::None,.m_DebugName="Selection.Outline",
                .m_bPremultipliedAlpha=true});
            if (!m_Composite) throw std::runtime_error("could not create editor outline pipeline");
        }
    }

    namespace
    {
        // Both passes use the same surface packet, virtual geometry cut,
        // skin palette and anisotropic wind deformation as the base pass.
        struct ProjectedMeshPass final
        {
            RenderGraphBuilder& graph;
            RenderGraphRasterPassDesc pass;
            std::vector<MotionDraw> draws;
            std::unordered_map<IRHIBuffer*, RenderGraphBufferHandle> imported;

            RenderGraphBufferHandle Buffer(IRHIBuffer* resource,ResourceAccess usage)
            {
                const auto [it,fresh]=imported.try_emplace(resource);
                if (fresh)
                {
                    it->second = graph.ImportBuffer({.m_Buffer=resource,
                        .m_UploadDependency=resource->GetUploadDependency()});
                    pass.m_BufferUses.push_back({it->second,usage});
                }
                return it->second;
            }

            void Add(const MotionPipelines& pipelines, const MotionTransform& transform,
                     const MeshSkinPalette* pose, const MeshSkinPalette* previous,
                     std::span<const GeometrySubmission> geometry)
            {
                for (const auto& spec : geometry)
                {
                    const auto& mesh=spec.m_Mesh;
                    auto& draw=draws.emplace_back();
                    draw.m_Current=pose;
                    draw.m_Previous=previous;
                    draw.m_Transform=transform;
                    auto& desc=draw.m_Desc;
                    desc.m_Pipeline=pose ? pipelines.m_Skinned.Get() : pipelines.m_Rigid.Get();
                    desc.m_VertexBuffer=Buffer(mesh.m_VertexBuffer,ResourceAccess::VertexOrIndexBuffer);
                    desc.m_IndexBuffer=Buffer(mesh.m_IndexBuffer,ResourceAccess::VertexOrIndexBuffer);
                    desc.m_VertexStrideInBytes=mesh.m_VertexStrideInBytes;
                    desc.m_VertexCount=mesh.m_VertexCount;
                    desc.m_StartIndex=mesh.m_StartIndex;
                    desc.m_IndexCount=mesh.m_IndexCount;
                    desc.m_BaseVertex=mesh.m_BaseVertex;
                    if (spec.m_Arguments)
                    {
                        desc.m_IndirectArguments=Buffer(spec.m_Arguments,ResourceAccess::IndirectArgument);
                        desc.m_IndirectOffset=spec.m_Offset;
                        desc.m_MaxIndirectCount=spec.m_Count;
                    }
                }
            }

            void Submit(const Ant::SharedPtr<SceneDrawSubmission>& owner,RenderGraphTextureHandle depth,
                        RenderGraphTextureHandle target,std::string_view depthName,const ViewportDesc& viewport)
            {
                pass.m_ReadTextures.push_back(depth);
                pass.m_ColorTarget=target;
                pass.m_ColorClear=ClearColor(0,0,0,0);
                pass.m_Viewport=viewport;
                graph.AddRasterPass(std::move(pass),[owner,depth,depthName,commands=std::move(draws)](RenderGraphRasterEncoder& encoder){
                    // Owner retains meshes and both palette snapshots until encoding completes.
                    (void)owner;
                    for (const auto& draw:commands)
                    {
                        std::array<RenderGraphShaderBinding,4> bindings{
                            RenderGraphShaderBinding{.m_Name="MotionTransform",
                                .m_Constants=std::as_bytes(std::span(&draw.m_Transform,1))},
                            RenderGraphShaderBinding{.m_Name=depthName,.m_Texture=depth}};
                        if (draw.m_Current)
                        {
                            bindings[2]={.m_Name="PoseNow",.m_Constants=std::as_bytes(std::span(draw.m_Current->m_Matrices))};
                            bindings[3]={.m_Name="PoseBefore",.m_Constants=std::as_bytes(std::span(draw.m_Previous->m_Matrices))};
                        }
                        auto desc=draw.m_Desc;
                        desc.m_Bindings=std::span(bindings).first(draw.m_Current?4:2);
                        encoder.DrawProgrammable(desc);
                    }
                });
            }
        };
    }

    void SceneDrawSubmission::EnableSelectionOutline(IRHIDevice& device, Ant::SharedPtr<const MotionPipelines>& pipelines)
    {
        const auto selected=[](const BasePacket& packet) {return (packet.m_Primitive.m_Flags & SelectedFlag)!=0;};
        if (!std::ranges::any_of(m_Visible,selected) && !std::ranges::any_of(m_Transparent,selected)) return;
        if (!pipelines) pipelines=Ant::MakeShared<MotionPipelines>(device,MotionPipelines::Purpose::Selection);
        m_OutlinePipelines=pipelines;
    }

    void SceneDrawSubmission::AddSelectionOutline(RenderGraphBuilder& graph,RenderGraphTextureHandle depth,
        const SceneBasePassGraphDesc& view,const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        ProjectedMeshPass mask{graph,{.m_Name="Editor.SelectionMask"}};
        const auto append=[&](const BasePacket& packet,bool glass){
            const auto& primitive=packet.m_Primitive;
            if (!(primitive.m_Flags & SelectedFlag)) return;
            MotionTransform uniform{};
            CopyTransform(primitive.m_LocalToWorld,uniform.m_Model);
            CopyTransform(m_View.m_ViewProjectionMatrix,uniform.m_VP);
            const auto& material=packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{};
            if (!packet.m_SkinPalette && material.m_AlphaCutoff>=0 && material.m_DiffuseWrap>0)
            {
                uniform.m_Wind[0]=m_View.m_WindPhase;
                uniform.m_Wind[1]=m_View.m_FlutterPhase;
                uniform.m_Wind[2]=m_View.m_WindTravel;
            }
            uniform.m_Control[0]=m_View.m_TemporalJitterX;
            uniform.m_Control[1]=m_View.m_TemporalJitterY;
            uniform.m_Control[2]=packet.m_PrimarySelection?2.f:1.f;
            uniform.m_Control[3]=glass?1.f:0.f;
            const auto surface=GetSurfaceMesh(packet);
            std::array<GeometrySubmission,3> batch;
            std::uint32_t count=1;
            if (m_VirtualRendering && packet.m_VirtualDraw.UsesGeometry())
                count=m_VirtualRendering->GatherGeometry(packet.m_VirtualDraw,surface,batch);
            else
                batch[0].m_Mesh=surface.ToDrawMeshDesc();
            const auto* pose=packet.m_SkinPalette.Get();
            mask.Add(*m_OutlinePipelines,uniform,pose,pose,std::span(batch).first(count));
        };
        for (const auto& packet:m_Visible) append(packet,false);
        for (const auto& packet:m_Transparent) append(packet,true);
        if (mask.draws.empty()) return;
        const auto target=graph.CreateTexture({
            .m_Width=static_cast<std::uint32_t>(view.m_Viewport.m_Width),
            .m_Height=static_cast<std::uint32_t>(view.m_Viewport.m_Height),
            .m_Format=Format::B8G8R8A8Unorm,.m_Usage=TextureUsage::RenderTarget | TextureUsage::ShaderResource,
            .m_ClearColor=ClearColor(0,0,0,0),.m_DebugName="Editor.SelectionMask"});
        m_Stats.m_SelectionDraws=static_cast<std::uint32_t>(mask.draws.size())+1;
        mask.Submit(owner,depth,target,"SelectionDepth",view.m_Viewport);
        RenderGraphRasterPassDesc composite{.m_Name="Editor.SelectionOutline"};
        composite.m_ColorTarget=view.m_ColorTarget;
        composite.m_ReadTextures.push_back(target);
        composite.m_ColorLoad=AttachmentLoadOp::Load;
        composite.m_Viewport=view.m_Viewport;
        graph.AddRasterPass(std::move(composite),[owner,target](RenderGraphRasterEncoder& encoder){
            const std::array bindings{RenderGraphShaderBinding{.m_Name="SelectionMask",.m_Texture=target}};
            encoder.DrawProgrammable({.m_Pipeline=owner->m_OutlinePipelines->m_Composite.Get(),
                .m_Bindings=bindings,.m_VertexCount=3});
        });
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

        ProjectedMeshPass velocity{graph,{.m_Name="Temporal.ObjectMotion"}};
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
            velocity.Add(*m_Radiance->m_MotionPipelines,uniform,current.m_Palette.Get(),old.m_Palette.Get(),
                         std::span(batch).first(count));
        };
        for (const auto& packet : m_Visible) submit(packet, false);
        for (const auto& packet : m_Transparent) submit(packet, true);
        if (velocity.draws.empty() && !requested.IsValid()) return {};
        const auto width = static_cast<std::uint32_t>(m_View.m_ViewportWidth);
        const auto height = static_cast<std::uint32_t>(m_View.m_ViewportHeight);
        const auto motion = requested.IsValid() ? requested : graph.CreateTexture({.m_Width = width, .m_Height = height,
            .m_Format = Format::R16G16B16A16Float,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
            .m_DebugName = "Temporal.ObjectMotion"});
        m_Stats.m_MotionBytes = std::uint64_t{width} * height * 8;
        m_Stats.m_MotionDraws = static_cast<std::uint32_t>(velocity.draws.size());
        velocity.Submit(owner,depth,motion,"MotionDepth",ViewportDesc(float(width),float(height)));
        return motion;
    }
}
