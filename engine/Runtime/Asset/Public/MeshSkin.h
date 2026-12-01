#pragma once

#include "Math/Bounds.h"
#include "Math/Transform.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace Ant::Asset
{
    inline constexpr std::size_t MaxMeshJoints = 64;
    inline constexpr std::size_t BindPoseClip = std::numeric_limits<std::size_t>::max();

    struct MeshSkinVertex final
    {
        std::array<std::uint16_t, 4> m_Joints{};
        std::array<float, 4> m_Weights{};
    };

    struct MeshJoint final
    {
        std::string m_Name;
        int m_Parent = -1;
        Ant::Math::Transform m_LocalBind = Ant::Math::Transform::Identity();
        Ant::Math::Matrix4x4 m_InverseBind = Ant::Math::Matrix4x4::Identity();
    };

    enum class MeshAnimationPath : std::uint8_t
    {
        Translation,
        Rotation,
        Scale
    };
    enum class MeshAnimationInterpolation : std::uint8_t
    {
        Linear,
        Step
    };

    struct MeshAnimationKey final
    {
        double m_Time = 0;
        Ant::Math::Vector4 m_Value;
    };

    struct MeshAnimationTrack final
    {
        std::uint32_t m_Joint = 0;
        MeshAnimationPath m_Path = MeshAnimationPath::Translation;
        MeshAnimationInterpolation m_Interpolation = MeshAnimationInterpolation::Linear;
        std::vector<MeshAnimationKey> m_Keys;
    };

    struct MeshAnimationClip final
    {
        std::string m_Name;
        double m_Duration = 0;
        std::vector<MeshAnimationTrack> m_Tracks;
    };

    struct MeshSkeleton final
    {
        std::vector<MeshJoint> m_Joints;
        std::vector<MeshAnimationClip> m_Clips;
    };

    struct MeshSkinPose final
    {
        std::vector<Ant::Math::Matrix4x4> m_Matrices;
        Ant::Math::Bounds m_Bounds;
    };
} // namespace Ant::Asset
