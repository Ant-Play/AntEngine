#pragma once

#include "Handles/Handle.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <limits>
#include <optional>
#include <utility>

namespace Ant::Core
{
    template <typename TObject, typename TTag>
    class HandleTable final
    {
    public:
        HandleTable() = default;
        HandleTable(const HandleTable&) = delete;
        HandleTable& operator=(const HandleTable&) = delete;
        HandleTable(HandleTable&&) = delete;
        HandleTable& operator=(HandleTable&&) = delete;

        ~HandleTable() noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                std::terminate();
            }
            DestroyAll();
        }

        template <typename... TArgs>
        [[nodiscard]] Handle<TTag> Emplace(TArgs&&... args)
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                return {};
            }
            PayloadMutationGuard payloadMutationGuard(
                m_PayloadMutationPhase,
                PayloadMutationPhase::Constructing);

            if (m_FreeHead != InvalidFreeIndex)
            {
                const std::uint32_t index = m_FreeHead;
                Slot& slot = m_Slots[index];
                slot.m_Object.emplace(std::forward<TArgs>(args)...);
                m_FreeHead = slot.m_NextFree;
                slot.m_NextFree = InvalidFreeIndex;
                ++m_LiveCount;
                return Handle<TTag>(index, slot.m_Generation);
            }
            if (m_Slots.size() >= static_cast<std::size_t>(InvalidFreeIndex))
            {
                return {};
            }

            Slot& slot = m_Slots.emplace_back();
            slot.m_Generation = 1;
            try
            {
                slot.m_Object.emplace(std::forward<TArgs>(args)...);
            }
            catch (...)
            {
                m_Slots.pop_back();
                throw;
            }
            ++m_LiveCount;
            return Handle<TTag>(
                static_cast<std::uint32_t>(m_Slots.size() - 1),
                slot.m_Generation);
        }

        [[nodiscard]] Handle<TTag> Insert(TObject object)
        {
            return Emplace(std::move(object));
        }

        [[nodiscard]] TObject* Resolve(Handle<TTag> handle) noexcept
        {
            Slot* slot = ResolveSlot(handle);
            return slot != nullptr ? std::addressof(*slot->m_Object) : nullptr;
        }

        [[nodiscard]] const TObject* Resolve(Handle<TTag> handle) const noexcept
        {
            const Slot* slot = ResolveSlot(handle);
            return slot != nullptr ? std::addressof(*slot->m_Object) : nullptr;
        }

        bool Remove(Handle<TTag> handle) noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                return false;
            }
            Slot* slot = ResolveSlot(handle);
            if (slot == nullptr)
            {
                return false;
            }

            PayloadMutationGuard payloadMutationGuard(
                m_PayloadMutationPhase,
                PayloadMutationPhase::Destroying);
            AdvanceGeneration(*slot);
            --m_LiveCount;
            slot->m_Object.reset();
            slot->m_NextFree = m_FreeHead;
            m_FreeHead = handle.m_Index;
            return true;
        }

        void Clear() noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                return;
            }
            PayloadMutationGuard payloadMutationGuard(
                m_PayloadMutationPhase,
                PayloadMutationPhase::Destroying);
            DestroyAllInternal();
            RebuildFreeList();
        }

        void DestroyAll() noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                return;
            }
            PayloadMutationGuard payloadMutationGuard(
                m_PayloadMutationPhase,
                PayloadMutationPhase::Destroying);
            DestroyAllInternal();
            RebuildFreeList();
        }

        [[nodiscard]] std::size_t GetLiveCount() const noexcept { return m_LiveCount; }

    private:
        static constexpr std::uint32_t InvalidFreeIndex =
            std::numeric_limits<std::uint32_t>::max();

        enum class PayloadMutationPhase : std::uint8_t
        {
            Idle,
            Constructing,
            Destroying,
        };

        struct Slot final
        {
            std::uint32_t m_Generation = 1;
            std::uint32_t m_NextFree = InvalidFreeIndex;
            std::optional<TObject> m_Object;
        };

        class PayloadMutationGuard final
        {
        public:
            PayloadMutationGuard(
                PayloadMutationPhase& activePhase,
                PayloadMutationPhase guardedPhase) noexcept
                : m_ActivePhase(activePhase)
            {
                m_ActivePhase = guardedPhase;
            }

            PayloadMutationGuard(const PayloadMutationGuard&) = delete;
            PayloadMutationGuard& operator=(const PayloadMutationGuard&) = delete;

            ~PayloadMutationGuard() noexcept
            {
                m_ActivePhase = PayloadMutationPhase::Idle;
            }

        private:
            PayloadMutationPhase& m_ActivePhase;
        };

        void DestroyAllInternal() noexcept
        {
            m_FreeHead = InvalidFreeIndex;
            for (Slot& slot : m_Slots)
            {
                slot.m_NextFree = InvalidFreeIndex;
                if (slot.m_Object.has_value())
                {
                    AdvanceGeneration(slot);
                }
            }
            m_LiveCount = 0;

            for (Slot& slot : m_Slots)
            {
                slot.m_Object.reset();
            }
        }

        void RebuildFreeList() noexcept
        {
            m_FreeHead = InvalidFreeIndex;
            for (std::size_t index = m_Slots.size(); index > 0; --index)
            {
                const std::uint32_t slotIndex = static_cast<std::uint32_t>(index - 1);
                m_Slots[slotIndex].m_NextFree = m_FreeHead;
                m_FreeHead = slotIndex;
            }
        }

        static void AdvanceGeneration(Slot& slot) noexcept
        {
            ++slot.m_Generation;
            if (slot.m_Generation == 0)
            {
                slot.m_Generation = 1;
            }
        }

        [[nodiscard]] Slot* ResolveSlot(Handle<TTag> handle) noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle || !handle.IsValid() ||
                handle.m_Index >= m_Slots.size())
            {
                return nullptr;
            }

            Slot& slot = m_Slots[handle.m_Index];
            if (slot.m_Generation != handle.m_Generation || !slot.m_Object.has_value())
            {
                return nullptr;
            }

            return &slot;
        }

        [[nodiscard]] const Slot* ResolveSlot(Handle<TTag> handle) const noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle || !handle.IsValid() ||
                handle.m_Index >= m_Slots.size())
            {
                return nullptr;
            }

            const Slot& slot = m_Slots[handle.m_Index];
            if (slot.m_Generation != handle.m_Generation || !slot.m_Object.has_value())
            {
                return nullptr;
            }

            return &slot;
        }

        std::deque<Slot> m_Slots;
        std::uint32_t m_FreeHead = InvalidFreeIndex;
        std::size_t m_LiveCount = 0;
        PayloadMutationPhase m_PayloadMutationPhase = PayloadMutationPhase::Idle;
    };
}
