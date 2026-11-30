#pragma once

#include "SceneComponent.h"

#include "AssetHandle.h"
#include "AssetReference.h"
#include "Math/Color.h"

#include <cstdint>

namespace Ant::Scene
{
    class StaticMeshComponent : public SceneComponent
    {
    public:
        const Ant::Asset::AssetReference& GetStaticMeshReference() const noexcept;
        void SetStaticMeshReference(Ant::Asset::AssetReference staticMeshReference) noexcept;
        Ant::Asset::AssetHandle GetLoadedStaticMeshHandle() const noexcept;
        void SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle staticMeshHandle) noexcept;
        std::uint64_t GetStaticMeshRevision() const noexcept;
        const Ant::Asset::AssetReference& GetMaterialReference() const noexcept;
        void SetMaterialReference(Ant::Asset::AssetReference materialReference) noexcept;
        Ant::Asset::AssetHandle GetLoadedMaterialHandle() const noexcept;
        void SetLoadedMaterialHandle(Ant::Asset::AssetHandle materialHandle) noexcept;
        const Ant::Math::LinearColor& GetMaterialBaseColor() const noexcept;
        void SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept;
        std::uint64_t GetMaterialRevision() const noexcept;

    private:
        friend class PreparedAuthoredPropertyAccess;

        bool SetStaticMeshReferenceConcrete(
            Ant::Asset::AssetReference& staticMeshReference,
            bool bPrepared) noexcept;
        bool SetMaterialReferenceConcrete(
            Ant::Asset::AssetReference& materialReference,
            bool bPrepared) noexcept;
        bool SetMaterialBaseColorConcrete(
            const Ant::Math::LinearColor& baseColor,
            bool bPrepared) noexcept;

        Ant::Asset::AssetReference m_StaticMeshReference;
        Ant::Asset::AssetReference m_MaterialReference;
        Ant::Asset::AssetHandle m_StaticMeshHandle;
        Ant::Asset::AssetHandle m_MaterialHandle;
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint64_t m_StaticMeshRevision = 0;
        std::uint64_t m_MaterialRevision = 0;
    };
}
