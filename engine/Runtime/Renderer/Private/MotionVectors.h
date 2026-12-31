#pragma once

#include "RHIFrame.h"
#include "RHIProgrammable.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "RHIDevice.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstdint>
#include <unordered_map>

namespace Ant::Render
{
    class StaticMeshRenderResource;

    // All transforms are relative to this snapshot's own origin. Serial numbers
    // from world synchronization are insufficient when an acquired frame is abandoned.
    struct MotionHistory
    {
        struct Object
        {
            Ant::WeakPtr<StaticMeshRenderResource> m_Mesh;
            Math::Matrix4x4 m_LocalToRender;
            Ant::SharedPtr<const RHI::MeshSkinPalette> m_Palette;
        };
        Math::Matrix4x4 m_Projection;
        Math::Vector3 m_Origin;
        std::array<float, 3> m_Wind{};
        std::unordered_map<std::uint64_t, Object> m_Objects;
    };

    struct MotionPipelines
    {
        enum class Purpose { Velocity, Selection };
        explicit MotionPipelines(RHI::IRHIDevice& device, Purpose purpose=Purpose::Velocity);
        Ant::UniquePtr<RHI::IRHIPipeline> m_Rigid;
        Ant::UniquePtr<RHI::IRHIPipeline> m_Skinned;
        Ant::UniquePtr<RHI::IRHIPipeline> m_Composite;
    };
}
