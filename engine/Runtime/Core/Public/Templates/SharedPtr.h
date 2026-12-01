#pragma once

#include "Memory/Memory.h"
#include "Misc/Assert.h"
#include "Templates/RefCounting.h"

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
            void AddStrong() noexcept { m_StrongCount.Increment(); }
            void AddWeak() noexcept { m_WeakCount.Increment(); }

            [[nodiscard]] bool TryAddStrong() noexcept
            {
                return m_StrongCount.TryIncrementIfNonZero();
            }

            [[nodiscard]] std::uint32_t ReleaseStrong() noexcept
            {
                return m_StrongCount.Decrement();
            }

            [[nodiscard]] std::uint32_t ReleaseWeak() noexcept
            {
                return m_WeakCount.Decrement();
            }

            [[nodiscard]] std::uint32_t GetStrongCount() const noexcept
            {
                return m_StrongCount.Load();
            }

            virtual void DestroyObject() noexcept = 0;
            virtual void DeleteBlock() noexcept = 0;

        protected:
            SharedControlBlockBase() = default;
            virtual ~SharedControlBlockBase() = default;

        private:
            RefCountStorage<Mode> m_StrongCount{1};
            RefCountStorage<Mode> m_WeakCount{1};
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

        // A count snapshot. Reusing storage requires external synchronization
        // against new owners or concurrent weak-pointer promotion.
        [[nodiscard]] bool IsUnique() const noexcept
        {
            return m_ControlBlock != nullptr && m_ControlBlock->GetStrongCount() == 1;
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
        template <typename U, PtrThreadSafety MakeMode, typename... TArgs>
        friend SharedPtr<U, MakeMode> MakeShared(TArgs&&... args);
        template <typename U, PtrThreadSafety MakeMode, typename... TArgs>
        friend SharedPtr<U, MakeMode> MakeSharedInPlace(TArgs&&... args);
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

        template <typename U, PtrThreadSafety MakeMode, typename... TArgs>
        friend SharedPtr<U, MakeMode> MakeShared(TArgs&&... args);
        template <typename U, PtrThreadSafety MakeMode, typename... TArgs>
        friend SharedPtr<U, MakeMode> MakeSharedInPlace(TArgs&&... args);
    };

    template <
        typename T,
        PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe,
        typename... TArgs>
    [[nodiscard]] SharedPtr<T, Mode> MakeSharedInPlace(TArgs&&... args)
    {
        using ControlBlock = Detail::InPlaceSharedControlBlock<T, Mode>;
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

        SharedPtr<T, Mode> shared(controlBlock->GetObject(), controlBlock, false);
        if constexpr (std::is_base_of_v<EnableSharedFromThis<T>, T>)
        {
            static_assert(
                Mode == PtrThreadSafety::ThreadSafe,
                "EnableSharedFromThis currently supports thread-safe SharedPtr only");
            shared->m_WeakThis = shared;
        }
        return shared;
    }

    template <
        typename T,
        PtrThreadSafety Mode = PtrThreadSafety::ThreadSafe,
        typename... TArgs>
    [[nodiscard]] SharedPtr<T, Mode> MakeShared(TArgs&&... args)
    {
        return MakeSharedInPlace<T, Mode>(std::forward<TArgs>(args)...);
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
