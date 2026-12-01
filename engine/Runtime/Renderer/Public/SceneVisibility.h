#pragma once
#include "RenderScene.h"
#include <vector>

namespace Ant::Render
{
    // Keep the storage between frames or between repeated queries for the same view.
    struct VisiblePrimitiveList
    {
        std::vector<RenderPrimitiveId> m_Ids;
        std::size_t m_Culled = 0;
    };

    Ant::Math::Bounds TransformRenderBounds(const Ant::Math::Bounds& local,
                                            const Ant::Math::Matrix4x4& world) noexcept;
    void CullRenderScene(const RenderScene& scene, const Ant::Math::Matrix4x4& viewProjection,
                         bool enableFrustum, VisiblePrimitiveList& visible);
} // namespace Ant::Render
