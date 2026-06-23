#pragma once

#include "Math/Matrix.h"
#include "Math/Transform.h"

namespace Ant::Render
{
    struct RenderCamera
    {
        Ant::Math::Transform m_WorldTransform = Ant::Math::Transform::Identity();
        Ant::Math::Matrix4x4 m_ViewProjectionMatrix = Ant::Math::Matrix4x4::Identity();
    };
}
