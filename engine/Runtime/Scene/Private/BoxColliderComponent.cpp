#include "BoxColliderComponent.h"

#include "Actor.h"

#include <cmath>
#include <limits>

namespace Ant::Scene
{
    namespace
    {
        using Ant::Math::Vector3;
        using BoxResult = Ant::Result<WorldColliderBox, std::string_view>;
        constexpr double MinimumHalfAxis = 1e-9;
        constexpr double MinimumBasisVolume = 1e-8;
        const double MaximumQueryMagnitude = std::sqrt(std::numeric_limits<double>::max()) / 64;

        constexpr std::array<Vector3, 3> Axes{Vector3::UnitX(), Vector3::UnitY(), Vector3::UnitZ()};

        double Length(const Vector3& vector)
        {
            return std::hypot(vector.X(), vector.Y(), vector.Z());
        }
    }

    std::string_view CollisionKindName(CollisionKind kind) noexcept
    {
        switch (kind)
        {
        case CollisionKind::Block: return "Block";
        case CollisionKind::Trigger: return "Trigger";
        case CollisionKind::Interact: return "Interact";
        }
        return {};
    }

    std::string_view BoxColliderSettings::Validate() const noexcept
    {
        if (m_Center.ContainsNaN())
            return "Center must be finite";
        if (m_HalfExtents.ContainsNaN() || m_HalfExtents.X() <= 0 || m_HalfExtents.Y() <= 0 ||
            m_HalfExtents.Z() <= 0)
            return "HalfExtents must be finite and positive on all three axes";
        if (CollisionKindName(m_Kind).empty())
            return "Kind must be 1 (Block), 2 (Trigger), or 4 (Interact)";
        if (m_Space != BoxColliderSpace::ComponentLocal && m_Space != BoxColliderSpace::LegacyWorldAxes)
            return "CoordinateSpace must be 0 (Component Local) or 1 (Legacy World Axes)";
        return {};
    }

    bool BoxColliderComponent::SetSettings(const BoxColliderSettings& settings) noexcept
    {
        return ApplySettings(settings, false);
    }

