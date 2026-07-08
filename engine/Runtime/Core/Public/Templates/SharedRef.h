#pragma once

#include "Templates/SharedPtr.h"

namespace Ant
{
    template <typename T>
    class SharedRef final
    {
    public:
        explicit SharedRef(SharedPtr<T> pointer)
            : m_Pointer(std::move(pointer))
        {
            ANT_CHECKF(m_Pointer, "SharedRef cannot be constructed from null");
        }

        [[nodiscard]] T* Get() const noexcept { return m_Pointer.Get(); }
        [[nodiscard]] T& operator*() const noexcept { return *m_Pointer; }
        [[nodiscard]] T* operator->() const noexcept { return m_Pointer.Get(); }
        [[nodiscard]] SharedPtr<T> ToSharedPtr() const noexcept { return m_Pointer; }

    private:
        SharedPtr<T> m_Pointer;
    };

    template <typename T, typename... TArgs>
    [[nodiscard]] SharedRef<T> MakeRef(TArgs&&... args)
    {
        return SharedRef<T>(MakeShared<T>(std::forward<TArgs>(args)...));
    }
}
