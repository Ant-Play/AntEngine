#pragma once

#include "Memory/Memory.h"
#include "Misc/Assert.h"
#include "Templates/RefCounting.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <type_traits>
#include <utility>

namespace Ant
{
    template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe>
    class SharedPtr;

    template <typename T, PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe>
    class WeakPtr;

    template <typename T>
    class EnableSharedFromThis;

    namespace Detail
    {
        template <PtrThreadSafety Mode>
        class SharedControlBlockBase
        {
        public:
            void AddStrong() noexcept { m_StrongCount.fetch_add(1, std::memory_order_relaxed); }
            void AddWeak() noexcept { m_WeakCount.fetch_add(1, std::memory_order_relaxed); }

            [[nodiscard]] bool TryAddStrong() noexcept
            {
                std::uint32_t count = m_StrongCount.load(std::memory_order_acquire);
                while (count != 0)
                {
                    if (m_StrongCount.compare_exchange_weak(
                            count,
                            count + 1,
                            std::memory_order_acq_rel,
                            std::memory_order_acquire))
                    {
                        return true;
                    }
                }
                return false;
            }

            [[nodiscard]] std::uint32_t ReleaseStrong() noexcept
            {
                return m_StrongCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
            }

            [[nodiscard]] std::uint32_t ReleaseWeak() noexcept
            {
                return m_WeakCount.fetch_sub(1, std::memory_order_acq_rel) - 1;
            }

            [[nodiscard]] std::uint32_t GetStrongCount() const noexcept
            {
                return m_StrongCount.load(std::memory_order_acquire);
            }

            virtual void DestroyObject() noexcept = 0;
            virtual void DeleteBlock() noexcept = 0;

        protected:
            SharedControlBlockBase() = default;
            virtual ~SharedControlBlockBase() = default;

        private:
            std::atomic<std::uint32_t> m_StrongCount{1};
            std::atomic<std::uint32_t> m_WeakCount{1};
        };

        template <typename T, PtrThreadSafety Mode>
        class InPlaceSharedControlBlock final : public SharedControlBlockBase<Mode>
        {
        public:
            template <typename... TArgs>
            explicit InPlaceSharedControlBlock(TArgs&&... args)
            {
                new (&m_Storage) T(std::forward<TArgs>(args)...);
            }

            [[nodiscard]] T* GetObject() noexcept
            {
                return std::launder(reinterpret_cast<T*>(&m_Storage));
            }

            void DestroyObject() noexcept override
            {
                GetObject()->~T();
            }

            void DeleteBlock() noexcept override
            {
                this->~InPlaceSharedControlBlock();
                Memory::Free(this);
            }

        private:
            alignas(T) std::byte m_Storage[sizeof(T)];
        };
    }

    template <typename T, PtrThreadSafety Mode>
    class SharedPtr
    {
    public:
        using ControlBlock = Detail::SharedControlBlockBase<Mode>;

        constexpr SharedPtr() noexcept = default;
        constexpr SharedPtr(std::nullptr_t) noexcept {}

        SharedPtr(const SharedPtr& other) noexcept
            : m_Pointer(other.m_Pointer)
            , m_ControlBlock(other.m_ControlBlock)
        {
            AddStrongRef();
        }

        template <typename U>
            requires std::is_convertible_v<U*, T*>
        SharedPtr(const SharedPtr<U, Mode>& other) noexcept
            : m_Pointer(other.m_Pointer)
            , m_ControlBlock(other.m_ControlBlock)
        {
            AddStrongRef();
        }

        SharedPtr(SharedPtr&& other) noexcept
            : m_Pointer(other.m_Pointer)
            , m_ControlBlock(other.m_ControlBlock)
        {
            other.m_Pointer = nullptr;
            other.m_ControlBlock = nullptr;
        }

        ~SharedPtr()
        {
            ReleaseStrongRef();
        }

        SharedPtr& operator=(const SharedPtr& other) noexcept
        {
            if (this != &other)
            {
                ReleaseStrongRef();
                m_Pointer = other.m_Pointer;
                m_ControlBlock = other.m_ControlBlock;
                AddStrongRef();
            }
            return *this;
        }

        SharedPtr& operator=(SharedPtr&& other) noexcept
        {
            if (this != &other)
            {
                ReleaseStrongRef();
                m_Pointer = other.m_Pointer;
                m_ControlBlock = other.m_ControlBlock;
                other.m_Pointer = nullptr;
                other.m_ControlBlock = nullptr;
            }
            return *this;
        }

