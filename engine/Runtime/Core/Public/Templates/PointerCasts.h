#pragma once

#include "Templates/SharedPtr.h"
#include "Templates/SharedRef.h"

#include <type_traits>

namespace Ant
{
    template <typename T, typename U, PtrThreadSafety Mode>
    [[nodiscard]] SharedPtr<T, Mode> StaticPointerCast(const SharedPtr<U, Mode>& pointer) noexcept
    {
        return SharedPtr<T, Mode>(
            static_cast<T*>(pointer.m_Pointer),
            pointer.m_ControlBlock,
            true);
    }

    template <typename T, typename U, PtrThreadSafety Mode>
    [[nodiscard]] SharedPtr<T, Mode> ConstPointerCast(const SharedPtr<U, Mode>& pointer) noexcept
    {
        return SharedPtr<T, Mode>(const_cast<T*>(pointer.m_Pointer), pointer.m_ControlBlock, true);
    }

    template <typename T, typename U, PtrThreadSafety Mode>
    [[nodiscard]] SharedPtr<T, Mode> DynamicPointerCast(const SharedPtr<U, Mode>& pointer) noexcept
    {
        T* casted = dynamic_cast<T*>(pointer.m_Pointer);
        if (casted == nullptr)
        {
            return {};
        }

        return SharedPtr<T, Mode>(casted, pointer.m_ControlBlock, true);
    }

    template <typename T, typename U>
    [[nodiscard]] SharedRef<T> StaticPointerCast(const SharedRef<U>& pointer)
    {
        return SharedRef<T>(StaticPointerCast<T>(pointer.ToSharedPtr()));
    }

    template <typename T, typename U>
    [[nodiscard]] SharedRef<T> ConstPointerCast(const SharedRef<U>& pointer)
    {
        return SharedRef<T>(ConstPointerCast<T>(pointer.ToSharedPtr()));
    }

    template <typename T, typename U>
    [[nodiscard]] SharedPtr<T> DynamicPointerCast(const SharedRef<U>& pointer) noexcept
    {
        return DynamicPointerCast<T>(pointer.ToSharedPtr());
    }
}
