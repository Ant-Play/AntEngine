#include "StaticMeshComponent.h"

#include <utility>

namespace Ant::Scene
{
    namespace
    {
        void AdvanceRevision(std::uint64_t& revision) noexcept
        {
            ++revision;
            if (revision == 0)
            {
                revision = 1;
            }
        }
    }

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
        if (m_StaticMesh == staticMesh)
        {
            return;
        }

        m_StaticMesh = std::move(staticMesh);
        AdvanceRevision(m_StaticMeshRevision);
    }

    const Ant::Asset::AssetReference& StaticMeshComponent::GetStaticMeshReference() const noexcept
    {
        return m_StaticMeshReference;
    }

    void StaticMeshComponent::SetStaticMeshReference(Ant::Asset::AssetReference staticMeshReference) noexcept
    {
        if (m_StaticMeshReference == staticMeshReference)
        {
            return;
        }

        m_StaticMeshReference = std::move(staticMeshReference);
        AdvanceRevision(m_StaticMeshRevision);
    }

    std::uint64_t StaticMeshComponent::GetStaticMeshRevision() const noexcept
    {
        return m_StaticMeshRevision;
    }

    std::shared_ptr<const Ant::Asset::MaterialAsset> StaticMeshComponent::GetMaterial() const noexcept
    {
        return m_Material;
    }

    bool StaticMeshComponent::HasMaterial() const noexcept
    {
        return m_Material != nullptr;
    }

    void StaticMeshComponent::SetMaterial(std::shared_ptr<const Ant::Asset::MaterialAsset> material) noexcept
    {
        if (m_Material == material)
        {
            return;
        }

        m_Material = std::move(material);
        AdvanceRevision(m_MaterialRevision);
    }

    const Ant::Asset::AssetReference& StaticMeshComponent::GetMaterialReference() const noexcept
    {
        return m_MaterialReference;
    }

    void StaticMeshComponent::SetMaterialReference(Ant::Asset::AssetReference materialReference) noexcept
    {
        if (m_MaterialReference == materialReference)
        {
            return;
        }

        m_MaterialReference = std::move(materialReference);
        AdvanceRevision(m_MaterialRevision);
    }

    const Ant::Math::LinearColor& StaticMeshComponent::GetMaterialBaseColor() const noexcept
    {
        return m_MaterialBaseColor;
    }

    void StaticMeshComponent::SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept
    {
        if (m_MaterialBaseColor.IsNearlyEqual(baseColor))
        {
            return;
        }

        m_MaterialBaseColor = baseColor;
        AdvanceRevision(m_MaterialRevision);
    }

    std::uint64_t StaticMeshComponent::GetMaterialRevision() const noexcept
    {
        return m_MaterialRevision;
    }
}