        [[nodiscard]] T* Get() const noexcept { return m_Pointer; }
        [[nodiscard]] T* get() const noexcept { return m_Pointer; }
        [[nodiscard]] explicit operator bool() const noexcept { return m_Pointer != nullptr; }
        [[nodiscard]] T& operator*() const noexcept { return *m_Pointer; }
        [[nodiscard]] T* operator->() const noexcept { return m_Pointer; }

        void Reset() noexcept
        {
            ReleaseStrongRef();
            m_Pointer = nullptr;
            m_ControlBlock = nullptr;
        }

        void reset() noexcept
        {
            Reset();
        }

        SharedPtr& operator=(std::nullptr_t) noexcept
        {
            Reset();
            return *this;
        }

        [[nodiscard]] std::uint32_t GetStrongCountForTesting() const noexcept
        {
            return m_ControlBlock != nullptr ? m_ControlBlock->GetStrongCount() : 0;
        }

    private:
        SharedPtr(T* pointer, ControlBlock* controlBlock, bool bAddStrong) noexcept
            : m_Pointer(pointer)
            , m_ControlBlock(controlBlock)
        {
            if (bAddStrong)
            {
                AddStrongRef();
            }
        }

        void AddStrongRef() noexcept
        {
            if (m_ControlBlock != nullptr)
            {
                m_ControlBlock->AddStrong();
            }
        }

        void ReleaseStrongRef() noexcept
        {
            if (m_ControlBlock == nullptr)
            {
                return;
            }

            ControlBlock* controlBlock = m_ControlBlock;
            if (controlBlock->ReleaseStrong() == 0)
            {
                controlBlock->DestroyObject();
                if (controlBlock->ReleaseWeak() == 0)
                {
                    controlBlock->DeleteBlock();
                }
            }
        }

        T* m_Pointer = nullptr;
        ControlBlock* m_ControlBlock = nullptr;

        template <typename U, PtrThreadSafety OtherMode>
        friend class SharedPtr;
        template <typename U, PtrThreadSafety OtherMode>
        friend class WeakPtr;
        template <typename U, typename... TArgs>
        friend SharedPtr<U> MakeShared(TArgs&&... args);
        template <typename U, typename... TArgs>
        friend SharedPtr<U> MakeSharedInPlace(TArgs&&... args);
        template <typename U, typename V, PtrThreadSafety CastMode>
        friend SharedPtr<U, CastMode> StaticPointerCast(
            const SharedPtr<V, CastMode>& pointer) noexcept;
        template <typename U, typename V, PtrThreadSafety CastMode>
        friend SharedPtr<U, CastMode> ConstPointerCast(
            const SharedPtr<V, CastMode>& pointer) noexcept;
        template <typename U, typename V, PtrThreadSafety CastMode>
        friend SharedPtr<U, CastMode> DynamicPointerCast(
            const SharedPtr<V, CastMode>& pointer) noexcept;
    };

    template <typename T, PtrThreadSafety Mode>
    class WeakPtr
    {
    public:
        using ControlBlock = Detail::SharedControlBlockBase<Mode>;

        constexpr WeakPtr() noexcept = default;
        constexpr WeakPtr(std::nullptr_t) noexcept {}

        WeakPtr(const SharedPtr<T, Mode>& shared) noexcept
            : m_Pointer(shared.m_Pointer)
            , m_ControlBlock(shared.m_ControlBlock)
        {
            AddWeakRef();
        }

        WeakPtr(const WeakPtr& other) noexcept
            : m_Pointer(other.m_Pointer)
            , m_ControlBlock(other.m_ControlBlock)
        {
            AddWeakRef();
        }

        WeakPtr(WeakPtr&& other) noexcept
            : m_Pointer(other.m_Pointer)
            , m_ControlBlock(other.m_ControlBlock)
        {
            other.m_Pointer = nullptr;
            other.m_ControlBlock = nullptr;
        }

        ~WeakPtr()
        {
            ReleaseWeakRef();
        }

        WeakPtr& operator=(const SharedPtr<T, Mode>& shared) noexcept
        {
            ReleaseWeakRef();
            m_Pointer = shared.m_Pointer;
            m_ControlBlock = shared.m_ControlBlock;
            AddWeakRef();
            return *this;
        }

        WeakPtr& operator=(const WeakPtr& other) noexcept
        {
            if (this != &other)
            {
                ReleaseWeakRef();
                m_Pointer = other.m_Pointer;
                m_ControlBlock = other.m_ControlBlock;
                AddWeakRef();
            }
            return *this;
        }

