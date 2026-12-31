#include "SceneDrawSubmission.h"
#include "ShadowReceiverClip.h"
#include "BasePassProcessor.h"
#include "DiffuseGI.h"
#include "StaticMeshAsset.h"
#include "VirtualShadowMap.h"
#include "TemporalLighting.h"
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <unordered_set>

namespace Ant::Render
{
    using namespace Ant::Math;
    using namespace Ant::RHI;

    namespace
    {
        // Both depth shaders consume only the current position matrix, alpha
        // and the view's wind parameters. Leave normal and motion transforms
        // at their defaults; constructing an inverse transpose for each shadow
        // tile costs CPU time and none of its coefficients reach these shaders.
        void CopyDepthMatrix(const Matrix4x4& matrix, float (&target)[16]) noexcept
        {
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 4; ++column)
                    target[row * 4 + column] = static_cast<float>(matrix.At(row, column));
        }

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

        using ShadowReceiver::ClipEdges;
        using ShadowReceiver::ClipResult;
    }

    void SceneDrawSubmission::Prepare(const RenderScene& scene, const RenderCamera& camera,
                                      bool cull, Vector3 previousOrigin,
                                      Ant::Scene::ActorHandle selection,
                                      std::span<const Ant::Scene::ActorHandle> additionalSelection,
                                      ForwardLightUniformData light, std::span<const LocalLight> localLights,
                                      const Ant::Scene::DirectionalShadowSettings& settings,
                                      VisiblePrimitiveList& visible, IRHIDevice* lightingDevice,
                                      DiffuseGI* diffuseGI, VirtualShadowMap* virtualShadows,
                                      LocalShadowCache& localShadows, bool useWindRanges,
                                      const SceneLightingOptions& lightingOptions, const VirtualSceneFrame* virtualResources,
                                      std::uint32_t shadowUpdatesAvailable, std::uint64_t frameNumber, double worldTimeSeconds,
                                      const Ant::Asset::TextureAsset* environment, const RenderGraphBuilder* trace)
    {
        m_Stats = {};
        m_OutlinePipelines.Reset();
        m_GridPipeline.Reset();
        const auto selected=[&](Ant::Scene::ActorHandle actor) {
            return actor==selection || std::ranges::binary_search(additionalSelection,actor,
                [](const auto a,const auto b){
                    return std::tie(a.m_Index,a.m_Generation)<std::tie(b.m_Index,b.m_Generation);
                });
        };
        m_Visible.clear();
        m_Transparent.clear();
        m_VirtualRendering.reset();
        m_Casters.clear();
        m_VirtualShadowCasters.clear();
        m_DiffuseGI.Reset();
        m_SurfaceCache.Reset();
        m_SurfaceMaterials.clear();
        m_ScreenOcclusion.Reset();
        m_ObscuranceRadius = m_ObscuranceStrength = m_ContactLength = 0;
        m_VirtualShadow.Reset();
        m_LocalShadow.Reset();
        m_LocalCasters.clear();
        m_Radiance.Reset();
        m_DaylightSky.Reset();
        m_ShadowResolution = 0;
        m_StationaryDepth.Reset();
        m_DepthKey.Reset();
        m_Light = light;
        m_bFilmicToneCurve = lightingOptions.m_bFilmicToneCurve;
        m_bMeshInstancing = lightingOptions.m_bMeshInstancing;
        if (std::isfinite(lightingOptions.m_LocalShadowSourceRadius))
            m_Light.m_LocalShadowSourceRadius = std::clamp(lightingOptions.m_LocalShadowSourceRadius,0.f,.5f);
        if (lightingOptions.m_bEnableEnvironment && std::isfinite(lightingOptions.m_AerialExtinction))
            m_Light.m_AerialExtinction = std::clamp(lightingOptions.m_AerialExtinction, 0.0f, .25f);
        const auto cullBegin = std::chrono::steady_clock::now();
        CullRenderScene(scene, camera.m_ViewProjectionMatrix, cull, visible);
        scene.ForEachPrimitive([&](const RenderPrimitive& proxy) {
            m_Stats.m_FoliageResident+=proxy.m_FoliageSpecies!=0;
        });
        if (m_Stats.m_FoliageResident || light.m_DebugView==LightingDebugView::FoliageOverdraw)
        {
            const auto eye=camera.m_WorldTransform.GetLocation();
            std::erase_if(visible.m_Ids,[&](const auto id) {
                const auto* plant=scene.FindPrimitive(id);
                if (!plant || !plant->m_FoliageSpecies)
                    return light.m_DebugView==LightingDebugView::FoliageOverdraw;
                if (lightingOptions.m_bFoliageDetailCulling && plant->m_FoliageDistance>0 &&
                    !selected(plant->m_Key.m_Actor))
                {
                    // Stagger the transition among neighbouring sprays. Use the nearest point
                    // on the sphere so a large crown does not vanish at the trunk's distance.
                    const double distance=plant->m_FoliageDistance*(.94+.12*(plant->m_FoliageSeed%1021)/1020.)+
                                          plant->m_WorldBounds.SphereRadius();
                    if ((plant->m_WorldBounds.Origin()-eye).LengthSquared()>distance*distance)
                    {
                        ++m_Stats.m_FoliageDistanceCulled;
                        return true;
                    }
                }
                ++m_Stats.m_FoliageVisible.at(plant->m_FoliageLayer);
                return false;
            });
            visible.m_Culled=scene.GetPrimitiveCount()-visible.m_Ids.size();
        }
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
        if (std::isfinite(worldTimeSeconds) && std::isfinite(lightingOptions.m_FoliageWind) && lightingOptions.m_FoliageWind > 0)
        {
            // Wrap at the camera in double precision. Both depth and colour receive
            // the same phases even when the render origin moves with the camera.
            constexpr double circle = 6.283185307179586;
            m_View.m_WindPhase = static_cast<float>(std::remainder(
                origin.Dot(Vector3{.57, .36, .18}) - 1.48 * worldTimeSeconds, circle));
            m_View.m_FlutterPhase = static_cast<float>(std::remainder(
                origin.Dot(Vector3{2.15, -.94, 1.22}) - 5.61 * worldTimeSeconds, circle));
            m_Stats.m_FoliageWind = m_View.m_WindTravel = std::min(.10f, lightingOptions.m_FoliageWind);
        }
        // A camera-independent wrapped phase. All animated surface terms are periodic.
        m_View.m_SurfacePhase = std::isfinite(worldTimeSeconds) ?
            static_cast<float>(std::remainder(worldTimeSeconds * .39269908169872414, 6.283185307179586)) : 0;
        auto beginGI = trace ? trace->Trace("Prepare.GatherGI") : RenderCpuScope(nullptr, {});
        const auto gi = lightingDevice && diffuseGI && lightingOptions.m_bEnableDiffuseGI && !visible.m_Ids.empty()
            ? diffuseGI->BeginView(scene, origin, lightingOptions.m_DiffuseGISkinProxyCell,
                                   lightingOptions.m_DiffuseGISkinUpdateInterval) : nullptr;
        beginGI.End();
        auto surfaces = trace ? trace->Trace("Prepare.Surfaces") : RenderCpuScope(nullptr, {});
        m_Visible.reserve(visible.m_Ids.size());
        const auto addSurface = [&](BasePacket packet,bool primary) {
            packet.m_PrimarySelection=primary;
            if (packet.m_Material && packet.m_Material->GetBinding().m_bThinGlass)
            {
                if (light.m_DebugView == LightingDebugView::Lit || light.m_DebugView == LightingDebugView::LightingOnly)
                    m_Transparent.push_back(std::move(packet));
            }
            else
                m_Visible.push_back(std::move(packet));
        };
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
            data.m_Flags = selected(p->m_Key.m_Actor) ? SelectedFlag : 0u;
            if (p->m_SkinPalette) data.m_Flags |= 0x200u;
            if (p->m_FoliageSpecies) data.m_Flags |= 0x400u;
            if (light.m_DebugView==LightingDebugView::FoliageOverdraw) data.m_Flags|=CountSurfaceFragments;
            const auto& sections = p->m_StaticMesh->GetSections();
            for (std::size_t i = 0; i < sections.size(); ++i)
            {
                const auto& section = sections[i];
                addSurface({p->m_Resource, p->m_SectionMaterials[i], p->m_SkinPalette,
                    section.m_FirstIndex, section.m_IndexCount, data, p->GetSectionVirtualTextures(i),
                    p->GetVirtualGeometry(), static_cast<std::uint32_t>(i)}, p->m_Key.m_Actor==selection);
            }
            if (sections.empty())
                addSurface({p->m_Resource, p->m_MaterialResource, p->m_SkinPalette,
                    0, p->m_Resource->GetRenderMesh().m_IndexCount, data, p->GetVirtualTextures(),
                    p->GetVirtualGeometry()}, p->m_Key.m_Actor==selection);
        }
        std::stable_sort(m_Transparent.begin(), m_Transparent.end(), [&](const BasePacket& a, const BasePacket& b) {
            return m_View.m_ViewMatrix.TransformPoint(a.m_Primitive.m_BoundsOrigin).Z() >
                m_View.m_ViewMatrix.TransformPoint(b.m_Primitive.m_BoundsOrigin).Z();
        });
        surfaces.End();
        // Lamp faces depend on scene bounds, not VT feedback. Build them
        // while both the CPU skin refit and the residency worker are active.
        if (lightingDevice && lightingOptions.m_LocalShadowResolution && !localLights.empty() &&
            m_Light.m_DebugView == LightingDebugView::Lit)
        {
            auto lightsScope = trace ? trace->Trace("Prepare.LocalShadows") : RenderCpuScope(nullptr, {});
            auto frame = localShadows.Prepare(*lightingDevice, scene, localLights, origin,
                renderToWorld * camera.m_ViewProjectionMatrix, lightingOptions.m_LocalShadowResolution,
                m_Stats, lightingOptions.m_bLocalWindShadows ? m_Stats.m_FoliageWind : 0,
                worldTimeSeconds);
            SetLocalShadows(std::move(frame), scene, origin, useWindRanges);
        }
        // The CPU refit launched in BeginView can continue while the sun
        // cache validates casters. Only the probe scheduler needs its bounds.
        auto shadows = trace ? trace->Trace("Prepare.SunShadows") : RenderCpuScope(nullptr, {});
        PrepareDirectionalShadows(scene, camera, visible, settings, lightingDevice, virtualShadows,
            lightingOptions, virtualResources, shadowUpdatesAvailable, frameNumber, worldTimeSeconds, trace);
        shadows.End();
        auto finishGI = trace ? trace->Trace("Prepare.FinishGI") : RenderCpuScope(nullptr, {});
        if (gi)
            m_DiffuseGI = diffuseGI->Prepare(*lightingDevice, *gi, lightingOptions.m_DiffuseGIProbeSpacing,
                lightingOptions.m_DiffuseGIProbesPerFrame, lightingOptions.m_bEnableDiffuseGISecondBounce,
                localLights, environment, lightingOptions.m_Daylight ? &*lightingOptions.m_Daylight : nullptr,
                m_Light, m_Stats.m_DiffuseGI);
        finishGI.End();
    }

    void SceneDrawSubmission::PrepareDirectionalShadows(const RenderScene& scene, const RenderCamera& camera,
        const VisiblePrimitiveList& visible, const Ant::Scene::DirectionalShadowSettings& settings,
        IRHIDevice* lightingDevice, VirtualShadowMap* virtualShadows,
        const SceneLightingOptions& lightingOptions, const VirtualSceneFrame* virtualResources,
        std::uint32_t shadowUpdatesAvailable, std::uint64_t frameNumber, double worldTimeSeconds,
        const RenderGraphBuilder* trace)
    {
        const auto& light = m_Light;
        const auto origin = camera.m_WorldTransform.GetLocation();
        const auto renderToWorld = Matrix4x4::Translation(origin);
        const auto worldToRender = Matrix4x4::Translation(-origin);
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
        const bool useVirtualShadows = lightingDevice && virtualShadows && lightingOptions.m_bEnableVirtualShadowMaps;
        const auto viewDepth = [&](Vector3 point) { return m_View.m_ViewMatrix.TransformPoint(point).Z(); };
        auto nearFrustumCorners = frustumCorners;
        if (useVirtualShadows && clip)
        {
            for (std::size_t i = 4; i < nearFrustumCorners.size(); ++i)
            {
                const auto near = frustumCorners[i - 4];
                const auto far = frustumCorners[i];
                const double start = viewDepth(near), end = viewDepth(far);
                if (end > VirtualShadowNearViewDistance && end > start)
                    nearFrustumCorners[i] = near + (far - near) *
                        std::clamp((VirtualShadowNearViewDistance - start) / (end - start), 0.0, 1.0);
            }
        }
        LightBounds receivers;
        std::vector<VirtualShadowReceiver> virtualReceivers;
        if (useVirtualShadows)
            virtualReceivers.reserve(visible.m_Ids.size());
        bool hasDistantReceivers = false;
        for (const auto id : visible.m_Ids)
        {
            const auto bounds = scene.FindPrimitive(id)->m_WorldBounds.ToBox();
            const auto lo = bounds.Min() - origin;
            const auto hi = bounds.Max() - origin;
            const auto corners = BoxCorners(lo, hi);
            const auto boxDistance = [&](Vector3 p) {
                return std::array{p.X() - lo.X(), hi.X() - p.X(), p.Y() - lo.Y(),
                                  hi.Y() - p.Y(), p.Z() - lo.Z(), hi.Z() - p.Z()};
            };
            LightBounds primitiveReceivers;
            double firstDepth = LightBounds::Infinity;
            double lastDepth = -LightBounds::Infinity;
            const auto includeReceiver = [&](Vector3 p) {
                const auto lightPosition = lightView.TransformVector(p);
                receivers.Include(lightPosition);
                if (useVirtualShadows)
                {
                    primitiveReceivers.Include(lightPosition);
                    const double distance = viewDepth(p);
                    firstDepth = std::min(firstDepth, distance);
                    lastDepth = std::max(lastDepth, distance);
                }
            };
            if (clip)
            {
                // A box/frustum intersection has original vertices and edge/face cuts.
                if (ClipEdges(corners, frustumDistance, includeReceiver) == ClipResult::Partial)
                    ClipEdges(frustumCorners, boxDistance, includeReceiver);
            }
            else
            {
                for (const auto point : corners)
                    includeReceiver(point);
            }
            if (!useVirtualShadows || !std::isfinite(firstDepth))
                continue;
            if (lastDepth <= VirtualShadowNearViewDistance)
            {
                virtualReceivers.push_back({primitiveReceivers.m_Min, primitiveReceivers.m_Max, firstDepth});
                continue;
            }
            hasDistantReceivers = true;
            if (firstDepth > VirtualShadowNearViewDistance)
                continue;
            LightBounds localReceivers;
            const auto includeLocal = [&](Vector3 p) {
                if (viewDepth(p) <= VirtualShadowNearViewDistance + 1e-6)
                    localReceivers.Include(lightView.TransformVector(p));
            };
            if (clip)
            {
                const auto clipped = ClipEdges(corners, [&](Vector3 p) {
                    const auto distances = frustumDistance(p);
                    return std::array{distances[0], distances[1], distances[2], distances[3], distances[4], distances[5],
                        VirtualShadowNearViewDistance - viewDepth(p)};
                }, includeLocal);
                if (clipped == ClipResult::Partial)
                    ClipEdges(nearFrustumCorners, boxDistance, includeLocal);
            }
            else
                ClipEdges(corners, [&](Vector3 p) { return std::array{VirtualShadowNearViewDistance - viewDepth(p)}; }, includeLocal);
            if (std::isfinite(localReceivers.m_Min.X()))
                virtualReceivers.push_back({localReceivers.m_Min, localReceivers.m_Max, firstDepth});
        }
        if (!std::isfinite(receivers.m_Min.X()))
            return;

        const auto center = (receivers.m_Min + receivers.m_Max) * 0.5;
        const auto span = receivers.m_Max - receivers.m_Min;
        const double depthPadding = std::max(0.05f, settings.m_NormalBias);
        const double receiverDepth = span.Z() + 2.0 * depthPadding;
        m_Light.m_bShadowEnabled = true;
        m_Light.m_ShadowNormalBias = settings.m_NormalBias;
        m_Light.m_ShadowConstantBias = settings.m_ConstantBias;
        m_Light.m_ShadowSlopeBias = settings.m_SlopeBias;
        constexpr float radiansPerDegree = 0.01745329252f;
        m_Light.m_SunShadowAngularTangent = std::tan(radiansPerDegree *
            std::clamp(lightingOptions.m_SunShadowAngularRadiusDegrees, 0.0f, 5.0f));
        m_ShadowResolution = static_cast<std::uint32_t>(settings.m_Resolution);
        if (useVirtualShadows)
        {
            const Vector3 viewForward{m_View.m_ViewMatrix.At(0, 2), m_View.m_ViewMatrix.At(1, 2), m_View.m_ViewMatrix.At(2, 2)};
            if (virtualResources)
            {
                auto feedback = trace ? trace->Trace("Prepare.FinishFeedback") : RenderCpuScope(nullptr, {});
                virtualResources->ResolveFeedback();
            }
            auto pages = trace ? trace->Trace("Prepare.ShadowPages") : RenderCpuScope(nullptr, {});
            m_VirtualShadow = virtualShadows->Prepare(*lightingDevice, scene, lightView, origin,
                receivers.m_Min, receivers.m_Max, virtualReceivers, viewForward.Normalized(), hasDistantReceivers,
                m_ShadowResolution, lightingOptions.m_VirtualShadowPhysicalPages,
                virtualResources, shadowUpdatesAvailable, frameNumber,
                lightingOptions.m_VirtualShadowUpdatesPerFrame != 0, m_Light, m_Stats.m_VirtualShadow,
                m_View.m_WindTravel, worldTimeSeconds);
            if (m_VirtualShadow)
            {
                m_VirtualShadowCasters.resize(m_VirtualShadow->m_Tiles.size());
                for (std::size_t i = 0; i < m_VirtualShadowCasters.size(); ++i)
                    for (const auto id : m_VirtualShadow->m_Tiles[i].m_Casters)
                        AddShadowPackets(m_VirtualShadowCasters[i], *scene.FindPrimitive(id), worldToRender);
                if (!m_Stats.m_VirtualShadow.m_FallbackPages && !m_Stats.m_VirtualShadow.m_TransitioningPages)
                {
                    m_Light.m_bHasCoarseShadow = false;
                    m_ShadowResolution = 0;
                    return;
                }
            }
            if (m_Stats.m_VirtualShadow.m_FallbackPages || m_Stats.m_VirtualShadow.m_TransitioningPages)
            {
                m_ShadowResolution = std::min(m_ShadowResolution, 512u);
                m_Stats.m_VirtualShadow.m_CoarseFallbackResolution = m_ShadowResolution;
                m_Stats.m_VirtualShadow.m_CoarseFallbackBytes =
                    static_cast<std::uint64_t>(m_ShadowResolution) * m_ShadowResolution * sizeof(float);
            }
        }

        const double normalPadding = 2.0 * settings.m_NormalBias;
        Vector2 extent{(std::max(0.1, span.X()) + normalPadding) * 1.08,
            (std::max(0.1, span.Y()) + normalPadding) * 1.08};
        const bool stableCoarse = m_VirtualShadow && lightingOptions.m_VirtualShadowUpdatesPerFrame != 0;
        if (stableCoarse)
            extent = m_VirtualShadow->FitCoarseExtent(extent);
        const double width = extent.X(), height = extent.Y();
        const auto lightOrigin = lightView.TransformVector(origin);
        const auto snap = [resolution = m_ShadowResolution](double value, double worldOffset, double size) {
            const double texel = size / static_cast<double>(resolution);
            return std::round((value + worldOffset) / texel) * texel - worldOffset;
        };
        const double x = snap(center.X(), lightOrigin.X(), width);
        const double y = snap(center.Y(), lightOrigin.Y(), height);
        double nearZ = receivers.m_Min.Z();
        m_Casters.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            if (!HasShadowCastingSurface(primitive))
                return;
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
            AddShadowPackets(m_Casters, primitive, worldToRender);
        });
        nearZ -= depthPadding;
        double depth = receivers.m_Max.Z() - nearZ + depthPadding;
        double biasReferenceDepth = receiverDepth;
        if (stableCoarse)
        {
            // Fine and coarse samples use the same world-space depth and bias.
            // Changes to the clipped receiver bounds cannot change contact bias.
            const auto worldDepth = m_VirtualShadow->GetWorldDepthRange();
            nearZ = worldDepth.X() - lightOrigin.Z();
            depth = worldDepth.Y() - worldDepth.X();
            biasReferenceDepth = m_VirtualShadow->GetBiasReferenceDepth();
        }
        const float biasScale = static_cast<float>(biasReferenceDepth / depth);
        m_Light.m_WorldToShadowClip =
            lightView * Matrix4x4::Translation({-x, -y, -nearZ}) *
            Matrix4x4::OrthographicLH(width, height, 0.0, depth);
        // Extending the caster range must not increase receiver bias in world units.
        m_Light.m_ShadowConstantBias = settings.m_ConstantBias * biasScale;
        m_Light.m_ShadowSlopeBias = settings.m_SlopeBias * biasScale;
    }

    void SceneDrawSubmission::PrepareStationaryDepth(IRHIDevice& device,Ant::SharedPtr<StationaryDepth>& cache,
        std::array<std::uint64_t,5> revisions,std::uint64_t frame)
    {
        // Cache only the coarse directional fallback of a virtual-shadow view.
        // Fine pages, local shadows, lighting and virtual feedback keep their own
        // schedules. Animation and editing opt out at the view boundary.
        if(!m_ShadowResolution || m_Casters.empty() || !m_VirtualShadow || !frame || !device.SupportsSceneLightingCaches())
            return;
        if(!cache || cache->texture->GetDesc().m_Width!=m_ShadowResolution)
        {
            auto slot=Ant::MakeShared<StationaryDepth>();
            slot->texture=device.CreateTexture({
                .m_Width=m_ShadowResolution,.m_Height=m_ShadowResolution,.m_Format=Format::D32Float,
                .m_Usage=TextureUsage::DepthStencil|TextureUsage::ShaderResource,
                .m_DebugName="DirectionalShadowDepth"});
            if(!slot->texture) return;
            cache=std::move(slot);
        }
        // Compare the complete ordered depth packet state, not a screen-space
        // heuristic. Store no mesh or texture references in the persistent key.
        auto key=Ant::MakeShared<StationaryDepth::Key>();
        key->reserve(m_Casters.size()*26+32);
        key->insert(key->end(),revisions.begin(),revisions.end());
        const auto pointer=[&](const auto* item) {key->push_back(reinterpret_cast<std::uintptr_t>(item));};
        const auto scalar=[&](float value) {key->push_back(std::bit_cast<std::uint32_t>(value));};
        const auto matrix=[&](const Matrix4x4& value){
            for(int i=0;i<4;++i)
                for(int j=0;j<4;++j)
                    scalar(static_cast<float>(value.At(i,j)));
        };
        const auto residency=[&](const auto& virtualAsset) {
            pointer(virtualAsset.Get());
            key->push_back(virtualAsset && m_VirtualRendering?
                m_VirtualRendering->GetShadowResidencyRevision(*virtualAsset):0);
        };
        matrix(m_Light.m_WorldToShadowClip);
        scalar(m_View.m_WindTravel);
        scalar(m_View.m_WindPhase);
        scalar(m_View.m_FlutterPhase);
        key->push_back(m_Casters.size());
        for(const auto& row:m_Casters)
        {
            pointer(row.m_Mesh.Get());
            pointer(row.m_SkinPalette.Get());
            pointer(row.m_MaskMaterial.Get());
            key->push_back(row.m_FirstIndex);
            key->push_back(row.m_IndexCount);
            key->push_back(row.m_Section);
            key->push_back(row.m_VirtualDraw.UsesGeometry());
            matrix(row.m_LocalToRender);
            residency(row.m_VirtualGeometry);
            if(row.m_MaskMaterial)
            {
                const auto& binding=row.m_MaskMaterial->GetBinding();
                pointer(binding.m_BaseColor.m_View);
                scalar(binding.m_AlphaCutoff);
                scalar(row.m_MaskMaterial->GetBaseColor().A());
                residency(row.m_VirtualTextures.front());
                const auto& texture=row.m_VirtualDraw.m_Textures.front();
                pointer(texture.m_Atlas);
                pointer(texture.m_PageTable);
            }
        }
        m_StationaryDepth=cache;
        m_DepthFrame=frame;
        m_Stats.m_StationaryDepthEligible=true;
        m_Stats.m_StationaryDepthCasters=m_Casters.size();
        // Only a successful graphics submission can publish the matching key.
        // A skipped view, reconfiguration or interrupted graph forces a redraw.
        if(cache->lastFrame+1==frame && cache->key && *cache->key==*key &&
            cache->texture->GetCurrentAccess()==ResourceAccess::ShaderResource)
        {
            m_Stats.m_StationaryDepthReused=true;
            m_DepthKey=cache->key;
        }
        else
        {
            cache->key.Reset();
            m_DepthKey=std::move(key);
        }
    }

    void SceneDrawSubmission::DisplayShadowMap(Ant::SharedPtr<StaticMeshRenderResource> triangle)
    {
        m_Visible.clear();
        m_Visible.emplace_back().m_Mesh = std::move(triangle);
        m_View = ViewUniformData{};
    }

    void SceneDrawSubmission::SetOutput(Ant::SharedPtr<const SceneEnvironmentTexture> environment,
                                        bool hdr, float exposure, const DaylightSettings* daylight)
    {
        m_Environment = std::move(environment);
        m_Light.m_bHasEnvironmentMap = static_cast<bool>(m_Environment);
        m_Light.m_bHasHdrEnvironment = m_Environment &&
            m_Environment->m_Texture->GetDesc().m_Format == Format::R16G16B16A16Float;
        if (m_Light.m_bHasHdrEnvironment)
        {
            const auto tint = daylight ? daylight->m_EnvironmentTint : LinearColor(1, 1, 1, 1);
            const auto multiplier = daylight ? daylight->m_EnvironmentIntensity : 1.0f;
            const auto yaw = daylight ? daylight->m_EnvironmentYawDegrees : 0.0f;
            m_Light.m_HdrEnvironmentTintAndIntensity = {tint.R(), tint.G(), tint.B(), m_Light.m_AmbientIntensity * multiplier};
            m_Light.m_EnvironmentYawTurns = yaw / 360.0f;
        }
        m_Light.m_bOutputLinearHdr = hdr;
        m_Exposure = exposure;
    }

    void SceneDrawSubmission::SetDaylightSky(Ant::SharedPtr<const DaylightSky> sky, const DaylightSettings& settings)
    {
        m_DaylightSky = std::move(sky);
        m_DaylightSkyConstants = BuildDaylightSkyConstants(m_View.m_ViewProjectionMatrix, settings);
        if (m_Light.m_bHasHdrEnvironment)
        {
            m_DaylightSkyConstants.m_ZenithAndIntensity = m_Light.m_HdrEnvironmentTintAndIntensity;
            m_DaylightSkyConstants.m_Ground[3] = m_Light.m_EnvironmentYawTurns;
            m_DaylightSkyConstants.m_SunColor[3] = m_Light.m_ReflectionExtentAndCount[3];
        }
    }

    void SceneDrawSubmission::SetLocalLightBuffer(Ant::SharedPtr<const SceneLocalLightBuffer> buffer, SceneLocalLightStats stats)
    {
        m_LocalLightBuffer = std::move(buffer);
        m_Stats.m_LocalLights = stats;
    }

    void SceneDrawSubmission::DrawDirect(IRHIGraphicsEncoder& encoder)
    {
        if (m_LocalLightBuffer)
            encoder.SetSceneLightingBinding({.m_LocalLights = m_LocalLightBuffer->m_Buffer.Get()});
        DrawBase(encoder);
        DrawThinGlass(encoder);
        if (m_LocalLightBuffer)
            encoder.SetSceneLightingBinding({});
    }

    void SceneDrawSubmission::DrawBase(IRHIGraphicsEncoder& encoder)
    {
        m_Stats.m_InstancedSurfaceDraws = 0;
        m_Stats.m_InstancedSurfaceObjects = 0;
        m_Stats.m_DrawCount = 0;
        m_Stats.m_SurfaceTriangles = 0;
        m_Stats.m_UniformUploadBytes = 0;
        DrawSurfacePackets(encoder, m_Visible, m_Light);
    }

    RenderMesh SceneDrawSubmission::GetSurfaceMesh(const BasePacket& packet)
    {
        auto mesh = packet.m_Mesh->GetRenderMesh();
        if (packet.m_IndexCount != 0)
        {
            mesh.m_StartIndex = packet.m_FirstIndex;
            mesh.m_IndexCount = packet.m_IndexCount;
        }
        mesh.m_SkinPalette = packet.m_SkinPalette.Get();
        return mesh;
    }

    MaterialBinding SceneDrawSubmission::GetCameraDepthMaterial(const BasePacket& packet)
    {
        const auto source = packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{};
        MaterialBinding binding;
        binding.m_bDoubleSided = source.m_bDoubleSided;
        if (!(source.m_AlphaCutoff < 0.0f))
        {
            binding.m_AlphaCutoff = source.m_AlphaCutoff;
            binding.m_DiffuseWrap = source.m_DiffuseWrap;
            binding.m_BaseColor = source.m_BaseColor;
            binding.m_Flags = source.m_Flags & MaterialBindingFlags::HasAlbedoTexture;
            binding.m_VirtualTextures.front() = packet.m_VirtualDraw.m_Textures.front();
            binding.m_VirtualTextures.front().m_Feedback = nullptr;
        }
        return binding;
    }

    void SceneDrawSubmission::DrawCameraDepth(IRHIGraphicsEncoder& encoder)
    {
        encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
        MeshUniformData uniform;
        uniform.m_View = m_View.ToRHI();
        for (std::size_t i = 0; i < m_Visible.size(); ++i)
        {
            const auto& packet = m_Visible[i];
            auto mesh = GetSurfaceMesh(packet);
            if (!mesh.IsValid())
                continue;
            const auto binding = GetCameraDepthMaterial(packet);
            // Camera depth does not depend on the opaque surface's BRDF.
            // Masked, double-sided and noncontiguous indirect ranges stay separate.
            std::uint32_t sections = 1;
            if (binding.m_AlphaCutoff < 0.0f)
            {
                while (i + 1 < m_Visible.size())
                {
                    const auto& next = m_Visible[i + 1];
                    if (next.m_Primitive.m_PrimitiveIndex != packet.m_Primitive.m_PrimitiveIndex ||
                        next.m_Mesh.Get() != packet.m_Mesh.Get() ||
                        next.m_FirstIndex != mesh.m_StartIndex + mesh.m_IndexCount || !next.m_IndexCount ||
                        (next.m_VirtualDraw.UsesGeometry() != packet.m_VirtualDraw.UsesGeometry()) ||
                        (packet.m_VirtualDraw.UsesGeometry() && !m_VirtualRendering->CanCombineDepth(
                            packet.m_VirtualDraw, next.m_VirtualDraw, sections)))
                        break;
                    const auto nextBinding = GetCameraDepthMaterial(next);
                    if (!(nextBinding.m_AlphaCutoff < 0.0f) || nextBinding.m_bDoubleSided != binding.m_bDoubleSided)
                        break;
                    mesh.m_IndexCount += next.m_IndexCount;
                    ++sections;
                    ++i;
                }
            }
            CopyDepthMatrix(packet.m_Primitive.m_LocalToWorld, uniform.m_Primitive.m_LocalToWorld);
            uniform.m_Primitive.m_MaterialBaseColor[3] = packet.m_Material ? packet.m_Material->GetBaseColor().A() : 1.0f;
            encoder.SetMeshUniformData(uniform);
            encoder.SetMaterialBinding(binding);
            if (m_VirtualRendering && packet.m_VirtualDraw.UsesGeometry())
                m_VirtualRendering->DrawGeometry(encoder, packet.m_VirtualDraw, mesh, sections);
            else
                encoder.DrawMesh(mesh.ToDrawMeshDesc());
        }
    }

    void SceneDrawSubmission::DrawThinGlass(IRHIGraphicsEncoder& encoder, bool opaqueRadiance)
    {
        if (m_Transparent.empty())
            return;
        const auto opaqueDraws = m_Stats.m_DrawCount;
        auto lighting = m_Light;
        lighting.m_bOpaqueRadiance = opaqueRadiance;
        DrawSurfacePackets(encoder, m_Transparent, lighting);
        m_Stats.m_ThinGlassDrawCount = m_Stats.m_DrawCount - opaqueDraws;
    }

    void SceneDrawSubmission::GroupSurfaceInstances(std::span<const BasePacket> packets)
    {
        m_Groups.clear();
        if (!m_bMeshInstancing || packets.size() < 2 || packets.data() != m_Visible.data()) return;
        m_Groups.resize(packets.size());
        const auto capacity = std::bit_ceil(packets.size() * 2);
        m_GroupHeads.assign(capacity, packets.size());
        const auto compatible = [](const BasePacket& a, const BasePacket& b) {
            if (a.m_Mesh.Get() != b.m_Mesh.Get() || a.m_Material.Get() != b.m_Material.Get() ||
                a.m_FirstIndex != b.m_FirstIndex || a.m_IndexCount != b.m_IndexCount ||
                a.m_Primitive.m_Flags != b.m_Primitive.m_Flags) return false;
            for (std::size_t i = 0; i < a.m_VirtualDraw.m_Textures.size(); ++i)
            {
                const auto& t = a.m_VirtualDraw.m_Textures[i];
                const auto& u = b.m_VirtualDraw.m_Textures[i];
                if (t.m_Atlas != u.m_Atlas || t.m_PageTable != u.m_PageTable || t.m_Feedback != u.m_Feedback ||
                    t.m_FeedbackFirstWord != u.m_FeedbackFirstWord || t.m_FeedbackWordCount != u.m_FeedbackWordCount)
                    return false;
            }
            return true;
        };
        // Only group the final forward/gbuffer submission. The original packet order and
        // primitive IDs stay intact for motion vectors, shadows, picking and depth ranges.
        // Virtual geometry has its own per-object indirect arguments and cannot join a batch.
        for (std::size_t i = 0; i < packets.size(); ++i)
        {
            const auto& packet = packets[i];
            if (packet.m_SkinPalette || packet.m_VirtualDraw.UsesGeometry() ||
                (packet.m_Material && packet.m_Material->GetBinding().m_bThinGlass)) continue;
            const auto key = (reinterpret_cast<std::uintptr_t>(packet.m_Mesh.Get()) >> 4) ^
                (reinterpret_cast<std::uintptr_t>(packet.m_Material.Get()) >> 5) ^
                (std::size_t(packet.m_FirstIndex) * 2654435761u);
            auto slot = key & (capacity - 1);
            while (m_GroupHeads[slot] != packets.size() && !compatible(packets[m_GroupHeads[slot]], packet))
                slot = (slot + 1) & (capacity - 1);
            auto& head = m_GroupHeads[slot];
            if (head == packets.size() || m_Groups[head].m_Count == MaxMeshInstances)
            {
                head = i;
                m_Groups[head].m_Last = i;
                continue;
            }
            auto& group = m_Groups[head];
            m_Groups[group.m_Last].m_Next = i;
            group.m_Last = i;
            ++group.m_Count;
            m_Groups[i].m_Count = 0;
        }
    }

    void SceneDrawSubmission::DrawSurfacePackets(IRHIGraphicsEncoder& encoder, std::span<const BasePacket> packets,
        const ForwardLightUniformData& lighting)
    {
        if (m_Environment)
            encoder.SetEnvironmentMap(m_Environment->m_Texture->GetDefaultShaderResourceView());
        const BasePassProcessor processor;
        MeshUniformData uniforms;
        uniforms.m_View = m_View.ToRHI();
        uniforms.m_ForwardLight = lighting.ToRHI();
        GroupSurfaceInstances(packets);
        MeshInstanceTransforms instances{};
        for (std::size_t i = 0; i < packets.size(); ++i)
        {
            const auto count = m_Groups.empty() ? 1u : m_Groups[i].m_Count;
            if (count == 0) continue;
            const auto& packet = packets[i];
            auto binding =
                packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{};
            binding.m_VirtualTextures = packet.m_VirtualDraw.m_Textures;
            const MeshMaterialData material{.m_BaseColor = packet.m_Material
                                                               ? packet.m_Material->GetBaseColor()
                                                               : LinearColor(1, 1, 1, 1),
                                            .m_Binding = binding,
                                            .m_Flags = static_cast<std::uint32_t>(binding.m_Flags)};
            const auto mesh = GetSurfaceMesh(packet);
            const MeshBatch batch{.m_Mesh = &mesh,
                                  .m_PrimitiveUniformData = &packet.m_Primitive,
                                  .m_Material = &material,
                                  .m_PassFlags = MeshPassFlags::BasePass};
            const bool virtualGeometry = m_VirtualRendering && packet.m_VirtualDraw.UsesGeometry();
            m_Stats.m_RefractivePackets += binding.m_bThinGlass && binding.m_GlassThickness > 0;
            m_Stats.m_VaporPackets += binding.m_bThinGlass && binding.m_VaporDensity > 0;
            m_Stats.m_RipplePackets += binding.m_SurfaceRipple > 0;
            if (processor.BindPrepared(encoder, uniforms, batch))
            {
                if (virtualGeometry)
                {
                    m_Stats.m_DrawCount += m_VirtualRendering->DrawGeometry(encoder, packet.m_VirtualDraw, mesh);
                }
                else
                {
                    auto desc = mesh.ToDrawMeshDesc();
                    if (count > 1)
                    {
                        std::size_t index = i;
                        for (std::uint32_t j = 0; j < count; ++j)
                        {
                            const auto& primitive = packets[index].m_Primitive;
                            CopyDepthMatrix(primitive.m_LocalToWorld, instances.m_LocalToWorld[j]);
                            CopyDepthMatrix(primitive.m_NormalToWorld, instances.m_NormalToWorld[j]);
                            index = m_Groups[index].m_Next;
                        }
                        desc.m_Instances = &instances;
                        desc.m_InstanceCount = count;
                        ++m_Stats.m_InstancedSurfaceDraws;
                        m_Stats.m_InstancedSurfaceObjects += count;
                        m_Stats.m_UniformUploadBytes += sizeof(instances);
                    }
                    encoder.DrawMesh(desc);
                    ++m_Stats.m_DrawCount;
                    m_Stats.m_SurfaceTriangles += std::uint64_t(mesh.m_IndexCount / 3) * count;
                }
                m_Stats.m_UniformUploadBytes += sizeof(MeshUniformData);
                if (mesh.m_SkinPalette)
                    m_Stats.m_UniformUploadBytes += sizeof(*mesh.m_SkinPalette);
            }
        }
    }

    void SceneDrawSubmission::SetVirtualRendering(std::shared_ptr<VirtualSceneFrame> frame, bool trimResident)
    {
        m_VirtualRendering = std::move(frame);
        const VirtualGeometrySelection mainView{m_Radiance ? m_Radiance->m_ViewProjection : m_View.m_ViewProjectionMatrix, m_View.m_ViewportWidth, m_View.m_ViewportHeight};
        for (auto& packet : m_Visible)
            packet.m_VirtualDraw = m_VirtualRendering->Use(packet.m_VirtualTextures,
                packet.m_Material ? packet.m_Material->GetBinding() : MaterialBinding{},
                packet.m_VirtualGeometry, packet.m_Section, packet.m_Primitive.m_LocalToWorld, mainView);
        const auto prepareShadow = [&](std::vector<ShadowPacket>& casters, const VirtualGeometrySelection& view) {
            for (auto& caster : casters)
                caster.m_VirtualDraw = m_VirtualRendering->Use(caster.m_VirtualTextures,
                    caster.m_MaskMaterial ? caster.m_MaskMaterial->GetBinding() : MaterialBinding{},
                    caster.m_VirtualGeometry, caster.m_Section, caster.m_LocalToRender, view);
        };
        if (m_ShadowResolution)
        {
            const auto resolution = static_cast<float>(m_ShadowResolution);
            prepareShadow(m_Casters, {m_Light.m_WorldToShadowClip, resolution, resolution, true});
        }
        if (m_VirtualShadow)
            for (std::size_t i = 0; i < m_VirtualShadow->m_Tiles.size(); ++i)
            {
                const auto& tile = m_VirtualShadow->m_Tiles[i];
                prepareShadow(m_VirtualShadowCasters[i],
                    {tile.m_RenderToClip, tile.m_Viewport.m_Width, tile.m_Viewport.m_Height, true});
            }
        if (trimResident && m_LocalShadow)
        {
            std::vector<VirtualSceneFrame::IndexRange> ranges;
            std::vector<ShadowPacket> filtered;
            for (std::size_t face = 0; face < m_LocalCasters.size(); ++face)
            {
                const auto& tile = m_LocalShadow->m_Tiles[face];
                auto& packets = m_LocalCasters[face];
                if (tile.m_bMovingLayer || packets.empty()) continue;
                filtered.clear();
                filtered.reserve(packets.size());
                for (auto& packet : packets)
                {
                    const auto count = packet.m_IndexCount ? packet.m_IndexCount : packet.m_Mesh->GetRenderMesh().m_IndexCount;
                    if (!packet.m_VirtualGeometry || packet.m_SkinPalette || count < 512u * 3 ||
                        !m_VirtualRendering->ResidentShadowRanges(*packet.m_VirtualGeometry, packet.m_Section,
                            packet.m_FirstIndex, count, packet.m_LocalToRender, tile.m_RenderToClip, ranges))
                    {
                        filtered.push_back(std::move(packet));
                        continue;
                    }
                    std::uint32_t kept = 0;
                    for (const auto range : ranges)
                    {
                        auto& draw = filtered.emplace_back(packet);
                        draw.m_FirstIndex = range.m_First;
                        draw.m_IndexCount = range.m_Count;
                        kept += range.m_Count;
                    }
                    m_Stats.m_ShadowRejectedTriangles += (count - kept) / 3;
                }
                packets.swap(filtered);
            }
        }
    }

    namespace
    {
        void AddPipelineVariant(std::vector<MeshPipelinePrecacheDesc>& variants, MeshPipelinePrecacheDesc desc)
        {
            if (std::ranges::find(variants, desc) == variants.end())
                variants.push_back(desc);
        }
    }

    void ScenePipelineVariants::AddSurface(MaterialPipelineFeatures material, bool skinned, bool instanced)
    {
        MeshPipelinePrecacheDesc desc{.m_bSkinned = skinned, .m_bTextured = material.m_bTextured,
            .m_bDoubleSided = material.m_bDoubleSided, .m_bThinGlass = material.m_bThinGlass,
            .m_bAlphaMasked = material.m_bAlphaMasked, .m_bExtendedSurface = material.m_bExtendedSurface,
            .m_bInstanced = instanced};
        AddPipelineVariant(m_Surface, desc);
        // Feedback descriptors may be exhausted, leaving the physical texture tail.
        if (material.m_bVirtualTexture && !material.m_bThinGlass)
        {
            desc.m_bVirtualTexture = true;
            AddPipelineVariant(m_Surface, desc);
        }
    }

    void ScenePipelineVariants::AddDepth(MaterialPipelineFeatures material, bool skinned, bool cameraDepth)
    {
        if (material.m_bThinGlass)
            return;
        MeshPipelinePrecacheDesc desc{.m_DepthFormat = Format::D32Float, .m_bSkinned = skinned,
            .m_bTextured = material.m_bAlphaMasked && material.m_bAlbedo,
            .m_bDoubleSided = material.m_bDoubleSided || (!cameraDepth && !material.m_bAlphaMasked),
            .m_bAlphaMasked = material.m_bAlphaMasked, .m_bCameraDepth = cameraDepth};
        AddPipelineVariant(m_Depth, desc);
        if (desc.m_bTextured && material.m_bVirtualAlbedo)
        {
            desc.m_bVirtualTexture = true;
            AddPipelineVariant(m_Depth, desc);
        }
    }

    bool ScenePipelineVariants::HasThinGlass() const noexcept
    {
        return std::ranges::any_of(m_Surface, &MeshPipelinePrecacheDesc::m_bThinGlass);
    }

    std::vector<MeshPipelinePrecacheDesc> ScenePipelineVariants::Describe(Format outputFormat, Format depthFormat,
        bool hdr, bool canRenderHdr) const
    {
        std::vector<MeshPipelinePrecacheDesc> result;
        result.reserve(2 * m_Surface.size() + m_Depth.size());
        const bool prepass = std::ranges::any_of(m_Depth, &MeshPipelinePrecacheDesc::m_bCameraDepth);
        for (auto desc : m_Surface)
        {
            desc.m_DepthFormat = depthFormat;
            if (canRenderHdr)
            {
                desc.m_ColorFormat = Format::R16G16B16A16Float;
                result.push_back(desc);
                // The AO pass supplies the HDR depth attachment. Debug views
                // without AO still use the caller's depth format.
                if (prepass && (depthFormat != Format::D32Float ||
                    (!desc.m_bThinGlass && !(desc.m_bAlphaMasked && desc.m_bVirtualTexture))))
                {
                    auto shared = desc;
                    shared.m_DepthFormat = Format::D32Float;
                    shared.m_bPrepassedDepth = !shared.m_bThinGlass && !(shared.m_bAlphaMasked && shared.m_bVirtualTexture);
                    result.push_back(shared);
                }
            }
            if (!hdr && (!canRenderHdr || !desc.m_bThinGlass))
            {
                desc.m_ColorFormat = outputFormat;
                result.push_back(desc);
            }
        }
        for (const auto& desc : m_Depth)
            if (!desc.m_bCameraDepth || canRenderHdr)
                result.push_back(desc);
        return result;
    }

    void SceneDrawSubmission::CollectPipelineVariants(ScenePipelineVariants& variants, const RenderScene& scene,
        bool shadows, bool virtualTextures, bool cameraDepth,const FutureTextureSlots* future)
    {
        const auto predicted=[future](const auto& material,std::size_t slot) {
            if(!future || !material) return false;
            const auto it=future->find(material.Get());
            return it!=future->end() && it->second[slot];
        };
        const auto addSurface = [&](const auto& material, const VirtualTextureSources& sources, bool skinned,
                                    bool repeated) {
            const auto binding = material ? material->GetBinding() : MaterialBinding{};
            const bool albedo = binding.m_BaseColor.m_View != nullptr;
            const bool normal = binding.m_Normal.m_View != nullptr;
            const bool orm = binding.m_Orm.m_View != nullptr;
            const MaterialPipelineFeatures features{.m_bTextured = albedo || normal || orm, .m_bAlbedo = albedo,
                .m_bVirtualTexture = virtualTextures && ((albedo && (sources[0] || predicted(material,0))) ||
                    (normal && (sources[1] || predicted(material,1))) || (orm && (sources[2] || predicted(material,2)))),
                .m_bVirtualAlbedo = virtualTextures && albedo && (sources[0] || predicted(material,0)),
                .m_bDoubleSided = binding.m_bDoubleSided,
                .m_bThinGlass = binding.m_bThinGlass, .m_bAlphaMasked = !(binding.m_AlphaCutoff < 0.0f),
                .m_bExtendedSurface = RequiresExtendedSurface(binding)};
            variants.AddSurface(features, skinned);
            if (repeated && !features.m_bThinGlass) variants.AddSurface(features, false, true);
            if (cameraDepth)
                variants.AddDepth(features, skinned, true);
        };
        std::vector<ShadowPacket> shadowPackets;
        std::unordered_set<const StaticMeshRenderResource*> seen;
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            if (!primitive.m_StaticMesh || !primitive.m_Resource)
                return;
            const bool skinned = static_cast<bool>(primitive.m_SkinPalette);
            const bool repeated = !skinned && !seen.insert(primitive.m_Resource.Get()).second;
            if (primitive.m_StaticMesh->GetSections().empty())
                addSurface(primitive.m_MaterialResource, primitive.GetVirtualTextures(), skinned, repeated);
            else
                for (std::size_t i = 0; i < primitive.m_SectionMaterials.size(); ++i)
                    addSurface(primitive.m_SectionMaterials[i], primitive.GetSectionVirtualTextures(i), skinned, repeated);
            if (!shadows)
                return;
            shadowPackets.clear();
            AddShadowPackets(shadowPackets, primitive, Matrix4x4::Identity());
            for (const auto& packet : shadowPackets)
            {
                const auto binding = packet.m_MaskMaterial ? packet.m_MaskMaterial->GetBinding() : MaterialBinding{};
                variants.AddDepth({.m_bAlbedo = binding.m_BaseColor.m_View != nullptr,
                    .m_bVirtualAlbedo = virtualTextures && (packet.m_VirtualTextures.front() || predicted(packet.m_MaskMaterial,0)),
                    .m_bDoubleSided = binding.m_bDoubleSided,
                    .m_bAlphaMasked = static_cast<bool>(packet.m_MaskMaterial)}, skinned, false);
            }
        });
    }

    std::size_t SceneDrawSubmission::PrecachePipelines(IRHICommandList& commands, const RenderScene& scene,
        Format outputFormat, Format depthFormat, bool hdr, bool supportsHdr, bool shadows, bool virtualTextures,
        bool cameraDepth, bool batch, std::future<std::size_t>* pending)
    {
        ScenePipelineVariants variants;
        CollectPipelineVariants(variants, scene, shadows, virtualTextures, cameraDepth);
        std::size_t created = 0;
        const bool canRenderHdr = supportsHdr && (hdr || variants.HasThinGlass());
        const auto meshes=variants.Describe(outputFormat, depthFormat, hdr, canRenderHdr);
        if(batch)
        {
            const auto tonemap=canRenderHdr?outputFormat:Format::Unknown;
            if(pending)
            {
                *pending=commands.BeginMeshPipelineBatch(meshes,tonemap);
                if(pending->valid()) return 0;
            }
            return commands.PrecacheMeshPipelineBatch(meshes,tonemap);
        }
        for (const auto& desc : meshes)
            created += commands.PrecacheMeshPipeline(desc);
        if (canRenderHdr)
            created += commands.PrecacheTonemapPipeline(outputFormat);
        return created;
    }

    void SceneDrawSubmission::AddShadowPackets(
        std::vector<ShadowPacket>& packets, const RenderPrimitive& primitive, const Matrix4x4& worldToRender)
    {
        if (!HasShadowCastingSurface(primitive)) return;
        const auto isMasked = [](const Ant::SharedPtr<MaterialRenderResource>& material) {
            return material && material->GetBinding().m_AlphaCutoff >= 0;
        };
        const auto isGlass = [](const Ant::SharedPtr<MaterialRenderResource>& material) {
            return material && material->GetBinding().m_bThinGlass;
        };
        const auto transform = primitive.m_LocalToWorld * worldToRender;
        const auto& sections = primitive.m_StaticMesh->GetSections();
        if (sections.empty() && isGlass(primitive.m_MaterialResource))
            return;
        const auto needsSection = [&](const auto& material) { return isMasked(material) || isGlass(material); };
        if (sections.empty() || (!primitive.GetVirtualGeometry() &&
            !std::any_of(primitive.m_SectionMaterials.begin(), primitive.m_SectionMaterials.end(), needsSection)))
        {
            const bool masked = sections.empty() && isMasked(primitive.m_MaterialResource);
            packets.push_back({primitive.m_Resource, transform, primitive.m_SkinPalette,
                masked ? primitive.m_MaterialResource : nullptr, 0, 0,
                masked ? VirtualTextureSources{primitive.GetVirtualTextures().front()} : VirtualTextureSources{},
                primitive.GetVirtualGeometry()});
            return;
        }
        const auto packetStart = packets.size();
        for (std::size_t i = 0; i < sections.size(); ++i)
        {
            const auto& section = sections[i];
            const auto& material = primitive.m_SectionMaterials[i];
            if (isGlass(material))
                continue;
            const bool masked = isMasked(material);
            // A mesh containing eyelashes or a window still has long contiguous
            // opaque runs. They use one depth-only binding on each shadow page.
            if (!masked && !primitive.GetVirtualGeometry() && packets.size() > packetStart)
            {
                auto& previous = packets.back();
                if (!previous.m_MaskMaterial && previous.m_FirstIndex + previous.m_IndexCount == section.m_FirstIndex)
                {
                    previous.m_IndexCount += section.m_IndexCount;
                    continue;
                }
            }
            packets.push_back({primitive.m_Resource, transform, primitive.m_SkinPalette,
                masked ? material : nullptr, section.m_FirstIndex, section.m_IndexCount,
                masked ? VirtualTextureSources{primitive.GetSectionVirtualTextures(i).front()} : VirtualTextureSources{},
                primitive.GetVirtualGeometry(), static_cast<std::uint32_t>(i)});
        }
    }

    void SceneDrawSubmission::DrawShadow(IRHIGraphicsEncoder& encoder, const Matrix4x4& renderToShadow,
                                          std::span<const ShadowPacket> packets, bool animateWind)
    {
        MeshUniformData uniform;
        CopyDepthMatrix(renderToShadow, uniform.m_View.m_ViewProjection);
        if (animateWind)
        {
            uniform.m_View.m_ViewportSize[2] = m_View.m_WindTravel;
            uniform.m_View.m_TemporalJitter[2] = m_View.m_WindPhase;
            uniform.m_View.m_TemporalJitter[3] = m_View.m_FlutterPhase;
        }
        encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
        for (std::size_t i = 0; i < packets.size(); ++i)
        {
            const auto& caster = packets[i];
            auto mesh = caster.m_Mesh->GetRenderMesh();
            CopyDepthMatrix(caster.m_LocalToRender, uniform.m_Primitive.m_LocalToWorld);
            mesh.m_SkinPalette = caster.m_SkinPalette.Get();
            if (caster.m_IndexCount)
            {
                mesh.m_StartIndex = caster.m_FirstIndex;
                mesh.m_IndexCount = caster.m_IndexCount;
            }
            std::uint32_t sections = 1;
            if (!caster.m_MaskMaterial && m_VirtualRendering && caster.m_VirtualDraw.UsesGeometry())
            {
                while (i + 1 < packets.size())
                {
                    const auto& next = packets[i + 1];
                    if (next.m_MaskMaterial || next.m_Mesh != caster.m_Mesh || next.m_SkinPalette != caster.m_SkinPalette ||
                        next.m_FirstIndex != mesh.m_StartIndex + mesh.m_IndexCount || !next.m_IndexCount ||
                        !m_VirtualRendering->CanCombineDepth(caster.m_VirtualDraw, next.m_VirtualDraw, sections))
                        break;
                    mesh.m_IndexCount += next.m_IndexCount;
                    ++sections;
                    ++i;
                }
            }
            MaterialBinding binding;
            if (caster.m_MaskMaterial)
            {
                binding = caster.m_MaskMaterial->GetBinding();
                binding.m_Normal = {};
                binding.m_Orm = {};
                binding.m_Flags = binding.m_Flags & MaterialBindingFlags::HasAlbedoTexture;
                binding.m_VirtualTextures = caster.m_VirtualDraw.m_Textures;
                uniform.m_Primitive.m_MaterialBaseColor[3] = caster.m_MaskMaterial->GetBaseColor().A();
            }
            else
            {
                binding.m_bDoubleSided = true;
                uniform.m_Primitive.m_MaterialBaseColor[3] = 1.0f;
            }
            encoder.SetMeshUniformData(uniform);
            encoder.SetMaterialBinding(binding);
            if (m_VirtualRendering && caster.m_VirtualDraw.UsesGeometry())
            {
                m_Stats.m_ShadowDrawCount += m_VirtualRendering->DrawGeometry(encoder, caster.m_VirtualDraw, mesh, sections);
            }
            else
            {
                encoder.DrawMesh(mesh.ToDrawMeshDesc());
                ++m_Stats.m_ShadowDrawCount;
                m_Stats.m_ShadowTriangles += mesh.m_IndexCount / 3;
            }
        }
    }

    namespace
    {
        // Row-vector matrices. Pull the six D3D clip planes through the
        // instance transform, but expand by wind in *world* units before
        // doing so. The cube matrix already includes its PCF guard band.
        struct LocalShadowClip
        {
            struct HalfSpace
            {
                Vector3 m_Normal;
                Vector3 m_Abs;
                double m_Offset;
            };
            std::array<HalfSpace, 6> m_Planes;

            LocalShadowClip(const Matrix4x4& localToRender, const Matrix4x4& renderToClip, double travel)
            {
                const auto localToClip = localToRender * renderToClip;
                for (int face = 0; face < 6; ++face)
                {
                    const auto get = [face](const Matrix4x4& m, int r) {
                        const auto coordinate = m.At(r, face / 2);
                        if (face == 4) return coordinate;
                        return m.At(r, 3) + (face % 2 ? -coordinate : coordinate);
                    };
                    const Vector3 n{get(localToClip, 0), get(localToClip, 1), get(localToClip, 2)};
                    const double padding = (travel + .002) * (std::abs(get(renderToClip, 0)) +
                        std::abs(get(renderToClip, 1)) + std::abs(get(renderToClip, 2)));
                    m_Planes[face] = {n, {std::abs(n.X()), std::abs(n.Y()), std::abs(n.Z())},
                        get(localToClip, 3) + padding};
                }
            }

            bool Outside(const StaticMeshRenderResource::ShadowRange& range) const
            {
                for (const auto& plane : m_Planes)
                    if (plane.m_Normal.Dot(range.m_Center) + plane.m_Offset +
                        plane.m_Abs.Dot(range.m_HalfSize) < 0) return true;
                return false;
            }
        };
    }

    void SceneDrawSubmission::TrimRasterRanges(const RenderScene& scene, const VisiblePrimitiveList& visible)
    {
        // Only tighten ordinary resident draws. GPU-selected VG packets have
        // independent indirect argument ranges. CPU bounds for skinned
        // packets are refitted from the current palette, once for all views.
        constexpr std::uint32_t buildBudget = 32768;
        struct Pose
        {
            const StaticMeshRenderResource* m_Mesh;
            const MeshSkinPalette* m_Palette;
            std::vector<StaticMeshRenderResource::ShadowRange> m_Ranges;
        };
        std::vector<Pose> poses;
        scene.ForEachPrimitive([&](const RenderPrimitive& p) {
            if (!p.m_SkinPalette || p.GetVirtualGeometry() || !p.m_Resource ||
                p.m_Resource->GetRenderMesh().m_IndexCount < 3 * 512) return;
            constexpr auto skinBudget = buildBudget / 2;
            if (m_Stats.m_RasterRangeBuildTriangles < skinBudget)
                m_Stats.m_RasterRangeBuildTriangles += p.m_Resource->PrepareShadowRanges(*p.m_StaticMesh,
                    skinBudget - m_Stats.m_RasterRangeBuildTriangles);
            auto& pose = poses.emplace_back(Pose{p.m_Resource.Get(), p.m_SkinPalette.Get(), {}});
            pose.m_Mesh->PoseShadowRanges(*pose.m_Palette, pose.m_Ranges);
        });
        for (const auto id : visible.m_Ids)
        {
            if (m_Stats.m_RasterRangeBuildTriangles == buildBudget) break;
            const auto* p = scene.FindPrimitive(id);
            if (!p || p->m_SkinPalette || p->GetVirtualGeometry() || !p->m_Resource ||
                p->m_Resource->GetRenderMesh().m_IndexCount < 3 * 512) continue;
            m_Stats.m_RasterRangeBuildTriangles += p->m_Resource->PrepareShadowRanges(
                *p->m_StaticMesh, buildBudget - m_Stats.m_RasterRangeBuildTriangles);
        }

        // The camera keeps one interval per packet. Shadow passes can
        // also reject large interior gaps in skinned packets below.
        const auto trim = [&](auto& packet, const Matrix4x4& transform, const Matrix4x4& clip, std::uint64_t& rejected) {
            if (packet.m_VirtualGeometry) return true;
            auto ranges = packet.m_Mesh->GetShadowRanges();
            if (packet.m_SkinPalette)
            {
                const auto pose = std::ranges::find_if(poses, [&](const auto& p) {
                    return p.m_Mesh == packet.m_Mesh.Get() && p.m_Palette == packet.m_SkinPalette.Get();
                });
                if (pose == poses.end()) return true;
                ranges = pose->m_Ranges;
            }
            if (ranges.empty()) return true;
            const auto start = packet.m_FirstIndex;
            const auto count = packet.m_IndexCount ? packet.m_IndexCount : packet.m_Mesh->GetRenderMesh().m_IndexCount;
            const auto end = start + count;
            const auto lower = [](const auto& range, std::uint32_t offset) { return range.m_FirstIndex < offset; };
            auto first = std::lower_bound(ranges.begin(), ranges.end(), start, lower);
            auto last = std::lower_bound(first, ranges.end(), end, lower);
            if (first == last || first->m_FirstIndex != start ||
                (last-1)->m_FirstIndex + (last-1)->m_IndexCount != end) return true;
            const LocalShadowClip planes(transform, clip, packet.m_SkinPalette ? 0 : m_View.m_WindTravel);
            while (first != last && planes.Outside(*first)) ++first;
            if (first == last)
            {
                rejected += count / 3;
                return false;
            }
            while (last - first > 1 && planes.Outside(*(last-1))) --last;
            packet.m_FirstIndex = first->m_FirstIndex;
            packet.m_IndexCount = (last-1)->m_FirstIndex + (last-1)->m_IndexCount - first->m_FirstIndex;
            rejected += (count - packet.m_IndexCount) / 3;
            return true;
        };
        const auto compact = [](auto& packets, const auto& keep) {
            auto out = packets.begin();
            for (auto it = out; it != packets.end(); ++it)
            {
                if (!keep(*it)) continue;
                if (it != out) *out = std::move(*it);
                ++out;
            }
            packets.erase(out, packets.end());
        };
        // SetRadiance has already applied this frame's actual jitter. Camera
        // depth, velocity, base shading and material feedback share this list.
        compact(m_Visible, [&](BasePacket& p) {
            return trim(p, p.m_Primitive.m_LocalToWorld, m_View.m_ViewProjectionMatrix, m_Stats.m_CameraRejectedTriangles);
        });
        // Large, fully clipped gaps between posed sections can dwarf the
        // surviving geometry. Split only on complete runs, keeping both
        // index order and section bindings. Never split virtual submissions.
        std::vector<ShadowPacket> scratch;
        const auto shadow = [&](auto& list, const Matrix4x4& clip, bool movingOnly = false) {
            compact(list, [&](ShadowPacket& p) {
                return (movingOnly && !p.m_SkinPalette) ||
                    trim(p, p.m_LocalToRender, clip, m_Stats.m_ShadowRejectedTriangles);
            });
            constexpr auto minGap = 16384u * 3u;
            scratch.clear();
            for (std::size_t i = 0; i < list.size(); ++i)
            {
                auto& p = list[i];
                if (p.m_SkinPalette && !p.m_VirtualGeometry && p.m_IndexCount > minGap)
                {
                    const auto pose = std::ranges::find_if(poses, [&](const auto& item) {
                        return item.m_Mesh == p.m_Mesh.Get() && item.m_Palette == p.m_SkinPalette.Get();
                    });
                    if (pose != poses.end() && !pose->m_Ranges.empty())
                    {
                        const LocalShadowClip planes(p.m_LocalToRender, clip, 0);
                        const auto end = p.m_FirstIndex + p.m_IndexCount;
                        auto it = std::ranges::lower_bound(pose->m_Ranges, p.m_FirstIndex, {},
                            &StaticMeshRenderResource::ShadowRange::m_FirstIndex);
                        auto gap = 0u;
                        unsigned splits = 0;
                        for (; it != pose->m_Ranges.end() && it->m_FirstIndex < end; ++it)
                        {
                            if (planes.Outside(*it)) { gap += it->m_IndexCount; continue; }
                            if (gap >= minGap && it->m_FirstIndex - gap > p.m_FirstIndex)
                            {
                                if (scratch.empty())
                                {
                                    scratch.reserve(list.size() + 4);
                                    for (std::size_t j = 0; j < i; ++j)
                                        scratch.push_back(std::move(list[j]));
                                }
                                auto& kept = scratch.emplace_back(p);
                                kept.m_IndexCount = it->m_FirstIndex - gap - p.m_FirstIndex;
                                p.m_FirstIndex = it->m_FirstIndex;
                                p.m_IndexCount = end - p.m_FirstIndex;
                                m_Stats.m_ShadowRejectedTriangles += gap / 3;
                                if (++splits == 4) break;
                            }
                            gap = 0;
                        }
                    }
                }
                if (!scratch.empty()) scratch.push_back(std::move(p));
            }
            if (!scratch.empty()) list.swap(scratch);
        };
        if (m_ShadowResolution)
            shadow(m_Casters, m_Light.m_WorldToShadowClip);
        if (m_VirtualShadow)
            for (std::size_t i = 0; i < m_VirtualShadowCasters.size(); ++i)
                shadow(m_VirtualShadowCasters[i], m_VirtualShadow->m_Tiles[i].m_RenderToClip);
        if (m_LocalShadow)
            for (std::size_t i = 0; i < m_LocalCasters.size(); ++i)
            {
                const auto& tile = m_LocalShadow->m_Tiles[i];
                if (!tile.m_bMovingLayer)
                    shadow(m_LocalCasters[i], tile.m_RenderToClip);
                else if (!poses.empty())
                    shadow(m_LocalCasters[i], tile.m_RenderToClip, true);
            }
    }

    void SceneDrawSubmission::SetLocalShadows(Ant::SharedPtr<LocalShadowFrame> frame,
        const RenderScene& scene, Vector3 origin, bool useWindRanges)
    {
        m_LocalShadow = std::move(frame);
        m_Light.m_bLocalShadows = static_cast<bool>(m_LocalShadow);
        if (!m_LocalShadow) return;
        m_Light.m_bRemapLocalShadows = true;
        m_Light.m_ShadowSlots = m_LocalShadow->m_Slots;
        m_Light.m_MovingShadowFaces = m_LocalShadow->m_MovingFaces;
        m_Stats.m_LocalShadowSourceRadius = m_Light.m_LocalShadowSourceRadius;
        const auto worldToRender = Matrix4x4::Translation(-origin);
        m_LocalCasters.resize(m_LocalShadow->m_Tiles.size());
        // Spend a bounded amount only on casters that a real face needs.
        // Finish this step before creating packets to keep the cut identical
        // on all faces in a view. Unfinished resources use the full draw.
        if (useWindRanges && m_LocalShadow->m_bWind)
        {
            constexpr std::uint32_t budget = 8192;
            for (const auto& tile : m_LocalShadow->m_Tiles)
            {
                if (m_Stats.m_WindRangeBuildTriangles == budget) break;
                if (!tile.m_bMovingLayer) continue;
                for (const auto id : tile.m_Casters)
                {
                    if (m_Stats.m_WindRangeBuildTriangles == budget) break;
                    const auto& caster = *scene.FindPrimitive(id);
                    if (!caster.m_SkinPalette)
                        m_Stats.m_WindRangeBuildTriangles += caster.m_Resource->PrepareShadowRanges(
                            *caster.m_StaticMesh, budget - m_Stats.m_WindRangeBuildTriangles);
                }
            }
        }
        // Local cubemaps use the resident mesh and opacity texture. Paging
        // a finer surface for the camera must never invalidate all six faces.
        for (std::size_t i = 0; i < m_LocalCasters.size(); ++i)
        {
            const auto& tile = m_LocalShadow->m_Tiles[i];
            auto& packets = m_LocalCasters[i];
            for (const auto id : tile.m_Casters)
            {
                const auto& primitive = *scene.FindPrimitive(id);
                const auto ranges = primitive.m_Resource->GetShadowRanges();
                const bool wind = tile.m_bMovingLayer && m_LocalShadow->m_bWind && !primitive.m_SkinPalette;
                if (!wind || !useWindRanges || ranges.empty())
                {
                    const auto begin = packets.size();
                    AddShadowPackets(packets, primitive, worldToRender);
                    if (wind)
                        for (auto j = begin; j < packets.size(); ++j)
                        {
                            const auto& packet = packets[j];
                            if (packet.m_MaskMaterial && packet.m_MaskMaterial->GetBinding().m_DiffuseWrap > 0)
                                m_Stats.m_LocalWindInputTriangles += (packet.m_IndexCount ? packet.m_IndexCount :
                                    packet.m_Mesh->GetRenderMesh().m_IndexCount) / 3;
                        }
                    continue;
                }
                const auto transform = primitive.m_LocalToWorld * worldToRender;
                const LocalShadowClip clip(transform, tile.m_RenderToClip, m_View.m_WindTravel);
                const auto first = packets.size();
                for (const auto& range : ranges)
                {
                    const auto& material = primitive.m_SectionMaterials.empty() ? primitive.m_MaterialResource :
                        primitive.m_SectionMaterials[range.m_Section];
                    if (!material || material->GetBinding().m_bThinGlass || material->GetBinding().m_AlphaCutoff < 0 ||
                        material->GetBinding().m_DiffuseWrap <= 0)
                        continue;
                    m_Stats.m_LocalWindInputTriangles += range.m_IndexCount / 3;
                    if (clip.Outside(range))
                    {
                        m_Stats.m_LocalWindRejectedTriangles += range.m_IndexCount / 3;
                        continue;
                    }
                    // Bridging one or two discarded batches is cheaper than
                    // another material bind and draw. Never bridge sections.
                    if (packets.size() != first && packets.back().m_Section == range.m_Section &&
                        range.m_FirstIndex - (packets.back().m_FirstIndex + packets.back().m_IndexCount) <= 512u * 3)
                    {
                        const auto gap = range.m_FirstIndex - packets.back().m_FirstIndex - packets.back().m_IndexCount;
                        m_Stats.m_LocalWindRejectedTriangles -= gap / 3;
                        packets.back().m_IndexCount += range.m_IndexCount + gap;
                        continue;
                    }
                    // Local shadow masks deliberately use resident textures,
                    // independent of the camera's VG/VT cut.
                    packets.push_back({primitive.m_Resource, transform, {}, material,
                        range.m_FirstIndex, range.m_IndexCount, {}, {}, range.m_Section});
                }
            }
            // Mixed trees contribute static bark to the cached layer and
            // only their moving leaf sections to the lower-resolution strip.
            if (m_LocalShadow->m_bWind)
                std::erase_if(packets, [&](const auto& packet) {
                    const bool animated = packet.m_SkinPalette || (packet.m_MaskMaterial &&
                        packet.m_MaskMaterial->GetBinding().m_DiffuseWrap > 0);
                    return animated != tile.m_bMovingLayer;
                });
        }
    }

    void SceneDrawSubmission::DrawVirtualShadows(RenderGraphRasterEncoder& encoder)
    {
        const auto& tiles = m_VirtualShadow->m_Tiles;
        m_Stats.m_VirtualShadow.m_RenderedPages = 0;
        for (std::size_t i = 0; i < tiles.size(); ++i)
        {
            encoder.BeginDepthTile(tiles[i].m_Viewport);
            DrawShadow(encoder, tiles[i].m_RenderToClip, m_VirtualShadowCasters[i]);
            ++m_Stats.m_VirtualShadow.m_RenderedPages;
        }
    }

    void SceneDrawSubmission::DeclareInputs(RenderGraphBuilder& graph,
                                            RenderGraphRasterPassDesc& pass, PacketPass passKind)
    {
        m_BufferScratch.clear();
        m_TextureScratch.clear();
        auto gatherMesh = [&](const auto& packet) {
            const auto& mesh = packet.m_Mesh->GetRenderMesh();
            m_BufferScratch.push_back(mesh.m_VertexBuffer);
            m_BufferScratch.push_back(mesh.m_IndexBuffer);
        };
        if (passKind == PacketPass::Shadow || passKind == PacketPass::VirtualShadow ||
            passKind == PacketPass::LocalShadow || passKind == PacketPass::StationaryShadow)
        {
            const auto gatherShadow = [&](const ShadowPacket& packet) {
                gatherMesh(packet);
                if (packet.m_MaskMaterial)
                    if (const auto* view = packet.m_MaskMaterial->GetBinding().m_BaseColor.m_View)
                        m_TextureScratch.push_back(const_cast<IRHITexture*>(&view->GetTexture()));
            };
            if (passKind == PacketPass::Shadow)
                for (const auto& packet : m_Casters)
                    gatherShadow(packet);
            else
            {
                const auto& tiles = passKind == PacketPass::VirtualShadow ? m_VirtualShadowCasters : m_LocalCasters;
                for (std::size_t i = 0; i < tiles.size(); ++i)
                {
                    if (passKind != PacketPass::VirtualShadow &&
                        m_LocalShadow->m_Tiles[i].m_bStaticFill != (passKind == PacketPass::StationaryShadow))
                        continue;
                    for (const auto& packet : tiles[i]) gatherShadow(packet);
                }
            }
        }
        else if (passKind == PacketPass::CameraDepth)
        {
            std::optional<VirtualSceneFrame::RasterInputs> inputs;
            if (m_VirtualRendering) inputs.emplace(*m_VirtualRendering, graph, pass);
            for (const auto& packet : m_Visible)
            {
                gatherMesh(packet);
                const auto binding = GetCameraDepthMaterial(packet);
                if (const auto* view = binding.m_BaseColor.m_View)
                    m_TextureScratch.push_back(const_cast<IRHITexture*>(&view->GetTexture()));
                if (m_VirtualRendering)
                {
                    auto draw = packet.m_VirtualDraw;
                    draw.m_Textures = binding.m_VirtualTextures;
                    inputs->Add(draw);
                }
            }
        }
        else
            for (const auto& packet : (passKind == PacketPass::Transparent ? m_Transparent : m_Visible))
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
        if ((passKind == PacketPass::Opaque || passKind == PacketPass::Transparent) && m_Environment)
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

    void SceneDrawSubmission::PrepareSurfaceLighting(IRHIDevice& device, Ant::SharedPtr<SceneSurfaceCache>& cache,
        const ViewportDesc& viewport)
    {
        if (!(viewport.m_Width >= 1 && viewport.m_Width <= 16384 &&
              viewport.m_Height >= 1 && viewport.m_Height <= 16384)) return;
        const auto width = static_cast<std::uint32_t>(viewport.m_Width);
        const auto height = static_cast<std::uint32_t>(viewport.m_Height);
        const auto pixels = static_cast<std::uint64_t>(width) * height;
        if (cache && (cache->m_Width != width || cache->m_Height != height)) cache.Reset();
        if (!m_ScreenOcclusion || !m_Light.m_bOutputLinearHdr ||
            m_Light.m_DebugView != LightingDebugView::Lit || !m_DiffuseGI ||
            m_Visible.empty() || m_Visible.size() > MaxSurfaceMaterials ||
            pixels < 3000000 || pixels > 10000000)
            return;
        if (!cache)
        {
            auto memory = device.QueryVideoMemoryUsage();
            if (!memory.m_bAvailable || memory.m_LocalBytes + pixels * 72 + (1ull<<30) > memory.m_LocalBudgetBytes)
                return;
            auto targets = Ant::MakeShared<SceneSurfaceCache>();
            targets->m_Width = width;
            targets->m_Height = height;
            targets->m_Header = device.CreateTexture({.m_Width = width, .m_Height = height,
                .m_Format = Format::R16G16B16A16Float,
                .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                .m_DebugName = "Surface.Header"});
            if (!targets->m_Header) return;
            for (std::size_t i = 0; i < targets->m_Targets.size(); ++i)
            {
                auto& target = targets->m_Targets[i];
                target = device.CreateTexture({.m_Width = width, .m_Height = height, .m_Format = Format::R32G32B32A32Float,
                    .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                    .m_DebugName = "Surface.GBuffer" + std::to_string(i)});
                if (!target) return;
            }
            cache = std::move(targets);
        }
        m_SurfaceCache = cache;
        m_SurfaceMaterials.reserve(m_Visible.size());
        for (auto& packet : m_Visible)
        {
            packet.m_Primitive.m_SurfaceMaterialIndex = static_cast<std::uint32_t>(m_SurfaceMaterials.size());
            auto& entry = m_SurfaceMaterials.emplace_back();
            if (!packet.m_Material) continue;
            const auto& binding = packet.m_Material->GetBinding();
            std::copy_n(binding.m_Emissive, 3, entry.m_Emission);
            std::copy_n(binding.m_SpecularColor, 3, entry.m_Specular);
            entry.m_Specular[3] = binding.m_SpecularFactor;
        }
    }

    void SceneDrawSubmission::BindLighting(RenderGraphRasterEncoder& encoder,
                                           RenderGraphTextureHandle shadow, bool publish, RenderGraphBufferHandle occlusion,
                                           RenderGraphTextureHandle opaqueRadiance, bool commit) const
    {
        if(shadow.IsValid()) encoder.SetShadowMap(shadow);
        if(publish && commit && m_StationaryDepth)
            encoder.OnSuccessfulSubmit([slot=m_StationaryDepth,key=m_DepthKey,frame=m_DepthFrame]{
                slot->key=key;
                slot->lastFrame=frame;
            });
        const auto gi = publish ? m_DiffuseGI : nullptr;
        const auto virtualShadow = m_VirtualShadow;
        if (!gi && !virtualShadow && !m_LocalShadow && !m_Radiance && !m_LocalLightBuffer && !occlusion.IsValid())
            return;
        SceneLightingBinding lighting;
        if (m_LocalLightBuffer)
            lighting.m_LocalLights = m_LocalLightBuffer->m_Buffer.Get();
        if (gi)
            lighting.m_DiffuseProbes = &gi->GetProbeBuffer();
        if (virtualShadow)
        {
            lighting.m_VirtualShadowAtlas = virtualShadow->GetAtlas().GetDefaultShaderResourceView();
            lighting.m_VirtualShadowPages = &virtualShadow->GetPageTable();
        }
        if (m_LocalShadow)
        {
            lighting.m_LocalShadowAtlas = m_LocalShadow->GetAtlas().GetDefaultShaderResourceView();
            if (publish && commit)
                encoder.OnSuccessfulSubmit([shadows = m_LocalShadow] { shadows->Commit(); });
        }
        if (m_Radiance && m_Radiance->m_bReflect && m_Radiance->Previous())
            lighting.m_RadianceHistory = m_Radiance->Previous()->GetDefaultShaderResourceView();
        encoder.SetSceneLightingBinding(lighting, occlusion, opaqueRadiance);
        if (publish && commit && (gi || virtualShadow))
            encoder.OnSuccessfulSubmit([gi, virtualShadow] {
                if (gi)
                    gi->Commit();
                if (virtualShadow)
                    virtualShadow->Commit();
            });
    }

    void SceneDrawSubmission::AddPasses(RenderGraphBuilder& graph,
                                        const SceneBasePassGraphDesc& desc,
                                        const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        if (m_DiffuseGI)
        {
            auto join = graph.Trace("Prepare.JoinProbeSchedule");
            m_DiffuseGI->FinishProbeSchedule(m_Light, m_Stats.m_DiffuseGI);
        }
        RenderGraphRasterPassDesc base;
        base.m_Name = desc.m_DebugName;
        base.m_ColorTarget = desc.m_ColorTarget;
        base.m_SwapChainTarget = desc.m_SwapChainTarget;
        base.m_ColorClear = desc.m_ClearColor;
        if (m_Light.m_DebugView==LightingDebugView::FoliageCoverage ||
            m_Light.m_DebugView==LightingDebugView::FoliageOverdraw) base.m_ColorClear={0,0,0,1};
        if (m_Light.m_DebugView == LightingDebugView::AmbientOcclusion || m_Light.m_DebugView == LightingDebugView::ContactShadows)
            base.m_ColorClear = {1, 1, 1, 1};
        base.m_DepthAttachment = desc.m_DepthAttachment;
        base.m_Viewport = desc.m_Viewport;
        RenderGraphTextureHandle hdrColor;
        RenderGraphRasterPassDesc transparent;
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
            if (m_SurfaceCache)
            {
                auto& header = *m_SurfaceCache->m_Header;
                hdrColor = graph.ImportTexture({std::string(header.GetDebugName()), &header,
                    header.GetCurrentAccess(), ResourceAccess::ShaderResource, header.GetUploadDependency()});
            }
            else
            {
                hdrColor = graph.CreateTexture({
                    .m_Width = static_cast<std::uint32_t>(desc.m_Viewport.m_Width),
                    .m_Height = static_cast<std::uint32_t>(desc.m_Viewport.m_Height),
                    .m_Format = Format::R16G16B16A16Float,
                    .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                    .m_ClearColor = base.m_ColorClear,
                    .m_DebugName = desc.m_DebugName + ".HDR",
                });
            }
            base.m_ColorTarget = hdrColor;
            base.m_SwapChainTarget = {};
            base.m_Viewport.m_X = 0;
            base.m_Viewport.m_Y = 0;
            const bool hasThinGlass = HasThinGlass();
            if (base.m_DepthAttachment.m_bEnabled || hasThinGlass)
            {
                const bool prepass = m_ScreenOcclusion && !m_Visible.empty();
                base.m_DepthTarget = graph.CreateTexture({
                    .m_Width = static_cast<std::uint32_t>(desc.m_Viewport.m_Width),
                    .m_Height = static_cast<std::uint32_t>(desc.m_Viewport.m_Height),
                    .m_Format = (prepass || m_Radiance || m_OutlinePipelines || m_GridPipeline) ? Format::D32Float : desc.m_DepthAttachment.m_Format,
                    .m_Usage = (prepass || m_Radiance || m_OutlinePipelines || m_GridPipeline) ? TextureUsage::DepthStencil | TextureUsage::ShaderResource : TextureUsage::DepthStencil,
                    .m_DebugName = prepass ? "ScreenOcclusion.CameraDepth" : desc.m_DebugName + ".OpaqueDepth",
                });
                // The depth-only pass uses the same packets, alpha masks, skin,
                // viewport and VG cut as opaque shading. Its D32 image survives
                // the horizon compute read and is reused by both surface passes.
                if (prepass)
                {
                    base.m_DepthLoad = AttachmentLoadOp::Load;
                    base.m_DepthAttachment.m_bPrepassedDepth = true;
                }
            }
            if (hasThinGlass)
            {
                transparent.m_Name = desc.m_DebugName + ".ThinGlass";
                transparent.m_ColorTarget = hdrColor;
                transparent.m_DepthTarget = base.m_DepthTarget;
                transparent.m_Viewport = base.m_Viewport;
                transparent.m_ColorLoad = AttachmentLoadOp::Load;
                transparent.m_DepthLoad = AttachmentLoadOp::Load;
            }
        }
        if ((m_OutlinePipelines || m_GridPipeline) && !base.m_DepthTarget.IsValid())
        {
            base.m_DepthTarget=graph.CreateTexture({
                .m_Width=static_cast<std::uint32_t>(desc.m_Viewport.m_Width),
                .m_Height=static_cast<std::uint32_t>(desc.m_Viewport.m_Height),
                .m_Format=Format::D32Float,
                .m_Usage=TextureUsage::DepthStencil | TextureUsage::ShaderResource,
                .m_DebugName="Editor.SelectionDepth"});
        }
        if (m_DaylightSky && hdrColor.IsValid())
        {
            RenderGraphRasterPassDesc skyPass;
            skyPass.m_Name = desc.m_DebugName + ".DaylightSky";
            skyPass.m_ColorTarget = hdrColor;
            skyPass.m_Viewport = base.m_Viewport;
            skyPass.m_ColorClear = base.m_ColorClear;
            RenderGraphTextureHandle skyEnvironment;
            if (m_Light.m_bHasHdrEnvironment)
            {
                auto& texture = *m_Environment->m_Texture;
                skyEnvironment = graph.ImportTexture({std::string(texture.GetDebugName()), &texture,
                    texture.GetCurrentAccess(), ResourceAccess::ShaderResource, texture.GetUploadDependency()});
                skyPass.m_ReadTextures.push_back(skyEnvironment);
            }
            graph.AddRasterPass(std::move(skyPass), [owner, skyEnvironment](RenderGraphRasterEncoder& encoder) {
                owner->m_DaylightSky->Draw(encoder, owner->m_DaylightSkyConstants, skyEnvironment);
                owner->m_Stats.m_SkyDrawCount = 1;
                owner->m_Stats.m_bPhotographedSky = skyEnvironment.IsValid();
            });
            // The background never modifies the scene depth buffer.
            base.m_ColorLoad = AttachmentLoadOp::Load;
        }
        if (m_VirtualRendering)
            m_VirtualRendering->AddPassesBefore(graph);
        RenderGraphTextureHandle history;
        if (m_Radiance && m_Radiance->Previous())
        {
            auto& previous = *m_Radiance->Previous();
            history = graph.ImportTexture({std::string(previous.GetDebugName()), &previous,
                previous.GetCurrentAccess(), ResourceAccess::ShaderResource, previous.GetUploadDependency()});
            if (m_Radiance->m_bReflect) base.m_ReadTextures.push_back(history);
        }
        RenderGraphBufferHandle occlusion;
        if (m_ScreenOcclusion && hdrColor.IsValid() && !m_Visible.empty())
        {
            occlusion = AddScreenOcclusion(graph, base.m_Viewport, base.m_DepthTarget, history, owner);
            if (m_VirtualRendering)
                m_VirtualRendering->AddGeometryOcclusion(graph, base.m_DepthTarget,
                    static_cast<std::uint32_t>(base.m_Viewport.m_Width), static_cast<std::uint32_t>(base.m_Viewport.m_Height));
            base.m_BufferUses.push_back({occlusion, ResourceAccess::ShaderResource});
            m_Light.m_bHasScreenOcclusion = true;
        }
        RenderGraphTextureHandle shadow;
        if (m_ShadowResolution)
        {
            if(m_StationaryDepth)
            {
                auto& target=*m_StationaryDepth->texture;
                shadow=graph.ImportTexture({std::string(target.GetDebugName()),&target,
                    target.GetCurrentAccess(),ResourceAccess::ShaderResource,target.GetUploadDependency()});
            }
            else
            {
                shadow=graph.CreateTexture(
                    {.m_Width=m_ShadowResolution,.m_Height=m_ShadowResolution,
                     .m_Format=Format::D32Float,.m_Usage=TextureUsage::DepthStencil|TextureUsage::ShaderResource,
                     .m_DebugName="DirectionalShadowDepth"});
            }
            if(!m_Stats.m_StationaryDepthReused)
            {
                RenderGraphRasterPassDesc depth;
                depth.m_Name = "DirectionalShadowDepth";
                depth.m_DepthTarget = shadow;
                depth.m_DepthAttachment.m_bEnabled = true;
                depth.m_DepthAttachment.m_Format = Format::D32Float;
                const auto size = static_cast<float>(m_ShadowResolution);
                depth.m_Viewport = ViewportDesc(size, size);
                DeclareInputs(graph, depth, PacketPass::Shadow);
                if (m_VirtualRendering)
                {
                    VirtualSceneFrame::RasterInputs inputs(*m_VirtualRendering, graph, depth);
                    for (const auto& packet : m_Casters)
                        inputs.Add(packet.m_VirtualDraw);
                }
                graph.AddRasterPass(std::move(depth), [owner](RenderGraphRasterEncoder& encoder) {
                    owner->DrawShadow(encoder, owner->m_Light.m_WorldToShadowClip, owner->m_Casters);
                });
            }
            base.m_ReadTextures.push_back(shadow);
        }
        if (m_VirtualShadow)
        {
            auto& atlas = m_VirtualShadow->GetAtlas();
            auto& pages = m_VirtualShadow->GetPageTable();
            const auto depthAtlas = graph.ImportTexture({std::string(atlas.GetDebugName()), &atlas,
                atlas.GetCurrentAccess(), ResourceAccess::ShaderResource, atlas.GetUploadDependency()});
            const auto pageTable = graph.ImportBuffer({std::string(pages.GetDebugName()), &pages,
                pages.GetCurrentAccess(), ResourceAccess::ShaderResource, pages.GetUploadDependency()});
            if (const auto update = m_VirtualShadow->GetPageTableUpdate(); !update.empty())
            {
                RenderGraphComputePassDesc upload;
                upload.m_Name = "VirtualShadow.UploadPageTable";
                upload.m_BufferUses.push_back({pageTable, ResourceAccess::CopyDest, {0, update.size_bytes()}});
                graph.AddComputePass(std::move(upload), [frame = m_VirtualShadow, pageTable](RenderGraphComputeEncoder& encoder) {
                    encoder.UploadBufferRange(pageTable, 0, std::as_bytes(frame->GetPageTableUpdate()));
                });
            }
            if (!m_VirtualShadow->m_Tiles.empty())
            {
                RenderGraphRasterPassDesc depth;
                depth.m_Name = "VirtualShadow.RenderPages";
                depth.m_DepthTarget = depthAtlas;
                depth.m_DepthLoad = m_VirtualShadow->m_bClearAtlas ?
                    AttachmentLoadOp::Clear : AttachmentLoadOp::Load;
                DeclareInputs(graph, depth, PacketPass::VirtualShadow);
                if (m_VirtualRendering)
                {
                    VirtualSceneFrame::RasterInputs inputs(*m_VirtualRendering, graph, depth);
                    for (const auto& tile : m_VirtualShadowCasters)
                        for (const auto& packet : tile)
                            inputs.Add(packet.m_VirtualDraw);
                }
                graph.AddRasterPass(std::move(depth), [owner](RenderGraphRasterEncoder& encoder) {
                    owner->DrawVirtualShadows(encoder);
                });
            }
            base.m_ReadTextures.push_back(depthAtlas);
            base.m_BufferUses.push_back({pageTable, ResourceAccess::ShaderResource});
        }
        if (m_LocalShadow)
        {
            auto& atlas = m_LocalShadow->GetAtlas();
            const auto handle = graph.ImportTexture({std::string(atlas.GetDebugName()), &atlas,
                atlas.GetCurrentAccess(), ResourceAccess::ShaderResource, atlas.GetUploadDependency()});
            if (m_LocalShadow->m_bClear || !m_LocalShadow->m_Tiles.empty())
            {
                RenderGraphTextureHandle stationary;
                if (m_LocalShadow->m_bRestoreStatic)
                {
                    auto& source = m_LocalShadow->GetStationaryAtlas();
                    stationary = graph.ImportTexture({std::string(source.GetDebugName()), &source,
                        source.GetCurrentAccess(), ResourceAccess::ShaderResource, source.GetUploadDependency()});
                    if (m_LocalShadow->m_bStaticFill)
                    {
                        RenderGraphRasterPassDesc fill;
                        fill.m_Name = "LocalShadow.CacheStationary";
                        fill.m_DepthTarget = stationary;
                        fill.m_DepthLoad = source.GetCurrentAccess() == ResourceAccess::Unknown ?
                            AttachmentLoadOp::Clear : AttachmentLoadOp::Load;
                        DeclareInputs(graph, fill, PacketPass::StationaryShadow);
                        graph.AddRasterPass(std::move(fill), [owner](RenderGraphRasterEncoder& encoder) {
                            for (std::size_t i = 0; i < owner->m_LocalCasters.size(); ++i)
                            {
                                const auto& tile = owner->m_LocalShadow->m_Tiles[i];
                                if (!tile.m_bStaticFill) continue;
                                encoder.BeginDepthTile(tile.m_Viewport);
                                owner->DrawShadow(encoder, tile.m_RenderToClip, owner->m_LocalCasters[i], false);
                                ++owner->m_Stats.m_LocalStaticFills;
                            }
                        });
                    }
                }
                RenderGraphRasterPassDesc pass;
                pass.m_Name = "LocalShadow.RenderFaces";
                if (stationary.IsValid()) pass.m_ReadTextures.push_back(stationary);
                pass.m_DepthTarget = handle;
                pass.m_DepthLoad = m_LocalShadow->m_bClear ? AttachmentLoadOp::Clear : AttachmentLoadOp::Load;
                DeclareInputs(graph, pass, PacketPass::LocalShadow);
                graph.AddRasterPass(std::move(pass), [owner, stationary](RenderGraphRasterEncoder& encoder) {
                    for (std::size_t i = 0; i < owner->m_LocalCasters.size(); ++i)
                    {
                        const auto& tile = owner->m_LocalShadow->m_Tiles[i];
                        if (tile.m_bStaticFill) continue;
                        encoder.BeginDepthTile(tile.m_Viewport);
                        if (tile.m_bRestoreStatic)
                        {
                            const std::array bindings{RenderGraphShaderBinding{
                                .m_Name = "StationaryDepth", .m_Texture = stationary}};
                            encoder.DrawProgrammable({.m_Pipeline = &owner->m_LocalShadow->GetRestorePipeline(),
                                .m_Bindings = bindings, .m_VertexCount = 3});
                            ++owner->m_Stats.m_LocalStaticRestores;
                        }
                        owner->DrawShadow(encoder, tile.m_RenderToClip, owner->m_LocalCasters[i],
                            tile.m_bMovingLayer && owner->m_LocalShadow->m_bWind);
                        ++owner->m_Stats.m_LocalShadowFaces;
                    }
                });
            }
            base.m_ReadTextures.push_back(handle);
        }
        if (m_LocalLightBuffer)
        {
            auto& lights = *m_LocalLightBuffer->m_Buffer;
            const auto handle = graph.ImportBuffer({std::string(lights.GetDebugName()), &lights,
                lights.GetCurrentAccess(), ResourceAccess::ShaderResource, lights.GetUploadDependency()});
            base.m_BufferUses.push_back({handle, ResourceAccess::ShaderResource});
        }
        const auto cameraDepth = base.m_DepthTarget;
        if (HasThinGlass())
        {
            transparent.m_ReadTextures = base.m_ReadTextures;
            transparent.m_BufferUses = base.m_BufferUses;
            DeclareInputs(graph, transparent, PacketPass::Transparent);
            if (!hdrColor.IsValid())
            {
                base.m_ReadBuffers = std::move(transparent.m_ReadBuffers);
                base.m_ReadTextures = std::move(transparent.m_ReadTextures);
            }
        }
        if (m_DiffuseGI)
            base.m_BufferUses.push_back({m_DiffuseGI->AddPass(graph), ResourceAccess::ShaderResource});
        RenderGraphRasterPassDesc lighting;
        if (m_SurfaceCache)
        {
            lighting.m_Name = desc.m_DebugName + ".SurfaceLighting";
            lighting.m_ReadTextures = base.m_ReadTextures;
            lighting.m_BufferUses = base.m_BufferUses;
            lighting.m_Viewport = base.m_Viewport;
            lighting.m_ColorTarget = graph.CreateTexture({.m_Width = m_SurfaceCache->m_Width,
                .m_Height = m_SurfaceCache->m_Height, .m_Format = Format::R16G16B16A16Float,
                .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                .m_DebugName = desc.m_DebugName + ".Lit"});
            if (m_Environment)
            {
                auto& env = *m_Environment->m_Texture;
                lighting.m_ReadTextures.push_back(graph.ImportTexture({std::string(env.GetDebugName()), &env,
                    ResourceAccess::ShaderResource, ResourceAccess::ShaderResource, env.GetUploadDependency()}));
            }
            lighting.m_ReadTextures.push_back(hdrColor);
            for (std::size_t i = 0; i < base.m_SurfaceTargets.size(); ++i)
            {
                auto& target = *m_SurfaceCache->m_Targets[i];
                base.m_SurfaceTargets[i] = graph.ImportTexture({std::string(target.GetDebugName()), &target,
                    target.GetCurrentAccess(), ResourceAccess::ShaderResource, target.GetUploadDependency()});
                lighting.m_ReadTextures.push_back(base.m_SurfaceTargets[i]);
            }
        }
        const auto surfaces = base.m_SurfaceTargets;
        DeclareInputs(graph, base, PacketPass::Opaque);
        if (m_VirtualRendering)
        {
            VirtualSceneFrame::RasterInputs inputs(*m_VirtualRendering, graph, base);
            for (const auto& packet : m_Visible)
                inputs.Add(packet.m_VirtualDraw);
        }
        graph.AddRasterPass(std::move(base), [owner, shadow, hdrColor, occlusion](RenderGraphRasterEncoder& encoder) {
            owner->BindLighting(encoder, shadow, true, occlusion);
            owner->DrawBase(encoder);
            if (!hdrColor.IsValid())
                owner->DrawThinGlass(encoder);
        });
        if (m_SurfaceCache)
        {
            const auto header = hdrColor;
            hdrColor = lighting.m_ColorTarget;
            if (transparent.m_ColorTarget.IsValid()) transparent.m_ColorTarget = hdrColor;
            graph.AddRasterPass(std::move(lighting), [owner, header, surfaces, shadow, occlusion](RenderGraphRasterEncoder& encoder) {
                owner->BindLighting(encoder, shadow, true, occlusion, {}, false);
                if (owner->m_Environment)
                    encoder.SetEnvironmentMap(owner->m_Environment->m_Texture->GetDefaultShaderResourceView());
                MeshUniformData uniforms;
                uniforms.m_View = owner->m_View.ToRHI();
                uniforms.m_ForwardLight = owner->m_Light.ToRHI();
                encoder.DrawSurfaceLighting(header, surfaces, owner->m_SurfaceMaterials, uniforms);
            });
        }
        if (transparent.m_ColorTarget.IsValid())
        {
            RenderGraphTextureHandle opaque;
            if (m_Radiance && std::ranges::any_of(m_Transparent, [](const BasePacket& packet) {
                    return packet.m_Material && packet.m_Material->GetBinding().m_GlassThickness > 0;
                }))
            {
                opaque = RadianceFrame::SnapshotOpaque(graph, m_Radiance, hdrColor, cameraDepth);
                transparent.m_ReadTextures.push_back(opaque);
            }
            graph.AddRasterPass(std::move(transparent), [owner, shadow, opaque](RenderGraphRasterEncoder& encoder) {
                owner->BindLighting(encoder, shadow, false, {}, opaque);
                owner->m_Stats.m_bOpaqueRadianceCaptured = opaque.IsValid();
                owner->DrawThinGlass(encoder, opaque.IsValid());
            });
        }
        if (m_VirtualRendering)
            m_VirtualRendering->AddPassesAfter(graph);
        if (hdrColor.IsValid())
        {
            if (m_Radiance)
            {
                const auto motion = AddMotionVectors(graph, cameraDepth, desc.m_MotionTarget, owner);
                hdrColor = RadianceFrame::Resolve(graph, m_Radiance, hdrColor, cameraDepth, history, motion);
            }
            RenderGraphRasterPassDesc tonemap;
            tonemap.m_Name = desc.m_DebugName + ".Tonemap";
            tonemap.m_ColorTarget = desc.m_ColorTarget;
            tonemap.m_SwapChainTarget = desc.m_SwapChainTarget;
            tonemap.m_Viewport = desc.m_Viewport;
            tonemap.m_ReadTextures.push_back(hdrColor);
            graph.AddRasterPass(std::move(tonemap), [owner, hdrColor, viewport = desc.m_Viewport,
                antialiasing = desc.m_bSpatialAntialiasing](RenderGraphRasterEncoder& encoder) {
                const auto& light = owner->m_Light;
                const auto debug = light.m_DebugView;
                const bool diagnostic = debug != LightingDebugView::Lit && debug != LightingDebugView::LightingOnly;
                const bool camera = owner->m_Stats.m_bPhotographicCamera;
                const float mode = diagnostic ? 1.0f : (camera || (light.m_bUseUnlitFallback && debug == LightingDebugView::Lit) ? 2.0f : 0.0f);
                const bool filterScene = antialiasing && !diagnostic && !owner->m_Stats.m_bTemporalAA;
                const bool filmic = owner->m_bFilmicToneCurve && mode == 0.0f;
                encoder.DrawTonemap(hdrColor, {
                    camera ? 0.0f : owner->m_Exposure, mode + (filterScene ? RHI::TonemapSpatialAntialiasing : 0.0f) +
                        (filmic ? RHI::TonemapFilmic : 0.0f) + (owner->m_Radiance ? 16.f : 0.f),
                    viewport.m_X, viewport.m_Y});
                owner->m_Stats.m_PostProcessDrawCount = camera ? 3 : 1;
                owner->m_Stats.m_bSpatialAntialiasingApplied = filterScene;
            });
        }
        if (m_GridPipeline)
            AddEditorGrid(graph,cameraDepth,desc,owner);
        if (m_OutlinePipelines)
            AddSelectionOutline(graph,cameraDepth,desc,owner);
    }
} // namespace Ant::Render
