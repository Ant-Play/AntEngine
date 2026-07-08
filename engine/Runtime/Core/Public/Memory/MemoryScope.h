#pragma once

#include "Memory/MemoryTag.h"

namespace Ant::Memory
{
    class ScopedMemoryTag final
    {
    public:
        explicit ScopedMemoryTag(Tag tag) noexcept;
        ~ScopedMemoryTag();

        ScopedMemoryTag(const ScopedMemoryTag&) = delete;
        ScopedMemoryTag& operator=(const ScopedMemoryTag&) = delete;

    private:
        Tag m_PreviousTag = Tag::Core;
    };

    [[nodiscard]] Tag GetCurrentMemoryTag() noexcept;
}

#define ANT_MEMORY_JOIN_IMPL(Left, Right) Left##Right
#define ANT_MEMORY_JOIN(Left, Right) ANT_MEMORY_JOIN_IMPL(Left, Right)
#define ANT_MEMORY_SCOPE(TagName)                                                                    \
    ::Ant::Memory::ScopedMemoryTag ANT_MEMORY_JOIN(AntMemoryScope_, __LINE__)(                       \
        ::Ant::Memory::Tag::TagName)
