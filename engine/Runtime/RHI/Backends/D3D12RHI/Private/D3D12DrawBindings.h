#pragma once

#include "D3D12Helpers.h"

#include <array>
#include <cassert>
#include <cstdint>

namespace Ant::D3D12
{
    // Recording-local mirror of the arguments consumed by mesh and depth draws.
    // Only numeric GPU bindings live here. Validation, access transitions,
    // uniform uploads and fence ownership remain with the command list.
    class D3D12DrawBindings final
    {
    public:
        void Begin(bool enabled) noexcept
        {
            Invalidate();
            m_Enabled = enabled;
            m_Writes = m_Reuses = 0;
        }

        void Invalidate() noexcept
        {
            m_ConstantMask = m_TableMask = 0;
            m_HasVertex = m_HasIndex = false;
        }

        void InvalidateTables() noexcept { m_TableMask = 0; }
        [[nodiscard]] std::uint32_t Writes() const noexcept { return m_Writes; }
        [[nodiscard]] std::uint32_t Reuses() const noexcept { return m_Reuses; }

        template <class List>
        void Constant(List& commands, UINT slot, D3D12_GPU_VIRTUAL_ADDRESS address)
        {
            assert(slot < m_Values.size());
            const auto bit = 1u << slot;
            if (Reuse((m_ConstantMask & bit) && m_Values[slot] == address))
                return;
            commands.SetGraphicsRootConstantBufferView(slot, address);
            m_Values[slot] = address;
            m_TableMask &= ~bit;
            m_ConstantMask |= bit;
        }

        template <class List>
        void Table(List& commands, UINT slot, D3D12_GPU_DESCRIPTOR_HANDLE table)
        {
            assert(slot < m_Values.size());
            const auto bit = 1u << slot;
            if (Reuse((m_TableMask & bit) && m_Values[slot] == table.ptr))
                return;
            commands.SetGraphicsRootDescriptorTable(slot, table);
            m_Values[slot] = table.ptr;
            m_ConstantMask &= ~bit;
            m_TableMask |= bit;
        }

        template <class List>
        void Geometry(List& commands, const D3D12_VERTEX_BUFFER_VIEW& vertex,
            const D3D12_INDEX_BUFFER_VIEW& index)
        {
            if (!Reuse(m_HasVertex && m_Vertex.BufferLocation == vertex.BufferLocation &&
                m_Vertex.StrideInBytes == vertex.StrideInBytes && m_Vertex.SizeInBytes == vertex.SizeInBytes))
            {
                commands.IASetVertexBuffers(0, 1, &vertex);
                m_Vertex = vertex;
                m_HasVertex = true;
            }
            if (!Reuse(m_HasIndex && m_Index.BufferLocation == index.BufferLocation &&
                m_Index.Format == index.Format && m_Index.SizeInBytes == index.SizeInBytes))
            {
                commands.IASetIndexBuffer(&index);
                m_Index = index;
                m_HasIndex = true;
            }
        }

    private:
        bool Reuse(bool matches) noexcept
        {
            if (m_Enabled && matches)
            {
                ++m_Reuses;
                return true;
            }
            ++m_Writes;
            return false;
        }

        // The largest mesh root signature uses slots 0..6.
        std::array<std::uint64_t, 7> m_Values{};
        D3D12_VERTEX_BUFFER_VIEW m_Vertex{};
        D3D12_INDEX_BUFFER_VIEW m_Index{};
        std::uint32_t m_ConstantMask = 0, m_TableMask = 0;
        std::uint32_t m_Writes = 0, m_Reuses = 0;
        bool m_Enabled = true, m_HasVertex = false, m_HasIndex = false;
    };
}
