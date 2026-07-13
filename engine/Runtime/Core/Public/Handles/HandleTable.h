#pragma once

#include "Handles/Handle.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace Ant::Core
{
    template <typename TObject, typename TTag>
    class HandleTable final
    {
    public:
        ~HandleTable() noexcept
        {
            DestroyAll();
        }

        template <typename... TArgs>
        [[nodiscard]] Handle<TTag> Emplace(TArgs&&... args)
        {
            if (m_bPayloadDestructionActive)
            {
                return {};
            }
            if (!m_FreeList.empty())
            {
                const std::uint32_t index = m_FreeList.back();
                m_FreeList.pop_back();
                Slot& slot = m_Slots[index];
                slot.m_Object.emplace(std::forward<TArgs>(args)...);
                ++m_LiveCount;
                return Handle<TTag>(index, slot.m_Generation);
            }

            Slot& slot = m_Slots.emplace_back();
            slot.m_Generation = 1;
            slot.m_Object.emplace(std::forward<TArgs>(args)...);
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

        bool Remove(Handle<TTag> handle)
        {
            if (m_bPayloadDestructionActive)
            {
                return false;
            }
            Slot* slot = ResolveSlot(handle);
            if (slot == nullptr)
            {
                return false;
            }

            m_FreeList.reserve(m_FreeList.size() + 1);
            AdvanceGeneration(*slot);
            --m_LiveCount;
            {
                PayloadDestructionGuard payloadDestructionGuard(m_bPayloadDestructionActive);
                slot->m_Object.reset();
            }
            m_FreeList.push_back(handle.m_Index);
            return true;
        }

        void Clear()
        {
            if (m_bPayloadDestructionActive)
            {
                return;
            }
            m_FreeList.reserve(m_Slots.size());
            DestroyAll();
            for (std::uint32_t index = 0; index < m_Slots.size(); ++index)
            {
                m_FreeList.push_back(index);
            }
        }

        void DestroyAll() noexcept
        {
            if (m_bPayloadDestructionActive)
            {
                return;
            }
            m_FreeList.clear();
            for (Slot& slot : m_Slots)
            {
                if (slot.m_Object.has_value())
                {
                    AdvanceGeneration(slot);
                }
            }
            m_LiveCount = 0;

            PayloadDestructionGuard payloadDestructionGuard(m_bPayloadDestructionActive);
            for (Slot& slot : m_Slots)
            {
                slot.m_Object.reset();
            }
        }

        [[nodiscard]] std::size_t GetLiveCount() const noexcept { return m_LiveCount; }

    private:
        struct Slot final
        {
            std::uint32_t m_Generation = 1;
            std::optional<TObject> m_Object;
        };

        class PayloadDestructionGuard final
        {
        public:
            explicit PayloadDestructionGuard(bool& active) noexcept
                : m_Active(active)
            {
                m_Active = true;
            }

            PayloadDestructionGuard(const PayloadDestructionGuard&) = delete;
            PayloadDestructionGuard& operator=(const PayloadDestructionGuard&) = delete;

            ~PayloadDestructionGuard()
            {
                m_Active = false;
            }

        private:
            bool& m_Active;
        };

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
            if (!handle.IsValid() || handle.m_Index >= m_Slots.size())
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
            if (!handle.IsValid() || handle.m_Index >= m_Slots.size())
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

        std::vector<Slot> m_Slots;
        std::vector<std::uint32_t> m_FreeList;
        std::size_t m_LiveCount = 0;
        bool m_bPayloadDestructionActive = false;
    };
}
