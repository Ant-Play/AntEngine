#include "StaticMeshComponent.h"
#include "ScenePropertyValidation.h"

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
        (void)SetStaticMeshReferenceConcrete(staticMeshReference, false);
    }

    bool StaticMeshComponent::SetStaticMeshReferenceConcrete(
        Ant::Asset::AssetReference& staticMeshReference,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_StaticMeshReference == staticMeshReference)
        {
            return false;
        }

        using std::swap;
        swap(m_StaticMeshReference, staticMeshReference);
        AdvanceRevision(m_StaticMeshRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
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
        NotifyDerivedComponentChanged();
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
        (void)SetMaterialReferenceConcrete(materialReference, false);
    }

    bool StaticMeshComponent::SetMaterialReferenceConcrete(
        Ant::Asset::AssetReference& materialReference,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_MaterialReference == materialReference)
        {
            return false;
        }

        using std::swap;
        swap(m_MaterialReference, materialReference);
        AdvanceRevision(m_MaterialRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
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
        NotifyDerivedComponentChanged();
    }

    const Ant::Math::LinearColor& StaticMeshComponent::GetMaterialBaseColor() const noexcept
    {
        return m_MaterialBaseColor;
    }

    void StaticMeshComponent::SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept
    {
        (void)SetMaterialBaseColorConcrete(baseColor, false);
    }

    bool StaticMeshComponent::SetMaterialBaseColorConcrete(
        const Ant::Math::LinearColor& baseColor,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!IsFiniteSceneColor(baseColor) || (!bPrepared && m_MaterialBaseColor.IsNearlyEqual(baseColor)))
        {
            return false;
        }

        m_MaterialBaseColor = baseColor;
        AdvanceRevision(m_MaterialRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    std::uint64_t StaticMeshComponent::GetMaterialRevision() const noexcept
    {
        return m_MaterialRevision;
    }
}
