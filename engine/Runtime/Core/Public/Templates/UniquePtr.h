#pragma once

#include "Memory/Memory.h"

#include <cstddef>
#include <new>
#include <type_traits>
#include <utility>

namespace Ant
{
    template <typename T>
    struct DefaultDelete
    {
        // DefaultDelete pairs with MakeUnique/Ant::Memory allocations.
        using DeleteFunction = void (*)(T*) noexcept;

        constexpr DefaultDelete() noexcept = default;

        template <typename U>
            requires std::is_convertible_v<U*, T*>
        constexpr DefaultDelete(const DefaultDelete<U>&) noexcept
            : m_Delete(&DeleteAs<U>)
        {
        }

        void operator()(T* pointer) const noexcept
        {
            if (pointer != nullptr)
            {
                m_Delete(pointer);
            }
        }

    private:
        template <typename U>
        static void DeleteAs(T* pointer) noexcept
        {
            U* object = static_cast<U*>(pointer);
            object->~U();
            Memory::Free(object);
        }

        DeleteFunction m_Delete = &DeleteAs<T>;

        template <typename>
        friend struct DefaultDelete;
    };

    template <typename T>
    struct DefaultDelete<T[]>
    {
        std::size_t m_Count = 0;

        void operator()(T* pointer) const noexcept
        {
            if (pointer == nullptr)
            {
                return;
            }

            for (std::size_t index = 0; index < m_Count; ++index)
            {
                pointer[index].~T();
            }
            Memory::Free(pointer);
        }
    };

    template <typename T, typename TDeleter = DefaultDelete<T>>
    class UniquePtr final
    {
    public:
        constexpr UniquePtr() noexcept = default;

        constexpr UniquePtr(std::nullptr_t) noexcept
        {
        }

        explicit UniquePtr(T* pointer) noexcept
            : m_Pointer(pointer)
        {
        }

        UniquePtr(T* pointer, TDeleter deleter) noexcept
            : m_Pointer(pointer)
            , m_Deleter(std::move(deleter))
        {
        }

        UniquePtr(UniquePtr&& other) noexcept
            : m_Pointer(other.Release())
            , m_Deleter(std::move(other.m_Deleter))
        {
        }

        template <typename U, typename UDeleter>
            requires std::is_convertible_v<U*, T*> && std::is_constructible_v<TDeleter, UDeleter>
        UniquePtr(UniquePtr<U, UDeleter>&& other) noexcept
            : m_Pointer(other.Release())
            , m_Deleter(std::move(other.m_Deleter))
        {
        }

        UniquePtr& operator=(UniquePtr&& other) noexcept
        {
            if (this != &other)
            {
                Reset(other.Release());
                m_Deleter = std::move(other.m_Deleter);
            }
            return *this;
        }

        UniquePtr& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        UniquePtr(const UniquePtr&) = delete;
        UniquePtr& operator=(const UniquePtr&) = delete;

        ~UniquePtr()
        {
            Reset();
        }

        [[nodiscard]] T* Get() const noexcept { return m_Pointer; }
        [[nodiscard]] T* get() const noexcept { return m_Pointer; }

        [[nodiscard]] T* Release() noexcept
        {
            T* pointer = m_Pointer;
            m_Pointer = nullptr;
            return pointer;
        }

        void Reset(T* pointer = nullptr) noexcept
        {
            T* oldPointer = m_Pointer;
            m_Pointer = pointer;
            if (oldPointer != nullptr)
            {
                m_Deleter(oldPointer);
            }
        }

        void reset(T* pointer = nullptr) noexcept { Reset(pointer); }

        [[nodiscard]] explicit operator bool() const noexcept { return m_Pointer != nullptr; }
        [[nodiscard]] T& operator*() const noexcept { return *m_Pointer; }
        [[nodiscard]] T* operator->() const noexcept { return m_Pointer; }

    private:
        T* m_Pointer = nullptr;
        TDeleter m_Deleter{};

        template <typename, typename>
        friend class UniquePtr;
    };

    template <typename T, typename TDeleter>
    class UniquePtr<T[], TDeleter> final
    {
    public:
        constexpr UniquePtr() noexcept = default;

        constexpr UniquePtr(std::nullptr_t) noexcept
        {
        }

