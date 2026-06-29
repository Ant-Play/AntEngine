#pragma once

#include "RHIFrame.h"

#include <cmath>
#include <stdexcept>

namespace Ant::D3D12
{
    inline bool IsFiniteMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) noexcept
    {
        for (float value : constants.m_LocalToWorld)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }

        for (float value : constants.m_ViewProjection)
        {
            if (!std::isfinite(value))
            {
                return false;
            }
        }

        return true;
    }

    class D3D12MeshTransformState final
    {
    public:
        void Reset() noexcept
        {
            m_bHasConstants = false;
        }

        void Set(const Ant::RHI::MeshTransformConstants& constants) noexcept
        {
            m_Constants = constants;
            m_bHasConstants = true;
        }

        const Ant::RHI::MeshTransformConstants& GetForDraw() const
        {
            if (!m_bHasConstants)
            {
                throw std::runtime_error("D3D12 DrawMesh requires mesh transform constants");
            }

            if (!IsFiniteMeshTransformConstants(m_Constants))
            {
                throw std::runtime_error("D3D12 DrawMesh received non-finite mesh transform constants");
            }

            return m_Constants;
        }

    private:
        Ant::RHI::MeshTransformConstants m_Constants;
        bool m_bHasConstants = false;
    };
}