    bool BoxColliderComponent::ApplySettings(const BoxColliderSettings& settings, bool prepared) noexcept
    {
        if (!settings.Validate().empty() ||
            (prepared ? !IsPreparedAuthoredPropertyClaimed() : !CanMutateAuthoredProperty()))
            return false;
        if (!prepared && m_Settings.m_Center.Equals(settings.m_Center, 0) &&
            m_Settings.m_HalfExtents.Equals(settings.m_HalfExtents, 0) &&
            m_Settings.m_Kind == settings.m_Kind && m_Settings.m_Space == settings.m_Space)
            return true;
        m_Settings = settings;
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    Vector3 WorldColliderBox::Corner(std::size_t index) const noexcept
    {
        return m_Center + m_HalfAxes[0] * ((index & 1) ? 1.0 : -1.0) +
               m_HalfAxes[1] * ((index & 2) ? 1.0 : -1.0) +
               m_HalfAxes[2] * ((index & 4) ? 1.0 : -1.0);
    }

    std::string BoxColliderComponent::GetAuthoringDiagnostic() const
    {
        const auto geometry = ResolveBoxCollider(*this);
        if (geometry)
            return {};
        const auto* actor = GetOwner();
        return FormatBoxColliderDiagnostic(actor ? actor->GetSceneObjectId() : SceneObjectId{},
                                           GetSceneObjectId(), geometry.GetError());
    }

    BoxResult ResolveBoxCollider(const BoxColliderComponent& component) noexcept
    {
        const auto& settings = component.GetSettings();
        if (settings.m_Space == BoxColliderSpace::LegacyWorldAxes)
        {
            const auto* actor = component.GetOwner();
            return ResolveBoxCollider(settings, Ant::Math::Matrix4x4::Identity(),
                actor && actor->GetRootComponent() ? std::optional{actor->GetActorLocation()}
                                                  : std::nullopt);
        }
        return ResolveBoxCollider(settings, component.GetWorldTransform().ToMatrixWithScale());
    }

    BoxResult ResolveBoxCollider(const BoxColliderSettings& settings, const Ant::Math::Matrix4x4& matrix,
                                 std::optional<Vector3> legacyActorLocation) noexcept
    {
        if (const auto validation = settings.Validate(); !validation.empty())
            return BoxResult::Failure(validation);

        const auto extents = settings.m_HalfExtents;
        WorldColliderBox box{settings.m_Center, {Axes[0] * extents.X(), Axes[1] * extents.Y(),
                                                Axes[2] * extents.Z()}};
        if (settings.m_Space == BoxColliderSpace::LegacyWorldAxes)
        {
            if (!legacyActorLocation)
                return BoxResult::Failure("Legacy World Axes requires an owning actor with a root component");
            box.m_Center = *legacyActorLocation + box.m_Center;
        }
        else
        {
            if (matrix.ContainsNaN() || matrix.At(0, 3) != 0 || matrix.At(1, 3) != 0 ||
                matrix.At(2, 3) != 0 || matrix.At(3, 3) != 1)
                return BoxResult::Failure(
                    "collider world transform must be finite and affine; inspect RelativeTransform on the component and its parents");

            box.m_Center = matrix.TransformPoint(box.m_Center);
            const auto centerMagnitude = Length(box.m_Center);
            if (!std::isfinite(centerMagnitude) || centerMagnitude > MaximumQueryMagnitude)
                return BoxResult::Failure(
                    "collider world center exceeds the numeric query range; inspect Center and RelativeTransform location on the component and its parents");
            std::array<Vector3, 3> directions;
            for (std::size_t i = 0; i < directions.size(); ++i)
            {
                const auto axis = matrix.TransformVector(box.m_HalfAxes[i]);
                const auto length = Length(axis);
                if (!std::isfinite(length) || length < MinimumHalfAxis)
                    return BoxResult::Failure(
                        "collider world half-axis is too small or non-finite; inspect HalfExtents and RelativeTransform scale on the component and its parents");
                if (length > MaximumQueryMagnitude)
                    return BoxResult::Failure(
                        "collider world half-axis exceeds the numeric query range; inspect HalfExtents and RelativeTransform scale on the component and its parents");
                box.m_HalfAxes[i] = axis;
                directions[i] = axis / length;
            }
            if (std::abs(directions[0].Cross(directions[1]).Dot(directions[2])) < MinimumBasisVolume)
                return BoxResult::Failure(
                    "collider world axes are nearly coplanar; inspect RelativeTransform scale and shear on the component and its parents");
        }
        std::array<Vector3, 8> corners;
        for (std::size_t corner = 0; corner < corners.size(); ++corner)
        {
            corners[corner] = box.Corner(corner);
            if (corners[corner].ContainsNaN())
                return BoxResult::Failure("collider world corners must be finite; inspect Center, HalfExtents, and parent transforms");
        }
        if (settings.m_Space == BoxColliderSpace::ComponentLocal)
        {
            for (std::size_t corner = 0; corner < corners.size(); ++corner)
            {
                for (const auto edge : {1u, 2u, 4u})
                {
                    if (!(corner & edge) && corners[corner].Equals(corners[corner | edge], 0))
                        return BoxResult::Failure(
                            "collider world corners cannot resolve every edge; inspect HalfExtents and RelativeTransform magnitude on the component and its parents");
                }
            }
        }
        return BoxResult::Success(box);
    }

    std::string FormatBoxColliderDiagnostic(SceneObjectId actor, SceneObjectId component,
                                            std::string_view error)
    {
        return "actor " + actor.ToString() + " BoxColliderComponent " + component.ToString() +
               " " + std::string(error);
    }
} // namespace Ant::Scene
