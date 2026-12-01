#include "SceneVisibility.h"
#include <array>
#include <cmath>

namespace Ant::Render
{
    Ant::Math::Bounds TransformRenderBounds(const Ant::Math::Bounds& local,
                                            const Ant::Math::Matrix4x4& matrix) noexcept
    {
        const auto& e = local.BoxExtent();
        auto axis = [&](int column) {
            return std::abs(matrix.At(0, column)) * e.X() + std::abs(matrix.At(1, column)) * e.Y() +
                   std::abs(matrix.At(2, column)) * e.Z();
        };
        const Ant::Math::Vector3 extent(axis(0), axis(1), axis(2));
        return {matrix.TransformPoint(local.Origin()), extent, extent.Length()};
    }

    void CullRenderScene(const RenderScene& scene, const Ant::Math::Matrix4x4& vp,
                         bool enableFrustum, VisiblePrimitiveList& visible)
    {
        std::array<Ant::Math::Plane, 6> planes;
        std::size_t count = 0;
        if (enableFrustum)
        {
            if (vp.GetFrustumLeftPlane(planes[count]))
                ++count;
            if (vp.GetFrustumRightPlane(planes[count]))
                ++count;
            if (vp.GetFrustumTopPlane(planes[count]))
                ++count;
            if (vp.GetFrustumBottomPlane(planes[count]))
                ++count;
            if (vp.GetFrustumNearPlane(planes[count]))
                ++count;
            if (vp.GetFrustumFarPlane(planes[count]))
                ++count;
        }
        visible.m_Ids.clear();
        visible.m_Ids.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& proxy) {
            const auto& box = proxy.m_WorldBounds;
            const auto& e = box.BoxExtent();
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto& p = planes[i];
                const auto normal = p.Normal();
                const auto radius = std::abs(normal.X()) * e.X() + std::abs(normal.Y()) * e.Y() +
                                    std::abs(normal.Z()) * e.Z();
                if (p.SignedDistanceTo(box.Origin()) < -radius)
                    return;
            }
            visible.m_Ids.push_back(proxy.m_Id);
        });
        visible.m_Culled = scene.GetPrimitiveCount() - visible.m_Ids.size();
    }
} // namespace Ant::Render
