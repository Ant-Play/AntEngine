#pragma once

#include "SceneComponent.h"

#include "Math/Color.h"

#include <cstdint>
#include <memory>

namespace Ant::Asset
{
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
        std::uint64_t GetStaticMeshRevision() const noexcept;
        const Ant::Math::LinearColor& GetMaterialBaseColor() const noexcept;
        void SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept;
        std::uint64_t GetMaterialRevision() const noexcept;

    private:
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint64_t m_StaticMeshRevision = 0;
        std::uint64_t m_MaterialRevision = 0;
    };
}
