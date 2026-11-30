#include "PreparedPropertyWrite.h"

#include "Memory/MemoryTracker.h"
#include "TestSupport/PreparedPropertyWriteTestAccess.h"

#include <atomic>
#include <utility>

namespace Ant::Reflection
{
    namespace
    {
        std::atomic<bool> g_bFailStateAllocationForTesting{false};
    }

    class PreparedPropertyWrite::State final
    {
    public:
        State(
            void* target,
            const FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation,
            void* preparedValue,
            ApplyFn apply,
            DestroyFn destroy)
            : m_Target(target)
            , m_Property(property)
            , m_AuthorizationIdentity(authorizationIdentity)
            , m_CandidateAssociation(candidateAssociation)
            , m_PreparedValue(preparedValue)
            , m_Apply(apply)
            , m_Destroy(destroy)
        {
        }

        ~State() noexcept
        {
            if (m_Destroy != nullptr && m_PreparedValue != nullptr)
            {
                m_Destroy(m_PreparedValue);
            }
        }

        void* m_Target = nullptr;
        FrozenPropertyIdentity m_Property;
        std::uint64_t m_AuthorizationIdentity = 0;
        std::uint64_t m_CandidateAssociation = 0;
        void* m_PreparedValue = nullptr;
        ApplyFn m_Apply = nullptr;
        DestroyFn m_Destroy = nullptr;
    };

    PreparedPropertyWrite::PreparedPropertyWrite(
        PreparedPropertyWrite&& other) noexcept
        : m_State(std::move(other.m_State))
        , m_bNoOp(other.m_bNoOp)
    {
        other.m_bNoOp = false;
    }

    PreparedPropertyWrite::PreparedPropertyWrite(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedPropertyWrite& PreparedPropertyWrite::operator=(
        PreparedPropertyWrite&& other) noexcept
    {
        if (this != &other)
        {
            m_State = std::move(other.m_State);
            m_bNoOp = other.m_bNoOp;
            other.m_bNoOp = false;
        }
        return *this;
    }

    PreparedPropertyWrite::~PreparedPropertyWrite() noexcept = default;

    bool PreparedPropertyWrite::IsNoOp() const noexcept
    {
        return m_bNoOp;
    }

    bool PreparedPropertyWrite::Apply() && noexcept
    {
        Ant::UniquePtr<State> state = std::move(m_State);
        m_bNoOp = false;
        if (state == nullptr || state->m_Target == nullptr
            || state->m_PreparedValue == nullptr || state->m_Apply == nullptr)
        {
            return false;
        }
        return state->m_Apply(
            state->m_Target,
            state->m_PreparedValue,
            state->m_Property,
            state->m_AuthorizationIdentity,
            state->m_CandidateAssociation);
    }

    PreparedPropertyWrite PreparedPropertyWrite::NoOp() noexcept
    {
        PreparedPropertyWrite prepared;
        prepared.m_bNoOp = true;
        return prepared;
    }

    PreparedPropertyWrite PreparedPropertyWrite::Create(
        void* target,
        const FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation,
        void* preparedValue,
        ApplyFn apply,
        DestroyFn destroy)
    {
        if (g_bFailStateAllocationForTesting.exchange(
                false,
                std::memory_order_relaxed))
        {
            Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        }
        return PreparedPropertyWrite(Ant::MakeUnique<State>(
            target,
            property,
            authorizationIdentity,
            candidateAssociation,
            preparedValue,
            apply,
            destroy));
    }

    bool PreparedPropertyWriteTestAccess::
    FailNextStateAllocationForTesting() noexcept
    {
        bool expected = false;
        return g_bFailStateAllocationForTesting.compare_exchange_strong(
            expected,
            true,
            std::memory_order_relaxed,
            std::memory_order_relaxed);
    }

    bool PreparedPropertyWriteTestAccess::
    ClearStateAllocationFailureForTesting() noexcept
    {
        return g_bFailStateAllocationForTesting.exchange(
            false,
            std::memory_order_relaxed);
    }
}
