#pragma once

#include "Math/Matrix.h"
#include "SceneComponent.h"

namespace Ant::Scene
{
    class CameraComponent : public SceneComponent
    {
    public:
        double GetFieldOfViewYDegrees() const noexcept;
        double GetAspectRatio() const noexcept;
        double GetNearClipPlane() const noexcept;
        double GetFarClipPlane() const noexcept;

        void SetPerspective(
            double fieldOfViewYDegrees,
            double aspectRatio,
            double nearClipPlane,
            double farClipPlane);

        Ant::Math::Matrix4x4 BuildViewMatrix() const noexcept;
        Ant::Math::Matrix4x4 BuildProjectionMatrix() const noexcept;
        Ant::Math::Matrix4x4 BuildViewProjectionMatrix() const noexcept;

    private:
        friend class PreparedAuthoredPropertyAccess;

        bool SetPerspectiveConcrete(
            double fieldOfViewYDegrees,
            double aspectRatio,
            double nearClipPlane,
            double farClipPlane,
            bool bPrepared) noexcept;

        double m_FieldOfViewYDegrees = 60.0;
        double m_AspectRatio = 16.0 / 9.0;
        double m_NearClipPlane = 0.1;
        double m_FarClipPlane = 1000.0;
    };
}