        UniquePtr(T* pointer, TDeleter deleter) noexcept
            : m_Pointer(pointer)
            , m_Deleter(std::move(deleter))
        {
        }

        UniquePtr(UniquePtr&& other) noexcept
            : m_Pointer(other.Release())
            , m_Deleter(std::move(other.m_Deleter))
        {
        }

        UniquePtr& operator=(UniquePtr&& other) noexcept
        {
            if (this != &other)
            {
                Reset(other.Release());
                m_Deleter = std::move(other.m_Deleter);
            }
            return *this;
        }

        UniquePtr& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        UniquePtr(const UniquePtr&) = delete;
        UniquePtr& operator=(const UniquePtr&) = delete;

        ~UniquePtr()
        {
            Reset();
        }

        [[nodiscard]] T* Get() const noexcept { return m_Pointer; }
        [[nodiscard]] T* get() const noexcept { return m_Pointer; }

        [[nodiscard]] T* Release() noexcept
        {
            T* pointer = m_Pointer;
            m_Pointer = nullptr;
            return pointer;
        }

        void Reset(T* pointer = nullptr) noexcept
        {
            T* oldPointer = m_Pointer;
            m_Pointer = pointer;
            if (oldPointer != nullptr)
            {
                m_Deleter(oldPointer);
            }
        }

        void reset(T* pointer = nullptr) noexcept { Reset(pointer); }

        [[nodiscard]] explicit operator bool() const noexcept { return m_Pointer != nullptr; }
        [[nodiscard]] T& operator[](std::size_t index) const noexcept { return m_Pointer[index]; }

    private:
        T* m_Pointer = nullptr;
        TDeleter m_Deleter{};
    };

    template <typename T, typename... TArgs>
    [[nodiscard]] UniquePtr<T> MakeUnique(TArgs&&... args)
    {
        constexpr std::size_t alignment =
            alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
        void* memory = Memory::AlignedMalloc(sizeof(T), alignment, Memory::Tag::Core);
        if (memory == nullptr)
        {
            throw std::bad_alloc();
        }

        try
        {
            return UniquePtr<T>(new (memory) T(std::forward<TArgs>(args)...));
        }
        catch (...)
        {
            Memory::Free(memory);
            throw;
        }
    }

    template <typename T>
    [[nodiscard]] UniquePtr<T[], DefaultDelete<T[]>> MakeUniqueArray(std::size_t count)
    {
        if (count == 0)
        {
            return UniquePtr<T[], DefaultDelete<T[]>>(nullptr, DefaultDelete<T[]>{0});
        }

        constexpr std::size_t alignment =
            alignof(T) > alignof(std::max_align_t) ? alignof(T) : alignof(std::max_align_t);
        void* memory = Memory::AlignedMalloc(sizeof(T) * count, alignment, Memory::Tag::Core);
        if (memory == nullptr)
        {
            throw std::bad_alloc();
        }

        T* array = static_cast<T*>(memory);
        std::size_t constructedCount = 0;
        try
        {
            for (; constructedCount < count; ++constructedCount)
            {
                new (&array[constructedCount]) T();
            }
        }
        catch (...)
        {
            for (std::size_t index = 0; index < constructedCount; ++index)
            {
                array[index].~T();
            }
            Memory::Free(array);
            throw;
        }

        return UniquePtr<T[], DefaultDelete<T[]>>(array, DefaultDelete<T[]>{count});
    }

    template <typename T, typename TDeleter>
    [[nodiscard]] bool operator==(const UniquePtr<T, TDeleter>& pointer, std::nullptr_t) noexcept
    {
        return pointer.Get() == nullptr;
    }

    template <typename T, typename TDeleter>
    [[nodiscard]] bool operator==(std::nullptr_t, const UniquePtr<T, TDeleter>& pointer) noexcept
    {
        return pointer.Get() == nullptr;
    }

    template <typename T, typename TDeleter>
    [[nodiscard]] bool operator!=(const UniquePtr<T, TDeleter>& pointer, std::nullptr_t) noexcept
    {
        return pointer.Get() != nullptr;
    }

    template <typename T, typename TDeleter>
    [[nodiscard]] bool operator!=(std::nullptr_t, const UniquePtr<T, TDeleter>& pointer) noexcept
    {
        return pointer.Get() != nullptr;
    }
}
