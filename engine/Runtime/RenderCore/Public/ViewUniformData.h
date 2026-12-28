#pragma once

#include "RenderCamera.h"
#include "RHIFrame.h"

#include "Math/Matrix.h"
#include "Math/Vector.h"

namespace Ant::Render
{
    struct ViewUniformData
    {
        Ant::Math::Matrix4x4 m_ViewMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_ProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_ViewProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_PreviousViewProjectionMatrix = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Vector3 m_CameraWorldPosition = Ant::Math::Vector3::Zero();
        float m_ViewportWidth = 0.0f;
        float m_ViewportHeight = 0.0f;
        float m_TemporalJitterX = 0.0f;
        float m_TemporalJitterY = 0.0f;
        float m_WindPhase = 0, m_FlutterPhase = 0, m_WindTravel = 0;
        float m_SurfacePhase = 0;

        static ViewUniformData FromCamera(const RenderCamera& camera) noexcept
        {
            ViewUniformData uniform;
            uniform.m_ViewMatrix = camera.m_ViewMatrix;
            uniform.m_ProjectionMatrix = camera.m_ProjectionMatrix;
            uniform.m_ViewProjectionMatrix = camera.m_ViewProjectionMatrix;
            uniform.m_PreviousViewProjectionMatrix = camera.m_PreviousViewProjectionMatrix;
            uniform.m_CameraWorldPosition = camera.m_WorldTransform.GetLocation();
            uniform.m_ViewportWidth = camera.m_ViewportWidth;
            uniform.m_ViewportHeight = camera.m_ViewportHeight;
            uniform.m_TemporalJitterX = camera.m_TemporalJitterX;
            uniform.m_TemporalJitterY = camera.m_TemporalJitterY;
            return uniform;
        }

        Ant::RHI::MeshViewUniformData ToRHI() const noexcept
        {
            Ant::RHI::MeshViewUniformData uniform;
            CopyMatrixToFloatArray(m_ViewMatrix, uniform.m_View);
            CopyMatrixToFloatArray(m_ProjectionMatrix, uniform.m_Projection);
            CopyMatrixToFloatArray(m_ViewProjectionMatrix, uniform.m_ViewProjection);
            CopyMatrixToFloatArray(m_PreviousViewProjectionMatrix, uniform.m_PreviousViewProjection);
            uniform.m_CameraWorldPosition[0] = static_cast<float>(m_CameraWorldPosition.X());
            uniform.m_CameraWorldPosition[1] = static_cast<float>(m_CameraWorldPosition.Y());
            uniform.m_CameraWorldPosition[2] = static_cast<float>(m_CameraWorldPosition.Z());
            uniform.m_ViewportSize[0] = m_ViewportWidth;
            uniform.m_ViewportSize[1] = m_ViewportHeight;
            uniform.m_TemporalJitter[0] = m_TemporalJitterX;
            uniform.m_TemporalJitter[1] = m_TemporalJitterY;
            uniform.m_TemporalJitter[2] = m_WindPhase;
            uniform.m_TemporalJitter[3] = m_FlutterPhase;
            uniform.m_ViewportSize[2] = m_WindTravel;
            uniform.m_ViewportSize[3] = m_SurfacePhase;
            return uniform;
        }

    private:
        static void CopyMatrixToFloatArray(const Ant::Math::Matrix4x4& matrix, float* outValues) noexcept
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    outValues[(row * 4) + column] = static_cast<float>(matrix.At(row, column));
                }
            }
        }
    };
}
