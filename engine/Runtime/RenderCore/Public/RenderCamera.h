#pragma once

#include "Math/Matrix.h"
#include "Math/Transform.h"

namespace Ant::Render
{
    struct RenderCamera
    {
        Ant::Math::Transform m_WorldTransform = Ant::Math::Transform::Identity();
        Ant::Math::Matrix4x4 m_ViewMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_ProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_ViewProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_PreviousViewProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        float m_ViewportWidth = 0.0f;
        float m_ViewportHeight = 0.0f;
        float m_TemporalJitterX = 0.0f;
        float m_TemporalJitterY = 0.0f;
    };
}
