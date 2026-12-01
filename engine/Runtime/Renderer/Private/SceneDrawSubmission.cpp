#include "SceneDrawSubmission.h"
#include "BasePassProcessor.h"
#include <algorithm>
#include <cmath>

namespace Ant::Render
{
    using namespace Ant::Math;
    using namespace Ant::RHI;

    void SceneDrawSubmission::Prepare(const RenderScene& scene, const RenderCamera& camera,
                                      bool cull, Vector3 previousOrigin,
                                      Ant::Scene::ActorHandle selection,
                                      ForwardLightUniformData light,
                                      const Ant::Scene::DirectionalShadowSettings& settings,
                                      VisiblePrimitiveList& visible)
    {
        m_Stats = {};
        m_Visible.clear();
        m_Casters.clear();
        m_ShadowResolution = 0;
        m_Light = light;
        CullRenderScene(scene, camera.m_ViewProjectionMatrix, cull, visible);
        m_Stats.m_PrimitiveCount = scene.GetPrimitiveCount();
        m_Stats.m_VisiblePrimitiveCount = visible.m_Ids.size();
        m_Stats.m_CulledPrimitiveCount = visible.m_Culled;
        m_View = ViewUniformData::FromCamera(camera);
        const auto origin = camera.m_WorldTransform.GetLocation();
        const auto renderToWorld = Matrix4x4::Translation(origin);
        const auto worldToRender = Matrix4x4::Translation(-origin);
        const auto previousWorldToRender = Matrix4x4::Translation(-previousOrigin);
        m_View.m_ViewMatrix = renderToWorld * m_View.m_ViewMatrix;
        m_View.m_ViewProjectionMatrix = renderToWorld * m_View.m_ViewProjectionMatrix;
        m_View.m_PreviousViewProjectionMatrix =
            Matrix4x4::Translation(previousOrigin) * m_View.m_PreviousViewProjectionMatrix;
        m_View.m_CameraWorldPosition = Vector3::Zero();
        m_Visible.reserve(visible.m_Ids.size());
        for (const auto id : visible.m_Ids)
        {
            const auto* p = scene.FindPrimitive(id);
            auto& packet = m_Visible.emplace_back();
            packet.m_Mesh = p->m_Resource;
            packet.m_Material = p->m_MaterialResource;
            auto& data = packet.m_Primitive;
            data.m_LocalToWorld = p->m_LocalToWorld * worldToRender;
            data.m_NormalToWorld = p->m_NormalToWorld;
            data.m_PreviousLocalToWorld =
                (p->m_LastMovedSerial == scene.GetSyncSerial() ? p->m_PreviousLocalToWorld
                                                               : p->m_LocalToWorld) *
                previousWorldToRender;
            data.m_BoundsOrigin = p->m_WorldBounds.Origin() - origin;
            data.m_BoundsExtent = p->m_WorldBounds.BoxExtent();
            data.m_BoundsRadius = static_cast<float>(p->m_WorldBounds.SphereRadius());
            data.m_PrimitiveIndex = id.m_Index;
            data.m_PrimitiveGeneration = id.m_Generation;
            data.m_Flags = p->m_Key.m_Actor == selection ? 0x100u : 0u;
        }
        if (!settings.m_CastShadows || !light.m_bEnabled || !scene.GetPrimitiveCount())
            return;

        Box box;
        m_Casters.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            const auto bounds = primitive.m_WorldBounds.ToBox();
            if (m_Casters.empty())
                box = bounds;
            else
            {
                box.Include(bounds.Min());
                box.Include(bounds.Max());
            }
            m_Casters.push_back({primitive.m_Resource, primitive.m_LocalToWorld * worldToRender});
        });
        const double radius = std::max(0.05, box.Extents().Length() * 1.02);
        const auto toLight = light.m_Direction.Normalized();
        const auto up = std::abs(toLight.Z()) < 0.95 ? Vector3(0, 0, 1) : Vector3(0, 1, 0);
        const auto right = up.Cross(-toLight).Normalized();
        const auto lightUp = (-toLight).Cross(right);
        const auto worldCenter = box.Center();
        const double texel = 2.0 * radius / static_cast<double>(settings.m_Resolution);
        auto snapOffset = [texel](double position) {
            return std::round(position / texel) * texel - position;
        };
        // Snap in world space, then rebase the result for float shader constants.
        const auto center = (worldCenter - origin) + right * snapOffset(worldCenter.Dot(right)) +
                            lightUp * snapOffset(worldCenter.Dot(lightUp));
        m_Light.m_WorldToShadowClip =
            Matrix4x4::LookAtLH(center + toLight * (2 * radius), center, up) *
            Matrix4x4::OrthographicLH(2 * radius, 2 * radius, 0.01, 3.1 * radius);
        m_Light.m_bShadowEnabled = true;
        m_Light.m_ShadowConstantBias = settings.m_ConstantBias;
        m_Light.m_ShadowSlopeBias = settings.m_SlopeBias;
        m_Light.m_ShadowNormalBias = settings.m_NormalBias;
        m_ShadowResolution = static_cast<std::uint32_t>(settings.m_Resolution);
    }

    void SceneDrawSubmission::DisplayShadowMap(Ant::SharedPtr<StaticMeshRenderResource> triangle)
    {
        m_Visible.clear();
        m_Visible.emplace_back().m_Mesh = std::move(triangle);
        m_View = ViewUniformData{};
    }

    void SceneDrawSubmission::DrawBase(IRHIGraphicsEncoder& encoder)
    {
        m_Stats.m_DrawCount = 0;
        m_Stats.m_UniformUploadBytes = 0;
        const BasePassProcessor processor;
        for (const auto& packet : m_Visible)
        {
            const auto binding =
                packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{};
            const MeshMaterialData material{.m_BaseColor = packet.m_Material
                                                               ? packet.m_Material->GetBaseColor()
                                                               : LinearColor(1, 1, 1, 1),
                                            .m_Binding = binding,
                                            .m_Flags = static_cast<std::uint32_t>(binding.m_Flags)};
            const MeshBatch batch{.m_Mesh = &packet.m_Mesh->GetRenderMesh(),
                                  .m_PrimitiveUniformData = &packet.m_Primitive,
                                  .m_Material = &material,
                                  .m_PassFlags = MeshPassFlags::BasePass};
            if (processor.Submit(encoder, m_View, m_Light, batch))
            {
                ++m_Stats.m_DrawCount;
                m_Stats.m_UniformUploadBytes += sizeof(MeshUniformData);
            }
        }
    }

    void SceneDrawSubmission::DrawShadow(IRHIGraphicsEncoder& encoder)
    {
        m_Stats.m_ShadowDrawCount = 0;
        RenderCamera lightCamera;
        lightCamera.m_ViewProjectionMatrix = m_Light.m_WorldToShadowClip;
        encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
        for (const auto& caster : m_Casters)
        {
            auto mesh = caster.m_Mesh->GetRenderMesh();
            mesh.m_LocalToWorld = caster.m_LocalToRender;
            encoder.SetMeshTransformConstants(mesh.ToMeshTransformConstants(lightCamera));
            const auto draw = mesh.ToDrawMeshDesc();
            encoder.BindVertexBuffer(*draw.m_VertexBuffer, draw.m_VertexStrideInBytes,
                                     draw.m_VertexCount);
            encoder.BindIndexBuffer(*draw.m_IndexBuffer, draw.m_IndexFormat);
            encoder.DrawIndexed(draw.m_IndexCount, draw.m_StartIndex, draw.m_BaseVertex);
            ++m_Stats.m_ShadowDrawCount;
        }
    }

    void SceneDrawSubmission::DeclareInputs(RenderGraphBuilder& graph,
                                            RenderGraphRasterPassDesc& pass, bool depthOnly)
    {
        m_BufferScratch.clear();
        m_TextureScratch.clear();
        auto gatherMesh = [&](const auto& packet) {
            const auto& mesh = packet.m_Mesh->GetRenderMesh();
            m_BufferScratch.push_back(mesh.m_VertexBuffer);
            m_BufferScratch.push_back(mesh.m_IndexBuffer);
        };
        if (depthOnly)
        {
            for (const auto& packet : m_Casters)
                gatherMesh(packet);
        }
        else
            for (const auto& packet : m_Visible)
            {
                gatherMesh(packet);
                if (!packet.m_Material)
                    continue;
                const auto& b = packet.m_Material->GetBinding();
                for (const auto* view : {b.m_BaseColor.m_View, b.m_Normal.m_View, b.m_Orm.m_View})
                    if (view)
                        m_TextureScratch.push_back(const_cast<IRHITexture*>(&view->GetTexture()));
            }
        auto deduplicate = [](auto& resources) {
            std::sort(resources.begin(), resources.end(), std::less<>{});
            resources.erase(std::unique(resources.begin(), resources.end()), resources.end());
        };
        deduplicate(m_BufferScratch);
        deduplicate(m_TextureScratch);
        for (auto* resource : m_BufferScratch)
            pass.m_ReadBuffers.push_back(graph.ImportBuffer(
                {std::string(resource->GetDebugName()), resource,
                 ResourceAccess::VertexOrIndexBuffer, ResourceAccess::VertexOrIndexBuffer,
                 resource->GetUploadDependency()}));
        for (auto* resource : m_TextureScratch)
            pass.m_ReadTextures.push_back(graph.ImportTexture(
                {std::string(resource->GetDebugName()), resource, ResourceAccess::ShaderResource,
                 ResourceAccess::ShaderResource, resource->GetUploadDependency()}));
    }

    void SceneDrawSubmission::AddPasses(RenderGraphBuilder& graph,
                                        const SceneBasePassGraphDesc& desc,
                                        const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        RenderGraphRasterPassDesc base;
        base.m_Name = desc.m_DebugName;
        base.m_ColorTarget = desc.m_ColorTarget;
        base.m_SwapChainTarget = desc.m_SwapChainTarget;
        base.m_ColorClear = desc.m_ClearColor;
        base.m_DepthAttachment = desc.m_DepthAttachment;
        base.m_Viewport = desc.m_Viewport;
        RenderGraphTextureHandle shadow;
        if (m_ShadowResolution)
        {
            shadow = graph.CreateTexture(
                {.m_Width = m_ShadowResolution,
                 .m_Height = m_ShadowResolution,
                 .m_Format = Format::D32Float,
                 .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource,
                 .m_DebugName = "DirectionalShadowDepth"});
            RenderGraphRasterPassDesc depth;
            depth.m_Name = "DirectionalShadowDepth";
            depth.m_DepthTarget = shadow;
            depth.m_DepthAttachment.m_bEnabled = true;
            depth.m_DepthAttachment.m_Format = Format::D32Float;
            const auto size = static_cast<float>(m_ShadowResolution);
            depth.m_Viewport = ViewportDesc(size, size);
            DeclareInputs(graph, depth, true);
            graph.AddRasterPass(std::move(depth), [owner](RenderGraphRasterEncoder& encoder) {
                owner->DrawShadow(encoder);
            });
            base.m_ReadTextures.push_back(shadow);
        }
        DeclareInputs(graph, base, false);
        graph.AddRasterPass(std::move(base), [owner, shadow](RenderGraphRasterEncoder& encoder) {
            if (shadow.IsValid())
                encoder.SetShadowMap(shadow);
            owner->DrawBase(encoder);
        });
    }
} // namespace Ant::Render
