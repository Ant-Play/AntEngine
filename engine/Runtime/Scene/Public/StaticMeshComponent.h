#pragma once

#include "SceneComponent.h"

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

    private:
        std::shared_ptr<const Ant::Asset::StaticMeshAsset> m_StaticMesh;
    };
}
