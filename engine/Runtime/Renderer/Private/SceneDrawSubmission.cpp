#include "SceneDrawSubmission.h"
#include "BasePassProcessor.h"
#include "StaticMeshAsset.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>

namespace Ant::Render
{
    using namespace Ant::Math;
    using namespace Ant::RHI;

    namespace
    {
        struct LightBounds
        {
            static constexpr double Infinity = std::numeric_limits<double>::infinity();
            Vector3 m_Min{Infinity, Infinity, Infinity};
            Vector3 m_Max{-Infinity, -Infinity, -Infinity};

            void Include(Vector3 p)
            {
                m_Min = {std::min(m_Min.X(), p.X()), std::min(m_Min.Y(), p.Y()),
                         std::min(m_Min.Z(), p.Z())};
                m_Max = {std::max(m_Max.X(), p.X()), std::max(m_Max.Y(), p.Y()),
                         std::max(m_Max.Z(), p.Z())};
            }
        };

        std::array<Vector3, 8> BoxCorners(Vector3 lo, Vector3 hi)
        {
            std::array<Vector3, 8> result;
            for (std::size_t i = 0; i < result.size(); ++i)
                result[i] = {i & 1 ? hi.X() : lo.X(), i & 2 ? hi.Y() : lo.Y(),
                             i & 4 ? hi.Z() : lo.Z()};
            return result;
        }

