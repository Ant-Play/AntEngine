#pragma once

#include <utility>

namespace Ant
{
    template <typename T>
    class IntrusivePtr final
    {
    public:
        IntrusivePtr() noexcept = default;

        explicit IntrusivePtr(T* pointer, bool bAddRef = true) noexcept
            : m_Pointer(pointer)
        {
            if (m_Pointer != nullptr && bAddRef)
            {
                m_Pointer->AddRef();
            }
        }

        IntrusivePtr(const IntrusivePtr& other) noexcept
            : m_Pointer(other.m_Pointer)
        {
            if (m_Pointer != nullptr)
            {
                m_Pointer->AddRef();
            }
        }

        IntrusivePtr(IntrusivePtr&& other) noexcept
            : m_Pointer(other.m_Pointer)
        {
            other.m_Pointer = nullptr;
        }

        IntrusivePtr& operator=(const IntrusivePtr& other) noexcept
        {
            if (this != &other)
            {
                Reset(other.m_Pointer);
            }
            return *this;
        }

        IntrusivePtr& operator=(IntrusivePtr&& other) noexcept
        {
            if (this != &other)
            {
                Reset(nullptr);
                m_Pointer = other.m_Pointer;
                other.m_Pointer = nullptr;
            }
            return *this;
        }

        ~IntrusivePtr()
        {
            Reset(nullptr);
        }

        [[nodiscard]] T* Get() const noexcept { return m_Pointer; }
        [[nodiscard]] explicit operator bool() const noexcept { return m_Pointer != nullptr; }
        [[nodiscard]] T& operator*() const noexcept { return *m_Pointer; }
        [[nodiscard]] T* operator->() const noexcept { return m_Pointer; }

        void Reset(T* pointer = nullptr, bool bAddRef = true) noexcept
        {
            if (pointer != nullptr && bAddRef)
            {
                pointer->AddRef();
            }

            T* oldPointer = m_Pointer;
            m_Pointer = pointer;
            if (oldPointer != nullptr)
            {
                oldPointer->ReleaseRef();
            }
        }

    private:
        T* m_Pointer = nullptr;
    };
}
