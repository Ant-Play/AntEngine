#include "PreparedSceneObjectReferenceAccess.h"

#include "Memory/Memory.h"
#include "TestSupport/PreparedSceneObjectReferenceAccessTestAccess.h"

#include <atomic>
#include <utility>

namespace Ant::Reflection
{
    namespace
    {
        std::atomic<bool> g_bFailStateAllocationForTesting{false};
    }

    class PreparedSceneObjectReferenceAccess::State final
    {
    public:
        State(
            void* owner,
            const FrozenPropertyIdentity& property,
            Ant::Scene::SceneObjectId expectedTarget,
            std::uint64_t authorizationIdentity,
            std::uint64_t contextStamp,
            ValidateFn validateExpected,
            ApplyFn applyNull,
            ApplyFn restoreExpected)
            : m_Owner(owner)
            , m_Property(property)
            , m_ExpectedTarget(expectedTarget)
            , m_AuthorizationIdentity(authorizationIdentity)
            , m_ContextStamp(contextStamp)
            , m_ValidateExpected(validateExpected)
            , m_ApplyNull(applyNull)
            , m_RestoreExpected(restoreExpected)
        {
        }

        void* m_Owner = nullptr;
        FrozenPropertyIdentity m_Property;
        Ant::Scene::SceneObjectId m_ExpectedTarget;
        std::uint64_t m_AuthorizationIdentity = 0;
        std::uint64_t m_ContextStamp = 0;
        ValidateFn m_ValidateExpected = nullptr;
        ApplyFn m_ApplyNull = nullptr;
        ApplyFn m_RestoreExpected = nullptr;
    };

    PreparedSceneObjectReferenceAccess::PreparedSceneObjectReferenceAccess(
        PreparedSceneObjectReferenceAccess&&) noexcept = default;
    PreparedSceneObjectReferenceAccess&
    PreparedSceneObjectReferenceAccess::operator=(
        PreparedSceneObjectReferenceAccess&&) noexcept = default;
    PreparedSceneObjectReferenceAccess::~PreparedSceneObjectReferenceAccess()
        noexcept = default;

    PreparedSceneObjectReferenceAccess::PreparedSceneObjectReferenceAccess(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedSceneObjectReferenceAccess
    PreparedSceneObjectReferenceAccess::Create(
        void* owner,
        const FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp,
        ValidateFn validateExpected,
        ApplyFn applyNull,
        ApplyFn restoreExpected)
    {
        if (g_bFailStateAllocationForTesting.exchange(
                false,
                std::memory_order_acq_rel))
        {
            Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        }
        return PreparedSceneObjectReferenceAccess(Ant::MakeUnique<State>(
            owner,
            property,
            expectedTarget,
            authorizationIdentity,
            contextStamp,
            validateExpected,
            applyNull,
            restoreExpected));
    }

    bool PreparedSceneObjectReferenceAccessTestAccess::
    FailNextStateAllocationForTesting() noexcept
    {
        bool expected = false;
        return g_bFailStateAllocationForTesting.compare_exchange_strong(
            expected,
            true,
            std::memory_order_acq_rel,
            std::memory_order_acquire);
    }

    bool PreparedSceneObjectReferenceAccessTestAccess::
    ClearStateAllocationFailureForTesting() noexcept
    {
        return g_bFailStateAllocationForTesting.exchange(
            false,
            std::memory_order_acq_rel);
    }

    bool PreparedSceneObjectReferenceAccess::ValidateExpected() const noexcept
    {
        return m_State != nullptr && m_State->m_Owner != nullptr
            && m_State->m_ValidateExpected != nullptr
            && m_State->m_ValidateExpected(
                m_State->m_Owner,
                m_State->m_ExpectedTarget,
                m_State->m_Property,
                m_State->m_AuthorizationIdentity,
                m_State->m_ContextStamp);
    }

    void PreparedSceneObjectReferenceAccess::ApplyNull() noexcept
    {
        if (m_State != nullptr && m_State->m_Owner != nullptr
            && m_State->m_ApplyNull != nullptr)
        {
            m_State->m_ApplyNull(
                m_State->m_Owner,
                m_State->m_ExpectedTarget,
                m_State->m_Property,
                m_State->m_AuthorizationIdentity,
                m_State->m_ContextStamp);
        }
    }

    void PreparedSceneObjectReferenceAccess::RestoreExpected() noexcept
    {
        if (m_State != nullptr && m_State->m_Owner != nullptr
            && m_State->m_RestoreExpected != nullptr)
        {
            m_State->m_RestoreExpected(
                m_State->m_Owner,
                m_State->m_ExpectedTarget,
                m_State->m_Property,
                m_State->m_AuthorizationIdentity,
                m_State->m_ContextStamp);
        }
    }
}
