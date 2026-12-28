#include "HeightfieldColliderComponent.h"

#include "PreparedAuthoredPropertyAccess.h"

#include <utility>

namespace Ant::Scene
{
    void HeightfieldColliderComponent::SetHeightfieldReference(Ant::Asset::AssetReference reference) noexcept
    {
        (void)ApplyHeightfieldReference(reference, false);
    }

    bool HeightfieldColliderComponent::ApplyHeightfieldReference(
        Ant::Asset::AssetReference& reference, bool prepared) noexcept
    {
        if (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty())
            return false;
        if (m_Reference == reference)
            return prepared;
        m_Reference = std::move(reference);
        m_Handle = {};
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    void HeightfieldColliderComponent::SetLoadedHeightfieldHandle(Ant::Asset::AssetHandle handle) noexcept
    {
        if (m_Handle == handle)
            return;
        m_Handle = handle;
        NotifyDerivedComponentChanged();
    }

    bool PreparedAuthoredPropertyAccess::ApplyHeightfieldReference(
        void* target, Ant::Asset::AssetReference&& reference,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity, std::uint64_t candidateAssociation) noexcept
    {
        auto* member = ClaimComponentAuthorization(target, property, authorizationIdentity, candidateAssociation);
        return member && static_cast<HeightfieldColliderComponent*>(member)->ApplyHeightfieldReference(reference, true);
    }
} // namespace Ant::Scene
