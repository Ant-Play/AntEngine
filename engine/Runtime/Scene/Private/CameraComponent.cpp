#include "CameraComponent.h"

#include "Misc/Assert.h"

#include <cmath>

namespace Ant::Scene
{
    double CameraComponent::GetFieldOfViewYDegrees() const noexcept
    {
        return m_FieldOfViewYDegrees;
    }

    double CameraComponent::GetAspectRatio() const noexcept
    {
        return m_AspectRatio;
    }

    double CameraComponent::GetNearClipPlane() const noexcept
    {
        return m_NearClipPlane;
    }

    double CameraComponent::GetFarClipPlane() const noexcept
    {
        return m_FarClipPlane;
    }

    void CameraComponent::SetPerspective(
        double fieldOfViewYDegrees,
        double aspectRatio,
        double nearClipPlane,
        double farClipPlane)
    {
        ANT_CHECKF(std::isfinite(fieldOfViewYDegrees), "Camera field of view must be finite");
        ANT_CHECKF(std::isfinite(aspectRatio), "Camera aspect ratio must be finite");
        ANT_CHECKF(std::isfinite(nearClipPlane), "Camera near clip plane must be finite");
        ANT_CHECKF(std::isfinite(farClipPlane), "Camera far clip plane must be finite");
        ANT_CHECKF(fieldOfViewYDegrees > 0.0 && fieldOfViewYDegrees < 180.0, "Camera field of view must be in (0, 180)");
        ANT_CHECKF(aspectRatio > 0.0, "Camera aspect ratio must be positive");
        ANT_CHECKF(nearClipPlane > 0.0, "Camera near clip plane must be positive");
        ANT_CHECKF(farClipPlane > nearClipPlane, "Camera far clip plane must be greater than near clip plane");

        (void)SetPerspectiveConcrete(
            fieldOfViewYDegrees,
            aspectRatio,
            nearClipPlane,
            farClipPlane,
            false);
    }

    bool CameraComponent::SetPerspectiveConcrete(
        double fieldOfViewYDegrees,
        double aspectRatio,
        double nearClipPlane,
        double farClipPlane,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!std::isfinite(fieldOfViewYDegrees)
            || !std::isfinite(aspectRatio)
            || !std::isfinite(nearClipPlane)
            || !std::isfinite(farClipPlane)
            || fieldOfViewYDegrees <= 0.0
            || fieldOfViewYDegrees >= 180.0
            || aspectRatio <= 0.0
            || nearClipPlane <= 0.0
            || farClipPlane <= nearClipPlane)
        {
            return false;
        }

        if (!bPrepared
            && m_FieldOfViewYDegrees == fieldOfViewYDegrees
            && m_AspectRatio == aspectRatio
            && m_NearClipPlane == nearClipPlane
            && m_FarClipPlane == farClipPlane)
        {
            return false;
        }

        m_FieldOfViewYDegrees = fieldOfViewYDegrees;
        m_AspectRatio = aspectRatio;
        m_NearClipPlane = nearClipPlane;
        m_FarClipPlane = farClipPlane;
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    Ant::Math::Matrix4x4 CameraComponent::BuildViewMatrix() const noexcept
    {
        return GetWorldTransform().ToInverseMatrixWithScale();
    }

    Ant::Math::Matrix4x4 CameraComponent::BuildProjectionMatrix() const noexcept
    {
        return Ant::Math::Matrix4x4::PerspectiveFovLH(
            m_FieldOfViewYDegrees,
            m_AspectRatio,
            m_NearClipPlane,
            m_FarClipPlane);
    }

    Ant::Math::Matrix4x4 CameraComponent::BuildViewProjectionMatrix() const noexcept
    {
        return BuildViewMatrix() * BuildProjectionMatrix();
    }
}
