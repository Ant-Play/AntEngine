#pragma once

#include <cstddef>
#include <cstdint>

namespace Ant::Reflection
{
    class TypeId final
    {
    public:
        constexpr TypeId() noexcept = default;

        template <typename T>
        static TypeId For() noexcept
        {
            static const std::uint8_t s_TypeAnchor = 0;
            return TypeId(reinterpret_cast<std::uintptr_t>(&s_TypeAnchor));
        }

        constexpr bool IsValid() const noexcept
        {
            return m_Value != 0;
        }

        constexpr std::uintptr_t GetValue() const noexcept
        {
            return m_Value;
        }

        friend constexpr bool operator==(const TypeId&, const TypeId&) noexcept = default;

    private:
        explicit constexpr TypeId(std::uintptr_t value) noexcept
            : m_Value(value)
        {
        }

        std::uintptr_t m_Value = 0;
    };
}
