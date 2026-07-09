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

    Ant::Asset::AssetHandle StaticMeshComponent::GetLoadedStaticMeshHandle() const noexcept
    {
        return m_StaticMeshHandle;
    }

    void StaticMeshComponent::SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle staticMeshHandle) noexcept
    {
        if (m_StaticMeshHandle == staticMeshHandle)
        {
            return;
        }

        m_StaticMeshHandle = staticMeshHandle;
        AdvanceRevision(m_StaticMeshRevision);
    }

    std::uint64_t StaticMeshComponent::GetStaticMeshRevision() const noexcept
    {
        return m_StaticMeshRevision;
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

    Ant::Asset::AssetHandle StaticMeshComponent::GetLoadedMaterialHandle() const noexcept
    {
        return m_MaterialHandle;
    }

    void StaticMeshComponent::SetLoadedMaterialHandle(Ant::Asset::AssetHandle materialHandle) noexcept
    {
        if (m_MaterialHandle == materialHandle)
        {
            return;
        }

        m_MaterialHandle = materialHandle;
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
