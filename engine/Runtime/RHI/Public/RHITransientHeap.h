#pragma once

#include "RHIResource.h"

namespace Ant::RHI
{
    enum class TransientHeapClass : std::uint8_t
    {
        Mixed, Buffer, Texture, RenderTargetOrDepth, Count,
    };

    struct TransientAllocationInfo
    {
        std::uint64_t m_Bytes = 0;
        std::uint64_t m_Alignment = 0;
        TransientHeapClass m_Class = TransientHeapClass::Mixed;
    };

    class IRHITransientHeap
    {
    public:
        virtual ~IRHITransientHeap() = default;
        [[nodiscard]] virtual std::uint64_t GetSize() const noexcept = 0;
        [[nodiscard]] virtual std::uint64_t GetAlignment() const noexcept = 0;
        [[nodiscard]] virtual TransientHeapClass GetClass() const noexcept = 0;
    };
}
