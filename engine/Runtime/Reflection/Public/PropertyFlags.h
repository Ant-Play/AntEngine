#pragma once

#include <cstdint>

namespace Ant::Reflection
{
    enum class PropertyTransactionPolicy : std::uint8_t
    {
        NotTransactional,
        AutomaticValue,
        CustomChange,
    };

    enum class PropertyFlags : std::uint32_t
    {
        None = 0,
        Editable = 1u << 0u,
        Serializable = 1u << 1u,
        Transient = 1u << 2u,
        ScriptVisible = 1u << 3u,
        ScriptCallable = 1u << 4u,
        ReadOnly = 1u << 5u,
        Advanced = 1u << 6u,
        DefaultIfMissing = 1u << 7u,
    };

    constexpr PropertyFlags operator|(PropertyFlags lhs, PropertyFlags rhs) noexcept
    {
        return static_cast<PropertyFlags>(
            static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
    }

    constexpr PropertyFlags operator&(PropertyFlags lhs, PropertyFlags rhs) noexcept
    {
        return static_cast<PropertyFlags>(
            static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
    }

    constexpr PropertyFlags& operator|=(PropertyFlags& lhs, PropertyFlags rhs) noexcept
    {
        lhs = lhs | rhs;
        return lhs;
    }

    constexpr bool HasAnyFlag(PropertyFlags flags, PropertyFlags flag) noexcept
    {
        return (flags & flag) != PropertyFlags::None;
    }

    enum class FunctionFlags : std::uint32_t
    {
        None = 0,
        ScriptCallable = 1u << 0u,
        ReadOnly = 1u << 1u,
    };

    constexpr FunctionFlags operator|(FunctionFlags lhs, FunctionFlags rhs) noexcept
    {
        return static_cast<FunctionFlags>(
            static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
    }

    constexpr FunctionFlags operator&(FunctionFlags lhs, FunctionFlags rhs) noexcept
    {
        return static_cast<FunctionFlags>(
            static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
    }
}
