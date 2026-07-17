#pragma once

#include "RHIFrame.h"

#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace Ant::D3D12
{
    inline bool IsFiniteFloatArray(const float* values, std::size_t count) noexcept
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            if (!std::isfinite(values[index]))
            {
                return false;
            }
        }

        return true;
    }

    inline bool IsFiniteMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) noexcept
    {
        return IsFiniteFloatArray(uniformData.m_View.m_View, 16)
            && IsFiniteFloatArray(uniformData.m_View.m_Projection, 16)
            && IsFiniteFloatArray(uniformData.m_View.m_ViewProjection, 16)
            && IsFiniteFloatArray(uniformData.m_View.m_PreviousViewProjection, 16)
            && IsFiniteFloatArray(uniformData.m_View.m_CameraWorldPosition, 4)
            && IsFiniteFloatArray(uniformData.m_View.m_ViewportSize, 4)
            && IsFiniteFloatArray(uniformData.m_View.m_TemporalJitter, 4)
            && IsFiniteFloatArray(uniformData.m_Primitive.m_LocalToWorld, 16)
            && IsFiniteFloatArray(uniformData.m_Primitive.m_NormalToWorld, 16)
            && IsFiniteFloatArray(uniformData.m_Primitive.m_PreviousLocalToWorld, 16)
            && IsFiniteFloatArray(uniformData.m_Primitive.m_BoundsOrigin, 4)
            && IsFiniteFloatArray(uniformData.m_Primitive.m_BoundsExtent, 4)
            && std::isfinite(uniformData.m_Primitive.m_BoundsRadius)
            && IsFiniteFloatArray(uniformData.m_ForwardLight.m_DirectionAndEnabled, 4)
            && IsFiniteFloatArray(uniformData.m_ForwardLight.m_ColorAndIntensity, 4);
    }

    class D3D12MeshTransformState final
    {
    public:
        void Reset() noexcept
        {
            m_bHasConstants = false;
        }

        void Set(const Ant::RHI::MeshUniformData& uniformData) noexcept
        {
            m_UniformData = uniformData;
            m_bHasConstants = true;
        }

        void Set(const Ant::RHI::MeshTransformConstants& constants) noexcept
        {
            Ant::RHI::MeshUniformData uniformData;
            for (std::size_t index = 0; index < 16; ++index)
            {
                uniformData.m_Primitive.m_LocalToWorld[index] = constants.m_LocalToWorld[index];
                uniformData.m_Primitive.m_NormalToWorld[index] = constants.m_NormalToWorld[index];
                uniformData.m_Primitive.m_PreviousLocalToWorld[index] = constants.m_LocalToWorld[index];
                uniformData.m_View.m_ViewProjection[index] = constants.m_ViewProjection[index];
            }
            Set(uniformData);
        }

        const Ant::RHI::MeshUniformData& GetForDraw() const
        {
            if (!m_bHasConstants)
            {
                throw std::runtime_error("D3D12 DrawMesh requires mesh uniform data");
            }

            if (!IsFiniteMeshUniformData(m_UniformData))
            {
                throw std::runtime_error("D3D12 DrawMesh received non-finite mesh uniform data");
            }

            return m_UniformData;
        }

    private:
        Ant::RHI::MeshUniformData m_UniformData;
        bool m_bHasConstants = false;
    };
}
