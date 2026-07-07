#pragma once

#include "SceneComponent.h"

#include "AssetReference.h"
#include "Math/Color.h"

#include <cstdint>
#include <memory>

namespace Ant::Asset
{
    class MaterialAsset;
    class StaticMeshAsset;
}

namespace Ant::Scene
{
    class StaticMeshComponent : public SceneComponent
    {
    public:
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> GetStaticMesh() const noexcept;
        bool HasStaticMesh() const noexcept;
        void SetStaticMesh(std::shared_ptr<const Ant::Asset::StaticMeshAsset> staticMesh) noexcept;
        const Ant::Asset::AssetReference& GetStaticMeshReference() const noexcept;
        void SetStaticMeshReference(Ant::Asset::AssetReference staticMeshReference) noexcept;
        std::uint64_t GetStaticMeshRevision() const noexcept;
        std::shared_ptr<const Ant::Asset::MaterialAsset> GetMaterial() const noexcept;
        bool HasMaterial() const noexcept;
        void SetMaterial(std::shared_ptr<const Ant::Asset::MaterialAsset> material) noexcept;
        const Ant::Asset::AssetReference& GetMaterialReference() const noexcept;
        void SetMaterialReference(Ant::Asset::AssetReference materialReference) noexcept;
        const Ant::Math::LinearColor& GetMaterialBaseColor() const noexcept;
        void SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept;
        std::uint64_t GetMaterialRevision() const noexcept;

    private:
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
        std::shared_ptr<const Ant::Asset::MaterialAsset> m_Material;
        Ant::Asset::AssetReference m_StaticMeshReference;
        Ant::Asset::AssetReference m_MaterialReference;
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint64_t m_StaticMeshRevision = 0;
        std::uint64_t m_MaterialRevision = 0;
    };
}
