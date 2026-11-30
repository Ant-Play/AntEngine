#pragma once

#include "Handles/Handle.h"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <list>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace Ant::Core
{
    template <typename TObject, typename TTag, typename TGeneration = std::uint32_t>
    class HandleTable final
    {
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
            TGeneration m_Generation = 1;
            std::uint32_t m_NextFree = InvalidFreeIndex;
            std::optional<TObject> m_Object;
        };

        struct PreparedReuse final
        {
            template <typename... TArgs>
            explicit PreparedReuse(Slot& slot, TArgs&&... args)
                : m_Slot(&slot)
                , m_Object(std::in_place, std::forward<TArgs>(args)...)
            {
            }

            Slot* m_Slot = nullptr;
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

    public:
        static_assert(std::is_unsigned_v<TGeneration>);
        static_assert(sizeof(TGeneration) <= sizeof(std::uint32_t));

        class DetachedInsertionBatch final
        {
        public:
            DetachedInsertionBatch() noexcept = default;
            DetachedInsertionBatch(const DetachedInsertionBatch&) = delete;
            DetachedInsertionBatch& operator=(const DetachedInsertionBatch&) = delete;

            DetachedInsertionBatch(DetachedInsertionBatch&& other) noexcept
            {
                MoveFrom(std::move(other));
            }

            DetachedInsertionBatch& operator=(DetachedInsertionBatch&& other) noexcept
            {
                if (this != &other)
                {
                    DestroyDetachedOwnership();
                    MoveFrom(std::move(other));
                }
                return *this;
            }

            ~DetachedInsertionBatch() noexcept
            {
                DestroyDetachedOwnership();
            }

            template <typename... TArgs>
            [[nodiscard]] Handle<TTag> Emplace(TArgs&&... args)
            {
                static_assert(
                    std::is_nothrow_move_constructible_v<TObject>,
                    "Detached HandleTable publication requires a nothrow-movable payload");
                if (!IsCurrent())
                {
                    return {};
                }

                PayloadMutationGuard payloadMutationGuard(
                    m_Table->m_PayloadMutationPhase,
                    PayloadMutationPhase::Constructing);
                m_PreparedObjects.reserve(m_PreparedObjects.size() + 1);
                if (m_CandidateFreeHead != InvalidFreeIndex)
                {
                    const std::uint32_t index = m_CandidateFreeHead;
                    Slot& slot = *m_CandidateDirectory[index];
                    m_PreparedReuses.emplace_back(slot, std::forward<TArgs>(args)...);
                    const Handle<TTag> handle(
                        index,
                        static_cast<std::uint32_t>(slot.m_Generation));
                    m_PreparedObjects.push_back(PreparedObjectView{
                        .m_Handle = handle,
                        .m_Object = std::addressof(*m_PreparedReuses.back().m_Object),
                    });
                    m_CandidateFreeHead = slot.m_NextFree;
                    ++m_CandidateLiveCount;
                    ++m_PreparedInsertionCount;
                    return handle;
                }
                if (m_CandidateDirectory.size() >= static_cast<std::size_t>(InvalidFreeIndex))
                {
                    return {};
                }

                m_CandidateDirectory.reserve(m_CandidateDirectory.size() + 1);
                Slot& slot = m_DetachedSlots.emplace_back();
                try
                {
                    slot.m_Object.emplace(std::forward<TArgs>(args)...);
                }
                catch (...)
                {
                    m_DetachedSlots.pop_back();
                    throw;
                }
                const std::uint32_t index =
                    static_cast<std::uint32_t>(m_CandidateDirectory.size());
                m_CandidateDirectory.push_back(&slot);
                const Handle<TTag> handle(index, 1);
                m_PreparedObjects.push_back(PreparedObjectView{
                    .m_Handle = handle,
                    .m_Object = std::addressof(*slot.m_Object),
                });
                ++m_CandidateLiveCount;
                ++m_PreparedInsertionCount;
                return handle;
            }

            [[nodiscard]] TObject* ResolvePrepared(Handle<TTag> handle) noexcept
            {
                if (!IsPrepared())
                {
                    return nullptr;
                }
                for (const PreparedObjectView& prepared : m_PreparedObjects)
                {
                    if (prepared.m_Handle == handle)
                    {
                        return prepared.m_Object;
                    }
                }
                return nullptr;
            }

            [[nodiscard]] const TObject* ResolvePrepared(
                Handle<TTag> handle) const noexcept
            {
                if (!IsPrepared())
                {
                    return nullptr;
                }
                for (const PreparedObjectView& prepared : m_PreparedObjects)
                {
                    if (prepared.m_Handle == handle)
                    {
                        return prepared.m_Object;
                    }
                }
                return nullptr;
            }

            [[nodiscard]] bool IsPrepared() const noexcept
            {
                return m_Phase == BatchPhase::Prepared && m_Table != nullptr;
            }

            [[nodiscard]] bool IsCurrent() const noexcept
            {
                return IsPrepared()
                    && m_Table->m_PayloadMutationPhase == PayloadMutationPhase::Idle
                    && m_Table->m_MutationRevision == m_CapturedMutationRevision;
            }

            [[nodiscard]] bool Publish() noexcept
            {
                static_assert(
                    std::is_nothrow_move_constructible_v<TObject>,
                    "Detached HandleTable publication requires a nothrow-movable payload");
                if (!IsCurrent())
                {
                    return false;
                }

                HandleTable& table = *m_Table;
                PayloadMutationGuard payloadMutationGuard(
                    table.m_PayloadMutationPhase,
                    PayloadMutationPhase::Constructing);
                for (PreparedReuse& preparedReuse : m_PreparedReuses)
                {
                    preparedReuse.m_Slot->m_Object.emplace(
                        std::move(*preparedReuse.m_Object));
                    preparedReuse.m_Slot->m_NextFree = InvalidFreeIndex;
                }

                table.m_SlotStorage.splice(
                    table.m_SlotStorage.end(),
                    m_DetachedSlots);
                table.m_Directory.swap(m_CandidateDirectory);
                table.m_FreeHead = m_CandidateFreeHead;
                table.m_LiveCount = m_CandidateLiveCount;
                if (m_PreparedInsertionCount != 0)
                {
                    ++table.m_MutationRevision;
                }
                m_Phase = BatchPhase::Published;
                return true;
            }

            void Abort() noexcept
            {
                DestroyDetachedOwnership();
                m_Table = nullptr;
                m_Phase = BatchPhase::Aborted;
            }

        private:
            enum class BatchPhase : std::uint8_t
            {
                Empty,
                Prepared,
                Published,
                Aborted,
            };

            struct PreparedObjectView final
            {
                Handle<TTag> m_Handle;
                TObject* m_Object = nullptr;
            };

            explicit DetachedInsertionBatch(HandleTable& table)
                : m_Table(&table)
                , m_CapturedMutationRevision(table.m_MutationRevision)
                , m_CandidateDirectory(table.m_Directory)
                , m_CandidateFreeHead(table.m_FreeHead)
                , m_CandidateLiveCount(table.m_LiveCount)
                , m_Phase(BatchPhase::Prepared)
            {
            }

            void DestroyDetachedOwnership() noexcept
            {
                const auto destroy = [this]() noexcept
                {
                    m_PreparedReuses.clear();
                    m_DetachedSlots.clear();
                    m_PreparedObjects.clear();
                    m_CandidateDirectory.clear();
                };
                if (m_Table != nullptr
                    && m_Table->m_PayloadMutationPhase == PayloadMutationPhase::Idle
                    && (!m_PreparedReuses.empty() || !m_DetachedSlots.empty()))
                {
                    PayloadMutationGuard payloadMutationGuard(
                        m_Table->m_PayloadMutationPhase,
                        PayloadMutationPhase::Destroying);
                    destroy();
                    return;
                }
                destroy();
            }

            void MoveFrom(DetachedInsertionBatch&& other) noexcept
            {
                m_Table = std::exchange(other.m_Table, nullptr);
                m_CapturedMutationRevision = other.m_CapturedMutationRevision;
                m_CandidateDirectory = std::move(other.m_CandidateDirectory);
                m_DetachedSlots = std::move(other.m_DetachedSlots);
                m_PreparedReuses = std::move(other.m_PreparedReuses);
                m_PreparedObjects = std::move(other.m_PreparedObjects);
                m_CandidateFreeHead = other.m_CandidateFreeHead;
                m_CandidateLiveCount = other.m_CandidateLiveCount;
                m_PreparedInsertionCount = other.m_PreparedInsertionCount;
                m_Phase = other.m_Phase;
                other.m_Phase = BatchPhase::Empty;
                other.m_CandidateFreeHead = InvalidFreeIndex;
                other.m_CandidateLiveCount = 0;
                other.m_PreparedInsertionCount = 0;
            }

            HandleTable* m_Table = nullptr;
            std::uint64_t m_CapturedMutationRevision = 0;
            std::vector<Slot*> m_CandidateDirectory;
            std::list<Slot> m_DetachedSlots;
            std::list<PreparedReuse> m_PreparedReuses;
            std::vector<PreparedObjectView> m_PreparedObjects;
            std::uint32_t m_CandidateFreeHead = InvalidFreeIndex;
            std::size_t m_CandidateLiveCount = 0;
            std::size_t m_PreparedInsertionCount = 0;
            BatchPhase m_Phase = BatchPhase::Empty;

            friend class HandleTable;
        };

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
                Slot& slot = *m_Directory[index];
                slot.m_Object.emplace(std::forward<TArgs>(args)...);
                m_FreeHead = slot.m_NextFree;
                slot.m_NextFree = InvalidFreeIndex;
                ++m_LiveCount;
                ++m_MutationRevision;
                return Handle<TTag>(index, static_cast<std::uint32_t>(slot.m_Generation));
            }
            if (m_Directory.size() >= static_cast<std::size_t>(InvalidFreeIndex))
            {
                return {};
            }

            m_Directory.reserve(m_Directory.size() + 1);
            Slot& slot = m_SlotStorage.emplace_back();
            try
            {
                slot.m_Object.emplace(std::forward<TArgs>(args)...);
            }
            catch (...)
            {
                m_SlotStorage.pop_back();
                throw;
            }
            const std::uint32_t index = static_cast<std::uint32_t>(m_Directory.size());
            m_Directory.push_back(&slot);
            ++m_LiveCount;
            ++m_MutationRevision;
            return Handle<TTag>(index, static_cast<std::uint32_t>(slot.m_Generation));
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
            const bool bReusable = AdvanceGeneration(*slot);
            --m_LiveCount;
            slot->m_Object.reset();
            if (bReusable)
            {
                slot->m_NextFree = m_FreeHead;
                m_FreeHead = handle.m_Index;
            }
            ++m_MutationRevision;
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
            ++m_MutationRevision;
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
            ++m_MutationRevision;
        }

        [[nodiscard]] DetachedInsertionBatch PrepareDetachedInsertionBatch()
            requires std::is_nothrow_move_constructible_v<TObject>
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle)
            {
                return {};
            }
            return DetachedInsertionBatch(*this);
        }

        [[nodiscard]] std::size_t GetLiveCount() const noexcept { return m_LiveCount; }

    private:
        void DestroyAllInternal() noexcept
        {
            m_FreeHead = InvalidFreeIndex;
            for (Slot* slot : m_Directory)
            {
                slot->m_NextFree = InvalidFreeIndex;
                if (slot->m_Object.has_value())
                {
                    (void)AdvanceGeneration(*slot);
                }
            }
            m_LiveCount = 0;

            for (Slot* slot : m_Directory)
            {
                slot->m_Object.reset();
            }
        }

        void RebuildFreeList() noexcept
        {
            m_FreeHead = InvalidFreeIndex;
            for (std::size_t index = m_Directory.size(); index > 0; --index)
            {
                const std::uint32_t slotIndex = static_cast<std::uint32_t>(index - 1);
                Slot& slot = *m_Directory[slotIndex];
                slot.m_NextFree = InvalidFreeIndex;
                if (slot.m_Generation == 0)
                {
                    continue;
                }
                slot.m_NextFree = m_FreeHead;
                m_FreeHead = slotIndex;
            }
        }

        [[nodiscard]] static bool AdvanceGeneration(Slot& slot) noexcept
        {
            if (slot.m_Generation == std::numeric_limits<TGeneration>::max())
            {
                slot.m_Generation = 0;
                return false;
            }
            ++slot.m_Generation;
            return true;
        }

        [[nodiscard]] Slot* ResolveSlot(Handle<TTag> handle) noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle || !handle.IsValid()
                || handle.m_Index >= m_Directory.size())
            {
                return nullptr;
            }

            Slot& slot = *m_Directory[handle.m_Index];
            if (static_cast<std::uint32_t>(slot.m_Generation) != handle.m_Generation
                || !slot.m_Object.has_value())
            {
                return nullptr;
            }

            return &slot;
        }

        [[nodiscard]] const Slot* ResolveSlot(Handle<TTag> handle) const noexcept
        {
            if (m_PayloadMutationPhase != PayloadMutationPhase::Idle || !handle.IsValid()
                || handle.m_Index >= m_Directory.size())
            {
                return nullptr;
            }

            const Slot& slot = *m_Directory[handle.m_Index];
            if (static_cast<std::uint32_t>(slot.m_Generation) != handle.m_Generation
                || !slot.m_Object.has_value())
            {
                return nullptr;
            }

            return &slot;
        }

        std::list<Slot> m_SlotStorage;
        std::vector<Slot*> m_Directory;
        std::uint32_t m_FreeHead = InvalidFreeIndex;
        std::size_t m_LiveCount = 0;
        std::uint64_t m_MutationRevision = 0;
        PayloadMutationPhase m_PayloadMutationPhase = PayloadMutationPhase::Idle;
    };
}
