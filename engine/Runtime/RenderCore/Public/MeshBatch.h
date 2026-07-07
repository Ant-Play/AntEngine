#pragma once

#include "PrimitiveUniformData.h"
#include "RenderMesh.h"

#include "Math/Color.h"
#include "RHIResource.h"

#include <cstdint>

namespace Ant::Render
{
    enum class MeshPassFlags : std::uint32_t
    {
        None = 0,
        BasePass = 1 << 0,
    };

    constexpr MeshPassFlags operator|(MeshPassFlags lhs, MeshPassFlags rhs) noexcept
    {
        return static_cast<MeshPassFlags>(
            static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
    }

    constexpr MeshPassFlags operator&(MeshPassFlags lhs, MeshPassFlags rhs) noexcept
    {
        return static_cast<MeshPassFlags>(
            static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
    }

    constexpr bool HasMeshPassFlag(MeshPassFlags flags, MeshPassFlags flag) noexcept
    {
        return (flags & flag) != MeshPassFlags::None;
    }

    struct MeshMaterialData
    {
        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        Ant::RHI::MaterialBinding m_Binding;
        std::uint32_t m_Flags = 0;
    };

    struct MeshBatch
    {
        const RenderMesh* m_Mesh = nullptr;
        const PrimitiveUniformData* m_PrimitiveUniformData = nullptr;
        const MeshMaterialData* m_Material = nullptr;
        MeshPassFlags m_PassFlags = MeshPassFlags::None;
        const char* m_DebugLabel = nullptr;

        bool IsValid() const noexcept
        {
            return m_Mesh != nullptr
                && m_Mesh->IsValid()
                && m_PrimitiveUniformData != nullptr
                && HasMeshPassFlag(m_PassFlags, MeshPassFlags::BasePass);
        }
    };
}
