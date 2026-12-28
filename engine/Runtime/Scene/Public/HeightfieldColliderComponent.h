#pragma once

#include "AssetHandle.h"
#include "AssetReference.h"
#include "SceneComponent.h"

namespace Ant::Scene
{
    // The heightfield is a blocking surface in the component's local +Z direction.
    class HeightfieldColliderComponent final : public SceneComponent
    {
      public:
        [[nodiscard]] const Ant::Asset::AssetReference& GetHeightfieldReference() const noexcept
        {
            return m_Reference;
        }
        void SetHeightfieldReference(Ant::Asset::AssetReference reference) noexcept;

        [[nodiscard]] Ant::Asset::AssetHandle GetLoadedHeightfieldHandle() const noexcept
        {
            return m_Handle;
        }
        void SetLoadedHeightfieldHandle(Ant::Asset::AssetHandle handle) noexcept;

      private:
        friend class PreparedAuthoredPropertyAccess;
        bool ApplyHeightfieldReference(Ant::Asset::AssetReference& reference, bool prepared) noexcept;

        Ant::Asset::AssetReference m_Reference;
        Ant::Asset::AssetHandle m_Handle;
    };
} // namespace Ant::Scene
