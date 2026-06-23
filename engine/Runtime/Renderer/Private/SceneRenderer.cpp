#include "SceneRenderer.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "CameraComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "World.h"

#include <memory>
#include <string>
#include <utility>

namespace Ant::Render
{
    SceneRenderer::SceneRenderer() = default;

    SceneRenderer::~SceneRenderer() = default;

    bool SceneRenderer::Build(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        std::vector<std::unique_ptr<StaticMeshRenderResource>> staticMeshResources;
        RenderCamera camera;
        bool bHasCamera = false;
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
                                camera.m_ViewProjectionMatrix = cameraComponent->BuildViewProjectionMatrix();
                                bHasCamera = true;
                                return;
                            }
                        }

                        const auto* staticMeshComponent = dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component);
                        if (staticMeshComponent == nullptr || !staticMeshComponent->HasStaticMesh())
                        {
                            return;
                        }

                        std::shared_ptr<const Ant::Asset::StaticMeshAsset> meshAsset =
                            staticMeshComponent->GetStaticMesh();
                        if (meshAsset == nullptr)
                        {
                            return;
                        }

                        auto resource = std::make_unique<StaticMeshRenderResource>();
                        const std::string debugName =
                            actor.GetDebugLabel() + ".StaticMesh" + std::to_string(staticMeshIndex);
                        if (!resource->Init(device, *meshAsset, debugName))
                        {
                            bSuccess = false;
                            return;
                        }

                        ++staticMeshIndex;
                        staticMeshResources.push_back(std::move(resource));
                    });
            });

        if (!bSuccess)
        {
            return false;
        }

        Reset();
        m_StaticMeshResources = std::move(staticMeshResources);
        m_Camera = camera;
        m_bHasCamera = bHasCamera;
        return true;
    }

    void SceneRenderer::Reset() noexcept
    {
        m_StaticMeshResources.clear();
        m_Camera = RenderCamera();
        m_bHasCamera = false;
    }

    void SceneRenderer::Draw(Ant::RHI::IRHICommandList& commandList) const
    {
        for (const std::unique_ptr<StaticMeshRenderResource>& resource : m_StaticMeshResources)
        {
            if (resource != nullptr && resource->IsValid())
            {
                commandList.DrawMesh(resource->GetRenderMesh().ToDrawMeshDesc());
            }
        }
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
        return m_StaticMeshResources.size();
    }
}
