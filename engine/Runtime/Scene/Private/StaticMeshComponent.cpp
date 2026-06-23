#include "StaticMeshComponent.h"

#include <utility>

namespace Ant::Scene
{
    std::shared_ptr<const Ant::Asset::StaticMeshAsset> StaticMeshComponent::GetStaticMesh() const noexcept
    {
        return m_StaticMesh;
    }

    bool StaticMeshComponent::HasStaticMesh() const noexcept
    {
        return m_StaticMesh != nullptr;
    }

    void StaticMeshComponent::SetStaticMesh(std::shared_ptr<const Ant::Asset::StaticMeshAsset> staticMesh) noexcept
    {
        m_StaticMesh = std::move(staticMesh);
    }
}
