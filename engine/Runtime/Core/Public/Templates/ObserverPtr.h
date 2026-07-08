#pragma once

#include <cstddef>

namespace Ant
{
    template <typename T>
    class ObserverPtr final
    {
    public:
        constexpr ObserverPtr() noexcept = default;
        constexpr ObserverPtr(std::nullptr_t) noexcept {}
        explicit constexpr ObserverPtr(T* pointer) noexcept
            : m_Pointer(pointer)
        {
        }

        [[nodiscard]] constexpr T* Get() const noexcept { return m_Pointer; }
        [[nodiscard]] constexpr explicit operator bool() const noexcept { return m_Pointer != nullptr; }
        [[nodiscard]] constexpr T& operator*() const noexcept { return *m_Pointer; }
        [[nodiscard]] constexpr T* operator->() const noexcept { return m_Pointer; }

    private:
        T* m_Pointer = nullptr;
    };
}
