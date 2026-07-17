#pragma once

#include "Math/Matrix.h"

namespace Ant::Render
{
    struct NormalToWorldResult
    {
        Ant::Math::Matrix4x4 m_NormalToWorld = Ant::Math::Matrix4x4::Identity();
        bool m_bUsedSingularFallback = false;
    };

    [[nodiscard]] NormalToWorldResult BuildNormalToWorld(
        const Ant::Math::Matrix4x4& localToWorld) noexcept;
}
