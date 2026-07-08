#pragma once

#include <atomic>
#include <cstdint>
#include <type_traits>

namespace Ant
{
    enum class PtrThreadSafety
    {
        NotThreadSafe,
        ThreadSafe,
    };

    namespace Detail
    {
        template <PtrThreadSafety Mode>
        class RefCountStorage final
        {
        public:
            void Increment() const noexcept
            {
                if constexpr (Mode == PtrThreadSafety::ThreadSafe)
                {
                    m_Count.fetch_add(1, std::memory_order_relaxed);
                }
                else
                {
                    ++m_Count;
                }
            }

            [[nodiscard]] std::uint32_t Decrement() const noexcept
            {
                if constexpr (Mode == PtrThreadSafety::ThreadSafe)
                {
                    return m_Count.fetch_sub(1, std::memory_order_acq_rel) - 1;
                }
                else
                {
                    return --m_Count;
                }
            }

            [[nodiscard]] std::uint32_t Load() const noexcept
            {
                if constexpr (Mode == PtrThreadSafety::ThreadSafe)
                {
                    return m_Count.load(std::memory_order_acquire);
                }
                else
                {
                    return m_Count;
                }
            }

        private:
            mutable std::conditional_t<
                Mode == PtrThreadSafety::ThreadSafe,
                std::atomic<std::uint32_t>,
                std::uint32_t>
                m_Count{0};
        };
    }

    template <PtrThreadSafety Mode>
    class RefCountedBase
    {
    public:
        void AddRef() const noexcept { m_RefCount.Increment(); }

        void ReleaseRef() const noexcept
        {
            if (m_RefCount.Decrement() == 0)
            {
                delete this;
            }
        }

        [[nodiscard]] std::uint32_t GetRefCountForTesting() const noexcept
        {
            return m_RefCount.Load();
        }

    protected:
        RefCountedBase() = default;
        virtual ~RefCountedBase() = default;

    private:
        Detail::RefCountStorage<Mode> m_RefCount;
    };
}
