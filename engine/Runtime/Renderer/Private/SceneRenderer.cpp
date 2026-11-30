#include "SceneRenderer.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "AssetManager.h"
#include "BasePassProcessor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "MaterialRenderResource.h"
#include "MeshBatch.h"
#include "PrimitiveUniformData.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "ViewUniformData.h"
#include "World.h"

#include "Logging/Log.h"
#include "Math/Bounds.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSceneRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        struct RenderFrustum
        {
            std::array<Ant::Math::Plane, 6> m_Planes;
            std::size_t m_PlaneCount = 0;
        };

        struct VisiblePrimitive
        {
            const RenderPrimitive* m_Primitive = nullptr;
            Ant::Math::Bounds m_WorldBounds;
        };

        Ant::Math::Bounds TransformBounds(
            const Ant::Math::Bounds& localBounds,
            const Ant::Math::Matrix4x4& localToWorld) noexcept
        {
            const Ant::Math::Box localBox = localBounds.ToBox();
            const Ant::Math::Vector3 min = localBox.Min();
            const Ant::Math::Vector3 max = localBox.Max();
            const std::array<Ant::Math::Vector3, 8> corners = {
                Ant::Math::Vector3(min.X(), min.Y(), min.Z()),
                Ant::Math::Vector3(max.X(), min.Y(), min.Z()),
                Ant::Math::Vector3(min.X(), max.Y(), min.Z()),
                Ant::Math::Vector3(max.X(), max.Y(), min.Z()),
                Ant::Math::Vector3(min.X(), min.Y(), max.Z()),
                Ant::Math::Vector3(max.X(), min.Y(), max.Z()),
                Ant::Math::Vector3(min.X(), max.Y(), max.Z()),
                Ant::Math::Vector3(max.X(), max.Y(), max.Z()),
            };

            Ant::Math::Box worldBox(
                localToWorld.TransformPoint(corners.front()),
                localToWorld.TransformPoint(corners.front()));
            for (const Ant::Math::Vector3& corner : corners)
            {
                worldBox.Include(localToWorld.TransformPoint(corner));
            }

            return Ant::Math::Bounds::FromBox(worldBox);
        }

        RenderFrustum BuildRenderFrustum(const Ant::Math::Matrix4x4& viewProjection) noexcept
        {
            RenderFrustum frustum;
            Ant::Math::Plane plane;
            if (viewProjection.GetFrustumLeftPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }
            if (viewProjection.GetFrustumRightPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }
            if (viewProjection.GetFrustumTopPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }
            if (viewProjection.GetFrustumBottomPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }
            if (viewProjection.GetFrustumNearPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }
            if (viewProjection.GetFrustumFarPlane(plane))
            {
                frustum.m_Planes[frustum.m_PlaneCount++] = plane;
            }

            return frustum;
        }

        bool IntersectsFrustum(
            const RenderFrustum& frustum,
            const Ant::Math::Bounds& bounds) noexcept
        {
            const Ant::Math::Vector3& origin = bounds.Origin();
            const double radius = static_cast<double>(bounds.SphereRadius());
            for (std::size_t planeIndex = 0; planeIndex < frustum.m_PlaneCount; ++planeIndex)
            {
                if (frustum.m_Planes[planeIndex].SignedDistanceTo(origin) < -radius)
                {
                    return false;
                }
            }

            return true;
        }

        bool RebuildMaterialResource(
            Ant::RHI::IRHIDevice& device,
            RenderPrimitive& primitive,
            const Ant::Scene::StaticMeshComponent& staticMeshComponent,
            Ant::SharedPtr<const Ant::Asset::MaterialAsset> material,
            Ant::SharedPtr<const Ant::Asset::TextureAsset> albedoTexture,
            const std::string& debugName)
        {
            auto materialResource = Ant::MakeUnique<MaterialRenderResource>();
            const std::uint64_t materialRevision =
                staticMeshComponent.GetMaterialRevision();
            const std::string materialDebugName = debugName + ".Material";

            const bool bInitialized = material != nullptr
                ? materialResource->Init(
                    device,
                    *material,
                    albedoTexture.Get(),
                    materialRevision,
                    materialDebugName)
                : materialResource->InitFallback(
                    device,
                    staticMeshComponent.GetMaterialBaseColor(),
                    materialRevision,
                    materialDebugName);
            if (!bInitialized)
            {
                return false;
            }

            primitive.SetMaterial(material);
            primitive.m_AlbedoTexture = std::move(albedoTexture);
            primitive.AddDirtyFlag(RenderPrimitiveDirtyFlags::Material);
            primitive.m_MaterialResource = std::move(materialResource);
            primitive.m_MaterialBaseColor = primitive.m_MaterialResource->GetBaseColor();
            primitive.m_MaterialRevision = materialRevision;
            return true;
        }

        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> ResolveStaticMesh(
            const Ant::Asset::AssetManager* assetManager,
            Ant::Asset::AssetHandle handle) noexcept
        {
            return assetManager != nullptr && handle.IsValid()
                ? assetManager->ResolveStaticMesh(handle)
                : nullptr;
        }

        Ant::SharedPtr<Ant::Asset::MaterialAsset> ResolveMaterial(
            const Ant::Asset::AssetManager* assetManager,
            Ant::Asset::AssetHandle handle) noexcept
        {
            return assetManager != nullptr && handle.IsValid()
                ? assetManager->ResolveMaterial(handle)
                : nullptr;
        }

        Ant::SharedPtr<Ant::Asset::TextureAsset> ResolveMaterialAlbedoTexture(
            const Ant::Asset::AssetManager* assetManager,
            const Ant::Asset::MaterialAsset* material) noexcept
        {
            if (assetManager == nullptr || material == nullptr)
            {
                return nullptr;
            }

            const Ant::Asset::AssetHandle textureHandle =
                material->GetLoadedAlbedoTextureHandle();
            return textureHandle.IsValid()
                ? assetManager->ResolveTexture(textureHandle)
                : nullptr;
        }
    }

    SceneRenderer::SceneRenderer() = default;

    SceneRenderer::~SceneRenderer() = default;

    bool SceneRenderer::Build(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        Reset();
        return SyncWorld(device, world);
    }

    void SceneRenderer::SetAssetManager(const Ant::Asset::AssetManager* assetManager) noexcept
    {
        m_AssetManager = assetManager;
    }

    bool SceneRenderer::SyncWorld(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        const std::uint64_t syncSerial = m_RenderScene.BeginSync();
        RenderCamera camera;
        ForwardLightUniformData forwardLightUniformData = ForwardLightUniformData::Disabled();
        bool bHasCamera = false;
        bool bHasForwardLight = false;
        bool bSuccess = true;
        std::size_t staticMeshIndex = 0;

        world.ForEachActor(
            [&](const Ant::Scene::Actor& actor)
            {
                actor.ForEachComponent(
                    [&](const Ant::Scene::ActorComponent& component)
                    {
                        if (!bSuccess || !component.IsActive())
                        {
                            return;
                        }

                        if (!bHasCamera)
                        {
                            if (const auto* cameraComponent = dynamic_cast<const Ant::Scene::CameraComponent*>(&component))
                            {
                                camera.m_WorldTransform = cameraComponent->GetWorldTransform();
                                camera.m_ViewMatrix = cameraComponent->BuildViewMatrix();
                                const bool bHasViewportOverride =
                                    m_ViewportWidth > 0 && m_ViewportHeight > 0;
                                const double aspectRatio = bHasViewportOverride
                                    ? static_cast<double>(m_ViewportWidth) /
                                        static_cast<double>(m_ViewportHeight)
                                    : cameraComponent->GetAspectRatio();
                                camera.m_ProjectionMatrix = Ant::Math::Matrix4x4::PerspectiveFovLH(
                                    cameraComponent->GetFieldOfViewYDegrees(),
                                    aspectRatio,
                                    cameraComponent->GetNearClipPlane(),
                                    cameraComponent->GetFarClipPlane());
                                camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
                                camera.m_PreviousViewProjectionMatrix =
                                    m_bHasCamera ? m_Camera.m_ViewProjectionMatrix : camera.m_ViewProjectionMatrix;
                                camera.m_ViewportWidth = bHasViewportOverride
                                    ? static_cast<float>(m_ViewportWidth)
                                    : 0.0f;
                                camera.m_ViewportHeight = bHasViewportOverride
                                    ? static_cast<float>(m_ViewportHeight)
                                    : 0.0f;
                                bHasCamera = true;
                                return;
                            }
                        }

                        if (!bHasForwardLight)
                        {
                            if (const auto* directionalLight =
                                    dynamic_cast<const Ant::Scene::DirectionalLightComponent*>(&component);
                                directionalLight != nullptr && directionalLight->IsLightEnabled())
                            {
                                forwardLightUniformData.m_Direction = directionalLight->GetDirection();
                                forwardLightUniformData.m_Color = directionalLight->GetLightColor();
                                forwardLightUniformData.m_Intensity = directionalLight->GetIntensity();
                                forwardLightUniformData.m_bEnabled = true;
                                bHasForwardLight = true;
                                return;
                            }
                        }

                        const auto* staticMeshComponent = dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component);
                        if (staticMeshComponent == nullptr)
                        {
                            return;
                        }

                        Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> meshAsset =
                            ResolveStaticMesh(
                                m_AssetManager,
                                staticMeshComponent->GetLoadedStaticMeshHandle());
                        if (meshAsset == nullptr)
                        {
                            return;
                        }
                        Ant::SharedPtr<const Ant::Asset::MaterialAsset> materialAsset =
                            ResolveMaterial(
                                m_AssetManager,
                                staticMeshComponent->GetLoadedMaterialHandle());
                        Ant::SharedPtr<const Ant::Asset::TextureAsset> albedoTexture =
                            ResolveMaterialAlbedoTexture(m_AssetManager, materialAsset.Get());

                        const RenderPrimitiveKey key{
                            .m_Actor = actor.GetHandle(),
                            .m_Component = staticMeshComponent->GetHandle(),
                        };
                        const std::string debugName =
                            actor.GetDebugLabel() + ".StaticMesh" + std::to_string(staticMeshIndex);
                        const Ant::Math::Matrix4x4 localToWorld =
                            staticMeshComponent->GetWorldTransform().ToMatrixWithScale();
                        const std::uint64_t transformRevision =
                            staticMeshComponent->GetTransformRevision();

                        RenderPrimitive* primitive = m_RenderScene.FindPrimitive(key);
                        if (primitive == nullptr)
                        {
                            auto resource = Ant::MakeUnique<StaticMeshRenderResource>();
                            if (!resource->Init(device, *meshAsset, debugName))
                            {
                                bSuccess = false;
                                return;
                            }

                            primitive = &m_RenderScene.AddPrimitive(key);
                            primitive->m_StaticMesh = meshAsset;
                            primitive->m_Resource = std::move(resource);
                            primitive->m_LocalToWorld = localToWorld;
                            primitive->m_PreviousLocalToWorld = localToWorld;
                            const NormalToWorldResult normalResult = BuildNormalToWorld(localToWorld);
                            primitive->m_NormalToWorld = normalResult.m_NormalToWorld;
                            primitive->m_TransformRevision = transformRevision;
                            if (normalResult.m_bUsedSingularFallback)
                            {
                                ANT_LOG(
                                    LogSceneRenderer,
                                    Warning,
                                    "Singular normal transform fallback actor={} revision={}",
                                    actor.GetDebugLabel(),
                                    transformRevision);
                            }
                            primitive->m_StaticMeshRevision = staticMeshComponent->GetStaticMeshRevision();
                            if (!RebuildMaterialResource(
                                    device,
                                    *primitive,
                                    *staticMeshComponent,
                                    materialAsset,
                                    albedoTexture,
                                    debugName))
                            {
                                bSuccess = false;
                                return;
                            }
                        }
                        else
                        {
                            const bool bNeedsResourceRebuild =
                                primitive->m_StaticMesh != meshAsset ||
                                primitive->m_StaticMeshRevision != staticMeshComponent->GetStaticMeshRevision() ||
                                primitive->m_Resource == nullptr ||
                                !primitive->m_Resource->IsValid();
                            if (bNeedsResourceRebuild)
                            {
                                auto resource = Ant::MakeUnique<StaticMeshRenderResource>();
                                if (!resource->Init(device, *meshAsset, debugName))
                                {
                                    bSuccess = false;
                                    return;
                                }

                                primitive->SetStaticMesh(meshAsset);
                                primitive->m_Resource = std::move(resource);
                                primitive->m_StaticMeshRevision = staticMeshComponent->GetStaticMeshRevision();
                            }

                            const bool bNeedsMaterialRebuild =
                                primitive->m_Material != materialAsset ||
                                primitive->m_AlbedoTexture != albedoTexture ||
                                primitive->m_MaterialRevision != staticMeshComponent->GetMaterialRevision() ||
                                primitive->m_MaterialResource == nullptr ||
                                !primitive->m_MaterialResource->IsValid();
                            if (bNeedsMaterialRebuild)
                            {
                                if (!RebuildMaterialResource(
                                        device,
                                        *primitive,
                                        *staticMeshComponent,
                                        materialAsset,
                                        albedoTexture,
                                        debugName))
                                {
                                    bSuccess = false;
                                    return;
                                }
                            }

                            if (primitive->m_TransformRevision != transformRevision)
                            {
                                primitive->SetLocalToWorld(localToWorld);
                                const NormalToWorldResult normalResult = BuildNormalToWorld(localToWorld);
                                primitive->m_NormalToWorld = normalResult.m_NormalToWorld;
                                primitive->m_TransformRevision = transformRevision;
                                if (normalResult.m_bUsedSingularFallback)
                                {
                                    ANT_LOG(
                                        LogSceneRenderer,
                                        Warning,
                                        "Singular normal transform fallback actor={} revision={}",
                                        actor.GetDebugLabel(),
                                        transformRevision);
                                }
                            }
                            else
                            {
                                primitive->m_PreviousLocalToWorld = primitive->m_LocalToWorld;
                            }
                        }

                        m_RenderScene.MarkSeen(*primitive, syncSerial);
                        ++staticMeshIndex;
                    });
            });

        if (!bSuccess)
        {
            return false;
        }

        m_RenderScene.RemoveUnseen(syncSerial);
        m_Camera = camera;
        m_ForwardLightUniformData = forwardLightUniformData;
        m_bHasCamera = bHasCamera;
        return true;
    }

    void SceneRenderer::Reset() noexcept
    {
        m_RenderScene.Reset();
        m_Camera = RenderCamera();
        m_ForwardLightUniformData = ForwardLightUniformData::Disabled();
        m_LastRenderStats = SceneRenderStats();
        m_bHasCamera = false;
    }

    void SceneRenderer::SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        m_ViewportWidth = width;
        m_ViewportHeight = height;
    }

    void SceneRenderer::Draw(Ant::RHI::IRHICommandList& commandList) const
    {
        const BasePassProcessor basePassProcessor;
        const ViewUniformData viewUniformData = ViewUniformData::FromCamera(m_Camera);
        const RenderFrustum frustum = BuildRenderFrustum(m_Camera.m_ViewProjectionMatrix);
        std::vector<VisiblePrimitive> visiblePrimitives;

        m_LastRenderStats = SceneRenderStats();
        m_LastRenderStats.m_PrimitiveCount = m_RenderScene.GetPrimitiveCount();
        m_RenderScene.ForEachPrimitive(
            [&](const RenderPrimitive& primitive)
            {
                if (primitive.m_Resource != nullptr && primitive.m_Resource->IsValid())
                {
                    const Ant::Math::Bounds worldBounds =
                        TransformBounds(primitive.m_Resource->GetLocalBounds(), primitive.m_LocalToWorld);
                    if (!m_bHasCamera || IntersectsFrustum(frustum, worldBounds))
                    {
                        visiblePrimitives.push_back(VisiblePrimitive{
                            .m_Primitive = &primitive,
                            .m_WorldBounds = worldBounds,
                        });
                    }
                }
            });

        m_LastRenderStats.m_VisiblePrimitiveCount = visiblePrimitives.size();
        for (const VisiblePrimitive& visiblePrimitive : visiblePrimitives)
        {
            const RenderPrimitive& primitive = *visiblePrimitive.m_Primitive;
            RenderMesh mesh = primitive.m_Resource->GetRenderMesh();
            mesh.m_LocalToWorld = primitive.m_LocalToWorld;
            const PrimitiveUniformData primitiveUniformData{
                .m_LocalToWorld = primitive.m_LocalToWorld,
                .m_NormalToWorld = primitive.m_NormalToWorld,
                .m_PreviousLocalToWorld = primitive.m_PreviousLocalToWorld,
                .m_BoundsOrigin = visiblePrimitive.m_WorldBounds.Origin(),
                .m_BoundsExtent = visiblePrimitive.m_WorldBounds.BoxExtent(),
                .m_BoundsRadius = static_cast<float>(visiblePrimitive.m_WorldBounds.SphereRadius()),
                .m_PrimitiveIndex = primitive.m_Id.m_Index,
                .m_PrimitiveGeneration = primitive.m_Id.m_Generation,
            };
            Ant::Math::LinearColor materialBaseColor = primitive.m_MaterialBaseColor;
            Ant::RHI::MaterialBinding materialBinding;
            if (primitive.m_MaterialResource != nullptr && primitive.m_MaterialResource->IsValid())
            {
                materialBaseColor = primitive.m_MaterialResource->GetBaseColor();
                materialBinding = primitive.m_MaterialResource->GetBinding();
            }
            const MeshMaterialData material{
                .m_BaseColor = materialBaseColor,
                .m_Binding = materialBinding,
                .m_Flags = static_cast<std::uint32_t>(materialBinding.m_Flags),
            };
            const MeshBatch batch{
                .m_Mesh = &mesh,
                .m_PrimitiveUniformData = &primitiveUniformData,
                .m_Material = &material,
                .m_PassFlags = MeshPassFlags::BasePass,
            };
            if (basePassProcessor.Submit(commandList, viewUniformData, m_ForwardLightUniformData, batch))
            {
                ++m_LastRenderStats.m_DrawCount;
                m_LastRenderStats.m_UniformUploadBytes += sizeof(Ant::RHI::MeshUniformData);
            }
        }
    }

    void SceneRenderer::AddBasePass(
        Ant::Render::RenderGraphBuilder& graph,
        const SceneBasePassGraphDesc& desc) const
    {
        Ant::Render::RenderGraphRasterPassDesc passDesc;
        passDesc.m_Name = desc.m_DebugName;
        passDesc.m_ColorTarget = desc.m_ColorTarget;
        passDesc.m_SwapChainTarget = desc.m_SwapChainTarget;
        passDesc.m_ColorClear = desc.m_ClearColor;
        passDesc.m_DepthAttachment = desc.m_DepthAttachment;
        passDesc.m_Viewport = desc.m_Viewport;

        graph.AddRasterPass(
            std::move(passDesc),
            [this](Ant::RHI::IRHICommandList& commandList)
            {
                Draw(commandList);
            });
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
        return m_LastRenderStats;
    }
}