        template <class Distance, class Include>
        void ClipEdges(const std::array<Vector3, 8>& corners, Distance distance, Include include)
        {
            for (std::size_t i = 0; i < corners.size(); ++i)
            {
                const auto a = distance(corners[i]);
                for (std::size_t axis : {1u, 2u, 4u})
                {
                    if (i & axis)
                        continue;
                    const auto b = distance(corners[i | axis]);
                    double start = 0.0, end = 1.0;
                    for (std::size_t p = 0; p < a.size(); ++p)
                    {
                        if (a[p] < 0.0 && b[p] < 0.0)
                        {
                            start = 1.0;
                            end = 0.0;
                            break;
                        }
                        if (a[p] < 0.0)
                            start = std::max(start, a[p] / (a[p] - b[p]));
                        else if (b[p] < 0.0)
                            end = std::min(end, a[p] / (a[p] - b[p]));
                    }
                    if (start <= end)
                    {
                        const auto delta = corners[i | axis] - corners[i];
                        include(corners[i] + delta * start);
                        include(corners[i] + delta * end);
                    }
                }
            }
        }
    }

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
        const auto cullBegin = std::chrono::steady_clock::now();
        CullRenderScene(scene, camera.m_ViewProjectionMatrix, cull, visible);
        const auto packetBegin = std::chrono::steady_clock::now();
        m_Stats.m_CullMilliseconds = std::chrono::duration<double, std::milli>(packetBegin - cullBegin).count();
        struct PacketTimer
        {
            SceneRenderStats& m_Stats;
            std::chrono::steady_clock::time_point m_Start;
            ~PacketTimer()
            {
                m_Stats.m_PacketMilliseconds =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_Start).count();
            }
        } packetTimer{m_Stats, packetBegin};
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
            PrimitiveUniformData data;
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
            const auto& sections = p->m_StaticMesh->GetSections();
            for (std::size_t i = 0; i < sections.size(); ++i)
            {
                const auto& section = sections[i];
                m_Visible.push_back({p->m_Resource, p->m_SectionMaterials[i], p->m_SkinPalette,
                    section.m_FirstIndex, section.m_IndexCount, data});
            }
            if (sections.empty())
                m_Visible.push_back({p->m_Resource, p->m_MaterialResource, p->m_SkinPalette,
                    0, p->m_Resource->GetRenderMesh().m_IndexCount, data});
        }
        if (!settings.m_CastShadows || !light.m_bEnabled || visible.m_Ids.empty())
            return;

        const auto toLight = light.m_Direction.Normalized();
        const auto up = std::abs(toLight.Z()) < 0.95 ? Vector3(0, 0, 1) : Vector3(0, 1, 0);
        const auto lightView = Matrix4x4::LookAtLH(Vector3::Zero(), -toLight, up);
        const auto renderProjection = renderToWorld * camera.m_ViewProjectionMatrix;
        std::array<Plane, 6> planes;
        const bool clip = renderProjection.GetFrustumLeftPlane(planes[0]) &&
                          renderProjection.GetFrustumRightPlane(planes[1]) &&
                          renderProjection.GetFrustumBottomPlane(planes[2]) &&
                          renderProjection.GetFrustumTopPlane(planes[3]) &&
                          renderProjection.GetFrustumNearPlane(planes[4]) &&
                          renderProjection.GetFrustumFarPlane(planes[5]);
        auto frustumCorners = BoxCorners({-1, -1, 0}, {1, 1, 1});
        const auto inverseProjection = renderProjection.Inverse();
        for (auto& corner : frustumCorners)
            corner = inverseProjection.TransformPoint(corner);
        const auto frustumDistance = [&](Vector3 point) {
            std::array<double, 6> result;
            for (std::size_t p = 0; p < planes.size(); ++p)
                result[p] = planes[p].SignedDistanceTo(point) + 1e-7;
            return result;
        };
        LightBounds receivers;
        const auto includeReceiver = [&](Vector3 p) { receivers.Include(lightView.TransformVector(p)); };
        for (const auto id : visible.m_Ids)
        {
            const auto bounds = scene.FindPrimitive(id)->m_WorldBounds.ToBox();
            const auto lo = bounds.Min() - origin;
            const auto hi = bounds.Max() - origin;
            const auto corners = BoxCorners(lo, hi);
            if (!clip)
            {
                for (const auto point : corners)
                    includeReceiver(point);
                continue;
            }
            // Vertices of a box/frustum intersection are original vertices or edge/face cuts.
            ClipEdges(corners, frustumDistance, includeReceiver);
            ClipEdges(frustumCorners, [&](Vector3 p) {
                return std::array{p.X() - lo.X(), hi.X() - p.X(), p.Y() - lo.Y(),
                                  hi.Y() - p.Y(), p.Z() - lo.Z(), hi.Z() - p.Z()};
            }, includeReceiver);
        }
        if (!std::isfinite(receivers.m_Min.X()))
            return;

        const auto center = (receivers.m_Min + receivers.m_Max) * 0.5;
        const auto span = receivers.m_Max - receivers.m_Min;
        const double normalPadding = 2.0 * settings.m_NormalBias;
        const double width = (std::max(0.1, span.X()) + normalPadding) * 1.08;
        const double height = (std::max(0.1, span.Y()) + normalPadding) * 1.08;
        const auto lightOrigin = lightView.TransformVector(origin);
        const auto snap = [resolution = settings.m_Resolution](double value, double worldOffset, double size) {
            const double texel = size / static_cast<double>(resolution);
            return std::round((value + worldOffset) / texel) * texel - worldOffset;
        };
        const double x = snap(center.X(), lightOrigin.X(), width);
        const double y = snap(center.Y(), lightOrigin.Y(), height);
        double nearZ = receivers.m_Min.Z();
        m_Casters.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            const auto box = primitive.m_WorldBounds.ToBox();
            LightBounds caster;
            for (const auto corner : BoxCorners(box.Min() - origin, box.Max() - origin))
                caster.Include(lightView.TransformVector(corner));
            // A ray reaching a receiver has the same light-space XY and travels in +Z.
            if (caster.m_Max.X() < x - width * 0.5 || caster.m_Min.X() > x + width * 0.5 ||
                caster.m_Max.Y() < y - height * 0.5 || caster.m_Min.Y() > y + height * 0.5 ||
                caster.m_Min.Z() > receivers.m_Max.Z() + settings.m_NormalBias)
                return;
            nearZ = std::min(nearZ, caster.m_Min.Z());
            m_Casters.push_back({primitive.m_Resource, primitive.m_LocalToWorld * worldToRender,
                                primitive.m_SkinPalette});
        });
        const double depthPadding = std::max(0.05f, settings.m_NormalBias);
        nearZ -= depthPadding;
        const double depth = receivers.m_Max.Z() - nearZ + depthPadding;
        const float biasScale = static_cast<float>((span.Z() + 2.0 * depthPadding) / depth);
        m_Light.m_WorldToShadowClip =
            lightView * Matrix4x4::Translation({-x, -y, -nearZ}) *
            Matrix4x4::OrthographicLH(width, height, 0.0, depth);
        m_Light.m_bShadowEnabled = true;
        // Extending the caster range must not increase receiver bias in world units.
        m_Light.m_ShadowConstantBias = settings.m_ConstantBias * biasScale;
        m_Light.m_ShadowSlopeBias = settings.m_SlopeBias * biasScale;
        m_Light.m_ShadowNormalBias = settings.m_NormalBias;
        m_ShadowResolution = static_cast<std::uint32_t>(settings.m_Resolution);
    }

    void SceneDrawSubmission::DisplayShadowMap(Ant::SharedPtr<StaticMeshRenderResource> triangle)
    {
        m_Visible.clear();
        m_Visible.emplace_back().m_Mesh = std::move(triangle);
        m_View = ViewUniformData{};
    }

    void SceneDrawSubmission::SetOutput(Ant::SharedPtr<const SceneEnvironmentTexture> environment,
                                        bool hdr, float exposure)
    {
        m_Environment = std::move(environment);
        m_Light.m_bHasEnvironmentMap = static_cast<bool>(m_Environment);
        m_Light.m_bOutputLinearHdr = hdr;
        m_Exposure = exposure;
    }

    void SceneDrawSubmission::DrawBase(IRHIGraphicsEncoder& encoder)
    {
        m_Stats.m_DrawCount = 0;
        m_Stats.m_SurfaceTriangles = 0;
        m_Stats.m_UniformUploadBytes = 0;
        if (m_Environment)
            encoder.SetEnvironmentMap(m_Environment->m_Texture->GetDefaultShaderResourceView());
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
            auto mesh = packet.m_Mesh->GetRenderMesh();
            if (packet.m_IndexCount != 0)
            {
                mesh.m_StartIndex = packet.m_FirstIndex;
                mesh.m_IndexCount = packet.m_IndexCount;
            }
            mesh.m_SkinPalette = packet.m_SkinPalette.Get();
            const MeshBatch batch{.m_Mesh = &mesh,
                                  .m_PrimitiveUniformData = &packet.m_Primitive,
                                  .m_Material = &material,
                                  .m_PassFlags = MeshPassFlags::BasePass};
            if (processor.Submit(encoder, m_View, m_Light, batch))
            {
                ++m_Stats.m_DrawCount;
                m_Stats.m_SurfaceTriangles += mesh.m_IndexCount / 3;
                m_Stats.m_UniformUploadBytes += sizeof(MeshUniformData);
                if (mesh.m_SkinPalette)
                    m_Stats.m_UniformUploadBytes += sizeof(*mesh.m_SkinPalette);
            }
        }
    }

    void SceneDrawSubmission::DrawShadow(IRHIGraphicsEncoder& encoder)
    {
        m_Stats.m_ShadowDrawCount = 0;
        m_Stats.m_ShadowTriangles = 0;
        RenderCamera lightCamera;
        lightCamera.m_ViewProjectionMatrix = m_Light.m_WorldToShadowClip;
        encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
        for (const auto& caster : m_Casters)
        {
            auto mesh = caster.m_Mesh->GetRenderMesh();
            mesh.m_LocalToWorld = caster.m_LocalToRender;
            mesh.m_SkinPalette = caster.m_SkinPalette.Get();
            encoder.SetMeshTransformConstants(mesh.ToMeshTransformConstants(lightCamera));
            encoder.DrawMesh(mesh.ToDrawMeshDesc());
            ++m_Stats.m_ShadowDrawCount;
            m_Stats.m_ShadowTriangles += mesh.m_IndexCount / 3;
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
        if (!depthOnly && m_Environment)
            m_TextureScratch.push_back(m_Environment->m_Texture.Get());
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
        RenderGraphTextureHandle hdrColor;
        if (m_Light.m_bOutputLinearHdr)
        {
            if (m_Light.m_bUseUnlitFallback && m_Light.m_DebugView == LightingDebugView::Lit)
            {
                const auto decode = [](float channel) {
                    return channel <= 0.04045f ? channel / 12.92f :
                        std::pow((channel + 0.055f) / 1.055f, 2.4f);
                };
                auto& clear = base.m_ColorClear;
                clear.m_R = decode(clear.m_R);
                clear.m_G = decode(clear.m_G);
                clear.m_B = decode(clear.m_B);
            }
            hdrColor = graph.CreateTexture({
                .m_Width = static_cast<std::uint32_t>(desc.m_Viewport.m_Width),
                .m_Height = static_cast<std::uint32_t>(desc.m_Viewport.m_Height),
                .m_Format = Format::R16G16B16A16Float,
                .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                .m_ClearColor = base.m_ColorClear,
                .m_DebugName = desc.m_DebugName + ".HDR",
            });
            base.m_ColorTarget = hdrColor;
            base.m_SwapChainTarget = {};
            base.m_Viewport.m_X = 0;
            base.m_Viewport.m_Y = 0;
        }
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
        if (hdrColor.IsValid())
        {
            RenderGraphRasterPassDesc tonemap;
            tonemap.m_Name = desc.m_DebugName + ".Tonemap";
            tonemap.m_ColorTarget = desc.m_ColorTarget;
            tonemap.m_SwapChainTarget = desc.m_SwapChainTarget;
            tonemap.m_Viewport = desc.m_Viewport;
            tonemap.m_ReadTextures.push_back(hdrColor);
            graph.AddRasterPass(std::move(tonemap), [owner, hdrColor, viewport = desc.m_Viewport](RenderGraphRasterEncoder& encoder) {
                const auto& light = owner->m_Light;
                const auto debug = light.m_DebugView;
                const bool diagnostic = debug != LightingDebugView::Lit && debug != LightingDebugView::LightingOnly;
                const float mode = diagnostic ? 1.0f : (light.m_bUseUnlitFallback && debug == LightingDebugView::Lit ? 2.0f : 0.0f);
                encoder.DrawTonemap(hdrColor, {
                    owner->m_Exposure, mode, viewport.m_X, viewport.m_Y});
                owner->m_Stats.m_PostProcessDrawCount = 1;
            });
        }
    }
} // namespace Ant::Render