        [[nodiscard]] SharedPtr<T, Mode> Lock() const noexcept
        {
            if (m_ControlBlock == nullptr || !m_ControlBlock->TryAddStrong())
            {
                return {};
            }
            return SharedPtr<T, Mode>(m_Pointer, m_ControlBlock, false);
        }

        void Reset() noexcept
        {
            ReleaseWeakRef();
            m_Pointer = nullptr;
            m_ControlBlock = nullptr;
        }

    private:
        void AddWeakRef() noexcept
        {
            if (m_ControlBlock != nullptr)
            {
                m_ControlBlock->AddWeak();
            }
        }

        void ReleaseWeakRef() noexcept
        {
            if (m_ControlBlock != nullptr && m_ControlBlock->ReleaseWeak() == 0)
            {
                m_ControlBlock->DeleteBlock();
            }
        }

        T* m_Pointer = nullptr;
        ControlBlock* m_ControlBlock = nullptr;
    };

    template <typename T>
    class EnableSharedFromThis
    {
    public:
        [[nodiscard]] SharedPtr<T> AsShared() { return m_WeakThis.Lock(); }
        [[nodiscard]] SharedPtr<const T> AsShared() const { return m_WeakThis.Lock(); }

    private:
        mutable WeakPtr<T> m_WeakThis;

        template <typename U, typename... TArgs>
        friend SharedPtr<U> MakeShared(TArgs&&... args);
        template <typename U, typename... TArgs>
        friend SharedPtr<U> MakeSharedInPlace(TArgs&&... args);
    };

    template <typename T, typename... TArgs>
    [[nodiscard]] SharedPtr<T> MakeSharedInPlace(TArgs&&... args)
    {
        using ControlBlock = Detail::InPlaceSharedControlBlock<T, PtrThreadSafety::ThreadSafe>;
        constexpr std::size_t alignment = alignof(ControlBlock) > alignof(std::max_align_t)
            ? alignof(ControlBlock)
            : alignof(std::max_align_t);
        void* memory = Memory::AlignedMalloc(sizeof(ControlBlock), alignment, Memory::Tag::Core);
        if (memory == nullptr)
        {
            throw std::bad_alloc();
        }

        ControlBlock* controlBlock = nullptr;
        try
        {
            controlBlock = new (memory) ControlBlock(std::forward<TArgs>(args)...);
        }
        catch (...)
        {
            Memory::Free(memory);
            throw;
        }

        SharedPtr<T> shared(controlBlock->GetObject(), controlBlock, false);
        if constexpr (std::is_base_of_v<EnableSharedFromThis<T>, T>)
        {
            shared->m_WeakThis = shared;
        }
        return shared;
    }

    template <typename T, typename... TArgs>
    [[nodiscard]] SharedPtr<T> MakeShared(TArgs&&... args)
    {
        return MakeSharedInPlace<T>(std::forward<TArgs>(args)...);
    }

    template <typename T, typename U, PtrThreadSafety Mode>
    [[nodiscard]] bool operator==(
        const SharedPtr<T, Mode>& lhs,
        const SharedPtr<U, Mode>& rhs) noexcept
    {
        return lhs.Get() == rhs.Get();
    }

    template <typename T, typename U, PtrThreadSafety Mode>
    [[nodiscard]] bool operator!=(
        const SharedPtr<T, Mode>& lhs,
        const SharedPtr<U, Mode>& rhs) noexcept
    {
        return !(lhs == rhs);
    }

    template <typename T, PtrThreadSafety Mode>
    [[nodiscard]] bool operator==(const SharedPtr<T, Mode>& pointer, std::nullptr_t) noexcept
    {
        return pointer.Get() == nullptr;
    }

    template <typename T, PtrThreadSafety Mode>
    [[nodiscard]] bool operator==(std::nullptr_t, const SharedPtr<T, Mode>& pointer) noexcept
    {
        return pointer.Get() == nullptr;
    }

    template <typename T, PtrThreadSafety Mode>
    [[nodiscard]] bool operator!=(const SharedPtr<T, Mode>& pointer, std::nullptr_t) noexcept
    {
        return pointer.Get() != nullptr;
    }

    template <typename T, PtrThreadSafety Mode>
    [[nodiscard]] bool operator!=(std::nullptr_t, const SharedPtr<T, Mode>& pointer) noexcept
    {
        return pointer.Get() != nullptr;
    }
}
