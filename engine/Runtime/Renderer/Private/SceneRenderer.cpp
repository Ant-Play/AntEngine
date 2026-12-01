#include "SceneRenderer.h"
#include "SceneDrawSubmission.h"

#include "Actor.h"
#include "BasePassProcessor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "LightingSettings.h"
#include "Logging/Log.h"
#include "MaterialAsset.h"
#include "MaterialRenderResource.h"
#include "MeshBatch.h"
#include "PrimitiveUniformData.h"
#include "RenderAssetResolver.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSceneRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        using namespace Ant::Math;
        using Ant::Scene::ActorHandle;

        struct CameraProxy
        {
            RenderCamera m_Camera;
            double m_Fov = 60, m_Aspect = 1, m_Near = 0.1, m_Far = 1000;
            std::uint64_t m_Seen = 0;
        };
        struct LightProxy
        {
            ForwardLightUniformData m_Light;
            Ant::Scene::DirectionalShadowSettings m_Shadow;
            std::uint64_t m_Seen = 0;
        };
        struct SkyProxy
        {
            Ant::Scene::HemisphereLightSettings m_Light;
            Ant::Asset::AssetHandle m_Environment;
            std::uint64_t m_Seen = 0;
        };
        struct LocalLightProxy
        {
            LocalLight m_Light;
            std::uint64_t m_Seen = 0;
        };

        template <class Table>
        void RemoveObsolete(Table& table, ActorHandle actor, std::uint64_t serial)
        {
            auto it = actor.IsValid()
                          ? table.lower_bound({actor, Ant::Scene::ComponentHandle(0, 0)})
                          : table.begin();
            while (it != table.end() && (!actor.IsValid() || it->first.m_Actor == actor))
            {
                if (it->second.m_Seen != serial)
                    it = table.erase(it);
                else
                    ++it;
            }
        }

        // Texture identity is part of the key: an asset can change its loaded binding in place.
        using MaterialKey = std::tuple<std::uintptr_t, std::uintptr_t, std::uintptr_t,
                                       std::uintptr_t, std::array<std::uint32_t, 4>>;
        MaterialKey MakeMaterialKey(const Ant::Asset::MaterialAsset* m,
                                    const Ant::Asset::TextureAsset* albedo,
                                    const Ant::Asset::TextureAsset* normal,
                                    const Ant::Asset::TextureAsset* orm,
                                    const LinearColor& fallback)
        {
            return {reinterpret_cast<std::uintptr_t>(m), reinterpret_cast<std::uintptr_t>(albedo),
                    reinterpret_cast<std::uintptr_t>(normal), reinterpret_cast<std::uintptr_t>(orm),
                    m ? std::array<std::uint32_t, 4>{}
                      : std::array<std::uint32_t, 4>{std::bit_cast<std::uint32_t>(fallback.R()),
                                                     std::bit_cast<std::uint32_t>(fallback.G()),
                                                     std::bit_cast<std::uint32_t>(fallback.B()),
                                                     std::bit_cast<std::uint32_t>(fallback.A())}};
        }
    } // namespace

    class SceneRenderer::State
    {
      public:
        Ant::Scene::WorldChangeCursor m_Cursor;
        std::uint64_t m_AssetRevision = 0, m_BindingEpoch = 0;
        Ant::RHI::IRHIDevice* m_Device = nullptr;
        std::map<RenderPrimitiveKey, CameraProxy> m_Cameras;
        std::map<RenderPrimitiveKey, LightProxy> m_Lights;
        std::map<RenderPrimitiveKey, SkyProxy> m_Skies;
        std::map<RenderPrimitiveKey, LocalLightProxy> m_LocalLights;
        SceneLightingOptions m_LightingOptions;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_EnvironmentSource;
        Ant::SharedPtr<const SceneEnvironmentTexture> m_EnvironmentTexture;
        std::vector<LocalLight> m_ViewLightScratch;
        struct MeshCacheEntry
        {
            Ant::WeakPtr<const Ant::Asset::StaticMeshAsset> m_Source;
            Ant::WeakPtr<StaticMeshRenderResource> m_Resource;
        };
        struct MaterialCacheEntry
        {
            Ant::WeakPtr<const Ant::Asset::MaterialAsset> m_Source;
            Ant::WeakPtr<const Ant::Asset::TextureAsset> m_Albedo, m_Normal, m_Orm;
            Ant::WeakPtr<MaterialRenderResource> m_Resource;
        };
        std::unordered_map<const Ant::Asset::StaticMeshAsset*, MeshCacheEntry> m_MeshCache;
        std::map<MaterialKey, MaterialCacheEntry> m_MaterialCache;
        std::vector<ActorHandle> m_Dirty;
        VisiblePrimitiveList m_Visible;
        Ant::SharedPtr<SceneDrawSubmission> m_LastSubmission;
        Ant::SharedPtr<StaticMeshRenderResource> m_ShadowPreviewMesh;
        Ant::Scene::DirectionalShadowSettings m_Shadow;
        Ant::Math::Vector3 m_PreviousOrigin = Ant::Math::Vector3::Zero();
        RenderPrimitiveKey m_ActiveCamera;
        Ant::Scene::ActorHandle m_Selected;
        LightingDebugView m_DebugView = LightingDebugView::Lit;
    };

    SceneRenderer::SceneRenderer() : m_State(Ant::MakeUnique<State>()) {}
    SceneRenderer::~SceneRenderer() = default;

    bool SceneRenderer::Build(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        Reset();
        return SyncWorld(device, world);
    }

    void SceneRenderer::SetAssetManager(const Ant::Asset::IRenderAssetResolver* manager) noexcept
    {
        if (m_AssetManager != manager)
        {
            m_AssetManager = manager;
            m_State->m_Cursor = {};
        }
    }

    bool SceneRenderer::UpdateMeshProxy(Ant::RHI::IRHIDevice& device,
                                        const Ant::Scene::Actor& actor,
                                        const Ant::Scene::StaticMeshComponent& mesh,
                                        std::uint64_t serial)
    {
        auto& state = *m_State;
        const RenderPrimitiveKey key{actor.GetHandle(), mesh.GetHandle()};
        if (!m_AssetManager || !mesh.GetLoadedStaticMeshHandle().IsValid())
            return true;
        auto meshAsset = m_AssetManager->ResolveStaticMesh(mesh.GetLoadedStaticMeshHandle());
        if (!meshAsset)
            return true;
        auto& proxy = m_RenderScene.AddPrimitive(key);
        const bool fresh = !proxy.m_Resource;
        const bool geometry = fresh || proxy.m_StaticMesh != meshAsset;
        bool updated = geometry;
        if (geometry)
        {
            auto& cached = state.m_MeshCache[meshAsset.Get()];
            auto gpu = cached.m_Source.Lock().Get() == meshAsset.Get() ? cached.m_Resource.Lock()
                                                                       : nullptr;
            if (!gpu)
            {
                gpu = Ant::MakeShared<StaticMeshRenderResource>();
                if (!gpu->Init(device, *meshAsset, actor.GetDebugLabel() + ".Mesh"))
                {
                    return false;
                }
                cached.m_Source = meshAsset;
                cached.m_Resource = gpu;
                ++m_LastSyncStats.m_MeshUploads;
            }
            proxy.SetStaticMesh(meshAsset);
            proxy.m_Resource = std::move(gpu);
        }
        proxy.m_StaticMeshRevision = mesh.GetStaticMeshRevision();

        const auto material = mesh.GetLoadedMaterialHandle().IsValid()
                                  ? m_AssetManager->ResolveMaterial(mesh.GetLoadedMaterialHandle())
                                  : nullptr;
        const auto texture =
            [&](const Ant::Asset::MaterialAsset* source, Ant::Asset::MaterialTextureSlot slot)
                -> Ant::SharedPtr<Ant::Asset::TextureAsset> {
            if (!source)
                return {};
            const auto handle = source->GetLoadedTextureHandle(slot);
            return handle.IsValid() ? m_AssetManager->ResolveTexture(handle) : nullptr;
        };
        const auto uploadMaterial = [&](const auto& material, const auto& albedo,
                                        const auto& normal, const auto& orm, const auto& color)
            -> Ant::SharedPtr<MaterialRenderResource> {
            auto& cached = state.m_MaterialCache[MakeMaterialKey(material.Get(), albedo.Get(),
                                                                 normal.Get(), orm.Get(), color)];
            const bool matches = cached.m_Source.Lock().Get() == material.Get() &&
                                 cached.m_Albedo.Lock().Get() == albedo.Get() &&
                                 cached.m_Normal.Lock().Get() == normal.Get() &&
                                 cached.m_Orm.Lock().Get() == orm.Get();
            auto gpu = matches ? cached.m_Resource.Lock() : nullptr;
            if (!gpu)
            {
                gpu = Ant::MakeShared<MaterialRenderResource>();
                const auto name = actor.GetDebugLabel() + ".Material";
                const bool ok =
                    material ? gpu->Init(device, *material,
                                         MaterialTextureSet{albedo.Get(), normal.Get(), orm.Get()},
                                         mesh.GetMaterialRevision(), name)
                             : gpu->InitFallback(device, color, mesh.GetMaterialRevision(), name);
                if (!ok)
                {
                    return {};
                }
                cached.m_Source = material;
                cached.m_Albedo = albedo;
                cached.m_Normal = normal;
                cached.m_Orm = orm;
                cached.m_Resource = gpu;
                ++m_LastSyncStats.m_MaterialUploads;
            }
            return gpu;
        };
        using Ant::Asset::MaterialTextureSlot;
        const auto albedo = texture(material.Get(), MaterialTextureSlot::Albedo);
        const auto normal = texture(material.Get(), MaterialTextureSlot::Normal);
        const auto orm = texture(material.Get(), MaterialTextureSlot::Orm);
        const auto fallbackColor = mesh.GetMaterialReference().IsValid()
            ? LinearColor(1, 0, 1, 1) : mesh.GetMaterialBaseColor();
        if (!proxy.m_MaterialResource || proxy.m_Material != material ||
            proxy.m_AlbedoTexture != albedo || proxy.m_NormalTexture != normal ||
            proxy.m_OrmTexture != orm || proxy.m_MaterialRevision != mesh.GetMaterialRevision())
        {
            auto gpu = uploadMaterial(material, albedo, normal, orm, fallbackColor);
            if (!gpu)
                return false;
            proxy.SetMaterial(material);
            proxy.m_AlbedoTexture = albedo;
            proxy.m_NormalTexture = normal;
            proxy.m_OrmTexture = orm;
            proxy.m_MaterialResource = std::move(gpu);
            proxy.m_MaterialBaseColor = proxy.m_MaterialResource->GetBaseColor();
            proxy.m_MaterialRevision = mesh.GetMaterialRevision();
            updated = true;
        }
        const auto& sections = meshAsset->GetSections();
        proxy.m_SectionMaterials.resize(sections.size());
        for (std::size_t i = 0; i < sections.size(); ++i)
        {
            if (mesh.GetMaterialReference().IsValid() || material || !sections[i].m_Material.IsValid())
            {
                proxy.m_SectionMaterials[i] = proxy.m_MaterialResource;
                continue;
            }
            const auto handle = m_AssetManager->ResolveMeshSectionMaterial(mesh.GetLoadedStaticMeshHandle(), i);
            const auto source = handle.IsValid() ? m_AssetManager->ResolveMaterial(handle) : nullptr;
            auto resource = uploadMaterial(source,
                texture(source.Get(), MaterialTextureSlot::Albedo),
                texture(source.Get(), MaterialTextureSlot::Normal),
                texture(source.Get(), MaterialTextureSlot::Orm), LinearColor(1, 0, 1, 1));
            if (!resource)
                return false;
            updated |= proxy.m_SectionMaterials[i] != resource;
            proxy.m_SectionMaterials[i] = std::move(resource);
        }

        const auto* skeleton = meshAsset->GetSkeleton();
        const bool poseChanged = geometry || proxy.m_SkinPoseRevision != mesh.GetSkinPoseRevision();
        if (poseChanged)
        {
            Ant::SharedPtr<Ant::RHI::MeshSkinPalette> palette;
            const auto* pose = mesh.GetSkinPose();
            std::optional<Ant::Asset::MeshSkinPose> bindPose;
            if (skeleton && !pose)
            {
                bindPose = meshAsset->EvaluateSkinPose(Ant::Asset::BindPoseClip, 0, Ant::Asset::BindPoseClip, 0, 0);
                if (bindPose)
                    pose = &*bindPose;
            }
            if (skeleton && (!pose || pose->m_Matrices.size() != skeleton->m_Joints.size()))
                return false;
            if (skeleton)
            {
                static_assert(Ant::Asset::MaxMeshJoints == Ant::RHI::MaxSkinJoints);
                palette = Ant::MakeShared<Ant::RHI::MeshSkinPalette>();
                for (std::size_t joint = 0; joint < pose->m_Matrices.size(); ++joint)
                {
                    const auto& transform = pose->m_Matrices[joint];
                    const auto jointNormal = BuildNormalToWorld(transform).m_NormalToWorld;
                    for (int row = 0; row < 4; ++row)
                        for (int column = 0; column < 4; ++column)
                        {
                            palette->m_Matrices[joint][row * 4 + column] =
                                static_cast<float>(transform.At(row, column));
                            palette->m_NormalMatrices[joint][row * 4 + column] =
                                static_cast<float>(jointNormal.At(row, column));
                        }
                }
                proxy.m_PosedLocalBounds = pose->m_Bounds;
            }
            proxy.m_SkinPalette = palette;
            proxy.m_SkinPoseRevision = mesh.GetSkinPoseRevision();
            updated = true;
        }
        if (geometry || poseChanged || proxy.m_TransformRevision != mesh.GetTransformRevision())
        {
            const auto matrix = mesh.GetWorldTransform().ToMatrixWithScale();
            if (fresh)
            {
                proxy.m_LocalToWorld = proxy.m_PreviousLocalToWorld = matrix;
            }
            else if (proxy.SetLocalToWorld(matrix))
                proxy.m_LastMovedSerial = serial;
            const auto normalTransform = BuildNormalToWorld(matrix);
            proxy.m_NormalToWorld = normalTransform.m_NormalToWorld;
            if (normalTransform.m_bUsedSingularFallback &&
                (fresh || proxy.m_TransformRevision != mesh.GetTransformRevision()))
            {
                ANT_LOG(LogSceneRenderer, Warning,
                        "Singular normal transform fallback actor={} revision={}",
                        actor.GetDebugLabel(), mesh.GetTransformRevision());
            }
            proxy.m_WorldBounds = TransformRenderBounds(
                proxy.m_SkinPalette ? proxy.m_PosedLocalBounds : proxy.m_Resource->GetLocalBounds(), matrix);
            proxy.m_TransformRevision = mesh.GetTransformRevision();
            updated = true;
        }
        if (updated)
            ++m_LastSyncStats.m_PrimitivesUpdated;
        m_RenderScene.MarkSeen(proxy, serial);
        return true;
    }

    bool SceneRenderer::SyncWorld(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    try
    {
        auto& state = *m_State;
        const auto& changes = world.GetChangeJournal();
        const auto next = changes.GetCursor();
        const auto assetRevision = m_AssetManager ? m_AssetManager->GetMutationRevision() : 0;
        const auto bindingEpoch = Ant::Asset::MaterialAsset::GetBindingEpoch();
        if (state.m_Device != &device ||
            (state.m_Cursor.m_World && state.m_Cursor.m_World != next.m_World))
            Reset();
        state.m_Device = &device;
        m_LastSyncStats = {};
        const auto serial = m_RenderScene.BeginSync();
        state.m_Dirty.clear();
        bool full = state.m_AssetRevision != assetRevision ||
                    state.m_BindingEpoch != bindingEpoch ||
                    !changes.VisitSince(state.m_Cursor,
                                        [&](ActorHandle actor) { state.m_Dirty.push_back(actor); });
        m_LastSyncStats.m_FullScan = full;
        bool success = true;

        auto updateActor = [&](const Ant::Scene::Actor& actor) {
            ++m_LastSyncStats.m_ActorsVisited;
            if (actor.IsPendingKill())
                return;
            actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                if (!success || !component.IsActive())
                    return;
                const RenderPrimitiveKey key{actor.GetHandle(), component.GetHandle()};
                if (const auto* c = dynamic_cast<const Ant::Scene::CameraComponent*>(&component))
                {
                    auto& cp = state.m_Cameras[key];
                    cp.m_Seen = serial;
                    cp.m_Camera.m_WorldTransform = c->GetWorldTransform();
                    cp.m_Camera.m_ViewMatrix = c->BuildViewMatrix();
                    cp.m_Fov = c->GetFieldOfViewYDegrees();
                    cp.m_Aspect = c->GetAspectRatio();
                    cp.m_Near = c->GetNearClipPlane();
                    cp.m_Far = c->GetFarClipPlane();
                    return;
                }
                if (const auto* light =
                        dynamic_cast<const Ant::Scene::DirectionalLightComponent*>(&component))
                {
                    if (!light->IsLightEnabled())
                        return;
                    auto& lp = state.m_Lights[key];
                    lp.m_Seen = serial;
                    lp.m_Light.m_bEnabled = true;
                    lp.m_Light.m_Color = light->GetLightColor();
                    lp.m_Light.m_Direction = light->GetDirection();
                    lp.m_Light.m_Intensity = light->GetIntensity();
                    lp.m_Shadow = light->GetLightingSettings();
                    return;
                }
                if (const auto* sky =
                        dynamic_cast<const Ant::Scene::SkyLightComponent*>(&component))
                {
                    state.m_Skies[key] = {sky->GetLightingSettings(), sky->GetLoadedEnvironmentHandle(), serial};
                    return;
                }
                if (const auto* local = dynamic_cast<const Ant::Scene::PointLightComponent*>(&component))
                {
                    const auto& settings = local->GetLightingSettings();
                    if (!settings.m_Enabled)
                        return;
                    const auto* spot = dynamic_cast<const Ant::Scene::SpotLightComponent*>(local);
                    const float radians = 3.14159265f / 180.0f;
                    auto& light = state.m_LocalLights[key];
                    light.m_Seen = serial;
                    light.m_Light = {
                        .m_Position = local->GetWorldTransform().GetLocation(),
                        .m_Direction = spot ? spot->GetDirection() : Vector3::ForwardVector(),
                        .m_Color = settings.m_Color,
                        .m_Intensity = settings.m_Intensity,
                        .m_Range = settings.m_Range,
                        .m_InnerConeCosine = std::cos(std::min(settings.m_InnerConeAngle, settings.m_OuterConeAngle) * radians),
                        .m_OuterConeCosine = std::cos(settings.m_OuterConeAngle * radians),
                        .m_bSpot = spot != nullptr,
                    };
                    return;
                }
                if (const auto* mesh =
                        dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component))
                    success = UpdateMeshProxy(device, actor, *mesh, serial);
            });
        };
        auto clean = [&](ActorHandle actor) {
            m_LastSyncStats.m_PrimitivesRemoved +=
                actor.IsValid() ? m_RenderScene.RemoveUnseenForActor(actor, serial)
                                : m_RenderScene.RemoveUnseen(serial);
            RemoveObsolete(state.m_Cameras, actor, serial);
            RemoveObsolete(state.m_Lights, actor, serial);
            RemoveObsolete(state.m_Skies, actor, serial);
            RemoveObsolete(state.m_LocalLights, actor, serial);
        };
        if (full)
        {
            world.ForEachActor(updateActor);
            if (success)
                clean({});
        }
        else if (!state.m_Dirty.empty())
        {
            std::sort(state.m_Dirty.begin(), state.m_Dirty.end(), [](ActorHandle a, ActorHandle b) {
                return std::tie(a.m_Index, a.m_Generation) < std::tie(b.m_Index, b.m_Generation);
            });
            const auto end = std::unique(state.m_Dirty.begin(), state.m_Dirty.end());
            for (auto it = state.m_Dirty.begin(); it != end && success; ++it)
            {
                if (const auto* actor = world.ResolveActor(*it))
                    updateActor(*actor);
                if (success)
                    clean(*it);
            }
        }
        if (!success)
        {
            Reset();
            return false;
        }
        if (state.m_MeshCache.size() + state.m_MaterialCache.size() >
            2 * m_RenderScene.GetPrimitiveCount() + 64)
        {
            std::erase_if(state.m_MeshCache,
                          [](const auto& entry) { return !entry.second.m_Resource.Lock(); });
            std::erase_if(state.m_MaterialCache,
                          [](const auto& entry) { return !entry.second.m_Resource.Lock(); });
        }
        state.m_Cursor = next;
        state.m_AssetRevision = assetRevision;
        state.m_BindingEpoch = bindingEpoch;
        const auto previousView = m_Camera.m_ViewProjectionMatrix;
        state.m_PreviousOrigin = m_Camera.m_WorldTransform.GetLocation();
        const auto nextCamera =
            state.m_Cameras.empty() ? RenderPrimitiveKey{} : state.m_Cameras.begin()->first;
        const bool hadCamera = m_bHasCamera && nextCamera == state.m_ActiveCamera;
        state.m_ActiveCamera = nextCamera;
        m_bHasCamera = !state.m_Cameras.empty();
        if (m_bHasCamera)
        {
            const auto& cp = state.m_Cameras.begin()->second;
            m_Camera = cp.m_Camera;
            const double aspect = m_ViewportWidth && m_ViewportHeight
                                      ? static_cast<double>(m_ViewportWidth) / m_ViewportHeight
                                      : cp.m_Aspect;
            m_Camera.m_ProjectionMatrix =
                Matrix4x4::PerspectiveFovLH(cp.m_Fov, aspect, cp.m_Near, cp.m_Far);
            m_Camera.m_ViewProjectionMatrix = m_Camera.m_ViewMatrix * m_Camera.m_ProjectionMatrix;
            m_Camera.m_ViewportWidth = static_cast<float>(m_ViewportWidth);
            m_Camera.m_ViewportHeight = static_cast<float>(m_ViewportHeight);
        }
        else
            m_Camera = RenderCamera{};
        m_Camera.m_PreviousViewProjectionMatrix =
            hadCamera ? previousView : m_Camera.m_ViewProjectionMatrix;
        if (!hadCamera)
            state.m_PreviousOrigin = m_Camera.m_WorldTransform.GetLocation();
        m_ForwardLightUniformData = state.m_Lights.empty() ? ForwardLightUniformData::Disabled()
                                                           : state.m_Lights.begin()->second.m_Light;
        state.m_Shadow = state.m_Lights.empty() ? Ant::Scene::DirectionalShadowSettings{}
                                                : state.m_Lights.begin()->second.m_Shadow;
        if (!state.m_Skies.empty())
        {
            const auto& sky = state.m_Skies.begin()->second.m_Light;
            m_ForwardLightUniformData.m_SkyColor = sky.m_SkyColor;
            m_ForwardLightUniformData.m_GroundColor = sky.m_GroundColor;
            m_ForwardLightUniformData.m_AmbientIntensity = sky.m_Intensity;
        }
        m_ForwardLightUniformData.m_DebugView = state.m_DebugView;
        m_LastSyncStats.m_LightCount = state.m_Lights.size() + state.m_Skies.size() + state.m_LocalLights.size();
        m_LastSyncStats.m_ProxyPayloadBytes =
            m_RenderScene.GetPrimitiveCount() * sizeof(RenderPrimitive) +
            state.m_Lights.size() * sizeof(LightProxy) + state.m_Skies.size() * sizeof(SkyProxy) +
            state.m_Cameras.size() * sizeof(CameraProxy) + state.m_LocalLights.size() * sizeof(LocalLightProxy);
        return true;
    }

    catch (...)
    {
        Reset();
        throw;
    }

    void SceneRenderer::Reset() noexcept
    {
        m_RenderScene.Reset();
        m_State->m_Cursor = {};
        m_State->m_Device = nullptr;
        m_State->m_Cameras.clear();
        m_State->m_Lights.clear();
        m_State->m_Skies.clear();
        m_State->m_LocalLights.clear();
        m_State->m_EnvironmentSource.Reset();
        m_State->m_EnvironmentTexture.Reset();
        m_State->m_MeshCache.clear();
        m_State->m_MaterialCache.clear();
        m_State->m_Visible.m_Ids.clear();
        m_State->m_LastSubmission.Reset();
        m_State->m_ShadowPreviewMesh.Reset();
        m_LastSyncStats = {};
        m_LastRenderStats = {};
        m_Camera = {};
        m_bHasCamera = false;
        m_ForwardLightUniformData = ForwardLightUniformData::Disabled();
    }
    void SceneRenderer::SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        m_ViewportWidth = width;
        m_ViewportHeight = height;
    }
    void SceneRenderer::SetLightingDebugView(LightingDebugView view) noexcept
    {
        m_State->m_DebugView = view;
        m_ForwardLightUniformData.m_DebugView = view;
    }
    void SceneRenderer::SetLightingOptions(const SceneLightingOptions& options)
    {
        m_State->m_LightingOptions = options;
    }
    void SceneRenderer::SetSelectedActor(ActorHandle actor) noexcept
    {
        m_State->m_Selected = actor;
    }
    void SceneRenderer::QueryVisibility(const Matrix4x4& vp, VisiblePrimitiveList& list) const
    {
        CullRenderScene(m_RenderScene, vp, true, list);
    }

    bool SceneRenderer::HasCamera() const noexcept
    {
        return m_bHasCamera;
    }
    const RenderCamera* SceneRenderer::GetCamera() const noexcept
    {
        return m_bHasCamera ? &m_Camera : nullptr;
    }
    std::size_t SceneRenderer::GetStaticMeshDrawCount() const noexcept
    {
        return m_RenderScene.GetPrimitiveCount();
    }
    const SceneRenderStats& SceneRenderer::GetLastRenderStats() const noexcept
    {
        return m_State->m_LastSubmission ? m_State->m_LastSubmission->m_Stats : m_LastRenderStats;
    }

    Ant::SharedPtr<SceneDrawSubmission> SceneRenderer::PrepareView(
        const SceneBasePassGraphDesc* desc, bool withShadow) const
    {
        auto& state = *m_State;
        auto& last = state.m_LastSubmission;
        // Graph callbacks retain their own immutable packet data. Reuse its
        // storage only after every older graph has released it.
        if (!last || !last.IsUnique())
            last = Ant::MakeShared<SceneDrawSubmission>();
        const bool overrideView = desc && desc->m_ViewOverride;
        auto camera = overrideView ? *desc->m_ViewOverride : m_Camera;
        if (desc && desc->m_Viewport.m_Width > 0 && desc->m_Viewport.m_Height > 0)
        {
            camera.m_ViewportWidth = desc->m_Viewport.m_Width;
            camera.m_ViewportHeight = desc->m_Viewport.m_Height;
        }
        const auto previousOrigin =
            overrideView
                ? desc->m_PreviousViewOrigin.value_or(camera.m_WorldTransform.GetLocation())
                : m_State->m_PreviousOrigin;
        auto light = m_ForwardLightUniformData;
        const auto& options = state.m_LightingOptions;
        auto environment = options.m_Environment;
        if (!environment && !state.m_Skies.empty() && m_AssetManager)
        {
            const auto handle = state.m_Skies.begin()->second.m_Environment;
            if (handle.IsValid())
                environment = m_AssetManager->ResolveTexture(handle);
        }
        if (state.m_EnvironmentSource != environment)
        {
            Ant::SharedPtr<const SceneEnvironmentTexture> uploaded;
            if (environment && state.m_Device)
            {
                auto texture = UploadSampledTexture(*state.m_Device, *environment, "SceneEnvironment");
                if (!texture)
                    throw std::runtime_error("could not upload the scene environment texture");
                uploaded = Ant::MakeShared<SceneEnvironmentTexture>(std::move(texture));
            }
            state.m_EnvironmentSource = environment;
            state.m_EnvironmentTexture = std::move(uploaded);
        }
        const bool hasEnvironment = options.m_bEnableEnvironment && state.m_EnvironmentTexture;
        if (hasEnvironment && state.m_Skies.empty())
            light.m_AmbientIntensity = 1.0f;
        light.m_bUseUnlitFallback = state.m_Lights.empty() && state.m_Skies.empty() &&
            state.m_LocalLights.empty() && options.m_LocalLights.empty() && !environment;
        if (!options.m_bEnableEnvironment)
            light.m_AmbientIntensity = 0;
        if (!options.m_bEnableDirect)
            light.m_bEnabled = false;
        else
        {
            auto& candidates = state.m_ViewLightScratch;
            candidates.clear();
            const auto origin = camera.m_WorldTransform.GetLocation();
            auto appendLight = [&](LocalLight local) {
                local.m_Position = local.m_Position - origin;
                if (std::isfinite(local.m_Range) && local.m_Range > 0 &&
                    std::isfinite(local.m_Intensity) && local.m_Intensity > 0 &&
                    std::isfinite(local.m_Position.LengthSquared()) &&
                    std::isfinite(local.m_Color.R()) && local.m_Color.R() >= 0 &&
                    std::isfinite(local.m_Color.G()) && local.m_Color.G() >= 0 &&
                    std::isfinite(local.m_Color.B()) && local.m_Color.B() >= 0 &&
                    (!local.m_bSpot || (std::isfinite(local.m_Direction.LengthSquared()) &&
                        !local.m_Direction.IsNearlyZero() && std::isfinite(local.m_InnerConeCosine) &&
                        std::isfinite(local.m_OuterConeCosine))))
                    candidates.push_back(local);
            };
            for (const auto& [key, proxy] : state.m_LocalLights)
                appendLight(proxy.m_Light);
            for (const auto& local : options.m_LocalLights)
                appendLight(local);
            light.m_LocalLightCount = std::min(light.m_LocalLights.size(), candidates.size());
            std::stable_sort(candidates.begin(), candidates.end(), [](const LocalLight& a, const LocalLight& b) {
                return a.m_Position.LengthSquared() / (static_cast<double>(a.m_Range) * a.m_Range) <
                       b.m_Position.LengthSquared() / (static_cast<double>(b.m_Range) * b.m_Range);
            });
            std::copy_n(candidates.begin(), light.m_LocalLightCount, light.m_LocalLights.begin());
        }
        last->Prepare(m_RenderScene, camera, overrideView || m_bHasCamera, previousOrigin,
                      state.m_Selected, light,
                      withShadow ? state.m_Shadow : Ant::Scene::DirectionalShadowSettings{},
                      state.m_Visible);
        const float exposure = std::isfinite(options.m_ExposureEV)
            ? std::clamp(options.m_ExposureEV, -16.0f, 16.0f) : 0.0f;
        // Legacy unlit material values already represent the display color.
        const bool requiresHdr = !light.m_bUseUnlitFallback || exposure != 0;
        const bool hdr = requiresHdr && desc && desc->m_Viewport.m_Width >= 1 &&
            desc->m_Viewport.m_Height >= 1 && state.m_Device && state.m_Device->SupportsHdrPostProcess();
        last->SetOutput(hasEnvironment ? state.m_EnvironmentTexture : nullptr, hdr, exposure);
        if (withShadow && m_State->m_DebugView == LightingDebugView::ShadowMap)
        {
            if (!m_State->m_ShadowPreviewMesh)
            {
                const Ant::Math::Vector3 normal(0, 0, -1);
                Ant::Asset::StaticMeshAsset triangle({{{-1, -1, .5}, {0, 1}, normal},
                                                      {{-1, 3, .5}, {0, -1}, normal},
                                                      {{3, -1, .5}, {2, 1}, normal}},
                                                     {0, 1, 2});
                auto uploaded = Ant::MakeShared<StaticMeshRenderResource>();
                if (!m_State->m_Device ||
                    !uploaded->Init(*m_State->m_Device, triangle, "ShadowPreviewTriangle"))
                    throw std::runtime_error("could not upload the shadow preview triangle");
                m_State->m_ShadowPreviewMesh = std::move(uploaded);
            }
            last->DisplayShadowMap(m_State->m_ShadowPreviewMesh);
        }
        return last;
    }

    void SceneRenderer::Draw(Ant::RHI::IRHIGraphicsEncoder& encoder) const
    {
        auto packets = PrepareView(nullptr, false);
        packets->DrawBase(encoder);
    }

    void SceneRenderer::AddBasePass(RenderGraphBuilder& graph,
                                    const SceneBasePassGraphDesc& desc) const
    {
        auto packets = PrepareView(&desc, true);
        packets->AddPasses(graph, desc, packets);
    }
} // namespace Ant::Render
