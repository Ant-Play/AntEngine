#pragma once

#include "RHIFrame.h"

#include "Math/Color.h"
#include "Math/Matrix.h"
#include "Math/Vector.h"

#include <cstdint>

namespace Ant::Render
{
    struct PrimitiveUniformData
    {
        Ant::Math::Matrix4x4 m_LocalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_NormalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Matrix4x4 m_PreviousLocalToWorld = Ant::Math::Matrix4x4::Identity();
        Ant::Math::Vector3 m_BoundsOrigin = Ant::Math::Vector3::Zero();
        Ant::Math::Vector3 m_BoundsExtent = Ant::Math::Vector3::Zero();
        float m_BoundsRadius = 0.0f;
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint32_t m_PrimitiveIndex = 0;
        std::uint32_t m_PrimitiveGeneration = 0;
        std::uint32_t m_Flags = 0;
        std::uint32_t m_SurfaceMaterialIndex = 0;

        Ant::RHI::MeshPrimitiveUniformData ToRHI() const noexcept
        {
            Ant::RHI::MeshPrimitiveUniformData uniform;
            CopyMatrixToFloatArray(m_LocalToWorld, uniform.m_LocalToWorld);
            CopyMatrixToFloatArray(m_NormalToWorld, uniform.m_NormalToWorld);
            CopyMatrixToFloatArray(m_PreviousLocalToWorld, uniform.m_PreviousLocalToWorld);
            uniform.m_BoundsOrigin[0] = static_cast<float>(m_BoundsOrigin.X());
            uniform.m_BoundsOrigin[1] = static_cast<float>(m_BoundsOrigin.Y());
            uniform.m_BoundsOrigin[2] = static_cast<float>(m_BoundsOrigin.Z());
            // The spare component carries a per-view table row. Stable
            // primitive IDs remain intact for motion and selection.
            uniform.m_BoundsOrigin[3] = static_cast<float>(m_SurfaceMaterialIndex);
            uniform.m_BoundsExtent[0] = static_cast<float>(m_BoundsExtent.X());
            uniform.m_BoundsExtent[1] = static_cast<float>(m_BoundsExtent.Y());
            uniform.m_BoundsExtent[2] = static_cast<float>(m_BoundsExtent.Z());
            uniform.m_BoundsRadius = m_BoundsRadius;
            uniform.m_MaterialBaseColor[0] = m_MaterialBaseColor.R();
            uniform.m_MaterialBaseColor[1] = m_MaterialBaseColor.G();
            uniform.m_MaterialBaseColor[2] = m_MaterialBaseColor.B();
            uniform.m_MaterialBaseColor[3] = m_MaterialBaseColor.A();
            uniform.m_PrimitiveIndex = m_PrimitiveIndex;
            uniform.m_PrimitiveGeneration = m_PrimitiveGeneration;
            uniform.m_Flags = m_Flags;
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
