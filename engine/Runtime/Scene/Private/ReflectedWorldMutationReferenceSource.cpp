#include "SceneReflection.h"

#include "PreparedSceneObjectReferenceAccessBridge.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"

#include "Memory/Memory.h"

#include <algorithm>
#include <atomic>
#include <new>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        std::atomic<bool> g_bFailContextNodeAllocationForTesting{false};
        thread_local WorldMutationBatchTestAccess::
            ReflectedCaptureReturnCallback
                g_ReflectedCaptureReturnCallbackForTesting = nullptr;
        thread_local void* g_ReflectedCaptureReturnContextForTesting =
            nullptr;
    }

    class ReflectedWorldMutationReferenceContextOwner::State final
    {
    public:
        class Context final
        {
        public:
            explicit Context(
                Ant::Reflection::PreparedSceneObjectReferenceAccess access)
                : m_Access(std::move(access))
            {
            }

            static bool ValidateExpected(
                void* context,
                SceneObjectId ownerId,
                SceneObjectId expectedTarget) noexcept
            {
                if (!PreparedSceneObjectReferenceAccessBridge::
                        ClaimContextAuthorization(
                            context,
                            ownerId,
                            expectedTarget,
                            PreparedSceneObjectReferenceOperation::
                                ValidateExpected))
                {
                    return false;
                }
                return static_cast<Context*>(context)
                    ->m_Access.ValidateExpected();
            }

            static void ApplyNull(void* context) noexcept
            {
                if (!PreparedSceneObjectReferenceAccessBridge::
                        ClaimCurrentContextAuthorization(
                            context,
                            PreparedSceneObjectReferenceOperation::ApplyNull))
                {
                    return;
                }
                static_cast<Context*>(context)->m_Access.ApplyNull();
            }

            static void RestoreExpected(void* context) noexcept
            {
                if (!PreparedSceneObjectReferenceAccessBridge::
                        ClaimCurrentContextAuthorization(
                            context,
                            PreparedSceneObjectReferenceOperation::
                                RestoreExpected))
                {
                    return;
                }
                static_cast<Context*>(context)->m_Access.RestoreExpected();
            }

        private:
            Ant::Reflection::PreparedSceneObjectReferenceAccess m_Access;
        };

        class ContextNode final
        {
        public:
            explicit ContextNode(
                Ant::Reflection::PreparedSceneObjectReferenceAccess access)
                : m_Context(std::move(access))
            {
            }

            Context m_Context;
            Ant::UniquePtr<ContextNode> m_Next;
        };

        ~State() noexcept
        {
            DestroyChain(std::move(m_First));
            m_Last = nullptr;
            m_Count = 0;
        }

        void Append(Ant::UniquePtr<ContextNode> node) noexcept
        {
            ContextNode* const address = node.Get();
            if (m_Last != nullptr)
            {
                m_Last->m_Next = std::move(node);
            }
            else
            {
                m_First = std::move(node);
            }
            m_Last = address;
            ++m_Count;
        }

        void Resize(std::size_t count) noexcept
        {
            if (count >= m_Count)
            {
                return;
            }
            if (count == 0)
            {
                DestroyChain(std::move(m_First));
                m_Last = nullptr;
                m_Count = 0;
                return;
            }
            ContextNode* last = m_First.Get();
            for (std::size_t index = 1; index < count; ++index)
            {
                last = last->m_Next.Get();
            }
            DestroyChain(std::move(last->m_Next));
            m_Last = last;
            m_Count = count;
        }

    private:
        static void DestroyChain(
            Ant::UniquePtr<ContextNode> node) noexcept
        {
            while (node != nullptr)
            {
                Ant::UniquePtr<ContextNode> next =
                    std::move(node->m_Next);
                node.Reset();
                node = std::move(next);
            }
        }

    public:

        Ant::UniquePtr<ContextNode> m_First;
        ContextNode* m_Last = nullptr;
        std::size_t m_Count = 0;
    };

    std::size_t WorldMutationBatchTestAccess::GetReflectedContextCount(
        const ReflectedWorldMutationReferenceContextOwner& owner) noexcept
    {
        return owner.m_State != nullptr
            ? owner.m_State->m_Count
            : 0;
    }

    bool WorldMutationBatchTestAccess::
    FailNextReflectedContextNodeAllocationForTest() noexcept
    {
        bool expected = false;
        return g_bFailContextNodeAllocationForTesting.compare_exchange_strong(
            expected,
            true,
            std::memory_order_acq_rel,
            std::memory_order_acquire);
    }

    bool WorldMutationBatchTestAccess::
    ClearReflectedContextNodeAllocationFailureForTest() noexcept
    {
        return g_bFailContextNodeAllocationForTesting.exchange(
            false,
            std::memory_order_acq_rel);
    }

    bool WorldMutationBatchTestAccess::
    TryArmReflectedCaptureReturnCallbackForTest(
        ReflectedCaptureReturnCallback callback,
        void* context) noexcept
    {
        if (callback == nullptr
            || g_ReflectedCaptureReturnCallbackForTesting != nullptr)
        {
            return false;
        }
        g_ReflectedCaptureReturnContextForTesting = context;
        g_ReflectedCaptureReturnCallbackForTesting = callback;
        return true;
    }

    bool WorldMutationBatchTestAccess::
    ClearReflectedCaptureReturnCallbackForTest() noexcept
    {
        const bool bWasArmed =
            g_ReflectedCaptureReturnCallbackForTesting != nullptr;
        g_ReflectedCaptureReturnCallbackForTesting = nullptr;
        g_ReflectedCaptureReturnContextForTesting = nullptr;
        return bWasArmed;
    }

    ReflectedWorldMutationReferenceContextOwner::
    ReflectedWorldMutationReferenceContextOwner()
        : m_State(Ant::MakeUnique<State>())
    {
    }

    ReflectedWorldMutationReferenceContextOwner::
    ReflectedWorldMutationReferenceContextOwner(
        ReflectedWorldMutationReferenceContextOwner&&) noexcept = default;

    ReflectedWorldMutationReferenceContextOwner&
    ReflectedWorldMutationReferenceContextOwner::operator=(
        ReflectedWorldMutationReferenceContextOwner&&) noexcept = default;

    ReflectedWorldMutationReferenceContextOwner::
    ~ReflectedWorldMutationReferenceContextOwner() noexcept = default;

    ReflectedWorldMutationReferenceSource::
    ReflectedWorldMutationReferenceSource(
        ReflectedWorldMutationReferenceContextOwner& contexts) noexcept
        : m_Contexts(contexts.m_State.Get())
    {
    }

    Ant::Result<std::vector<WorldMutationReferenceFact>, WorldMutationError>
    ReflectedWorldMutationReferenceSource::Capture(
        const WorldMutationProjectedReferenceView& view) const
    {
        using Context =
            ReflectedWorldMutationReferenceContextOwner::State::Context;
        using ContextNode =
            ReflectedWorldMutationReferenceContextOwner::State::ContextNode;
        using Result = Ant::Result<
            std::vector<WorldMutationReferenceFact>,
            WorldMutationError>;
        if (m_Contexts == nullptr)
        {
            return Result::Failure(WorldMutationError::ReferenceCaptureFailed);
        }

        const std::size_t contextCheckpoint = m_Contexts->m_Count;
        const std::size_t bindingCheckpoint =
            view.GetReflectedBindingCheckpoint();
        const auto rollback = [&]() noexcept
        {
            m_Contexts->Resize(contextCheckpoint);
            view.RollbackReflectedBindings(bindingCheckpoint);
        };

        try
        {
            std::vector<WorldMutationReferenceFact> facts(std::size_t{0});
            const Ant::Reflection::TypeRegistry* const registry =
                view.GetCapturedTypeRegistry();
            if (registry == nullptr || !registry->IsFrozen())
            {
                rollback();
                return Result::Failure(
                    WorldMutationError::ReferenceCaptureFailed);
            }

            const auto captureOwner = [&] (
                SceneObjectId ownerId,
                const Ant::Reflection::TypeInfo* actualType) -> bool
            {
                void* const exactOwner = view.ResolveMutableOwner(ownerId);
                if (actualType == nullptr || exactOwner == nullptr)
                {
                    return false;
                }

                std::vector<const Ant::Reflection::TypeInfo*> typeChain(
                    std::size_t{0});
                const Ant::Reflection::TypeInfo* current = actualType;
                std::size_t remaining = registry->GetTypes().size() + 1;
                while (current != nullptr && remaining != 0)
                {
                    typeChain.push_back(current);
                    if (!current->GetBaseType().has_value())
                    {
                        current = nullptr;
                        break;
                    }
                    current = registry->FindType(*current->GetBaseType());
                    --remaining;
                }
                if (current != nullptr)
                {
                    return false;
                }
                std::reverse(typeChain.begin(), typeChain.end());

                for (const Ant::Reflection::TypeInfo* declaringType :
                    typeChain)
                {
                    for (const Ant::Reflection::PropertyInfo& property :
                        declaringType->GetProperties())
                    {
                        if (property.GetValueType()
                            != Ant::Reflection::PropertyValueType::
                                SceneObjectReference)
                        {
                            continue;
                        }
                        const auto& metadata =
                            property.GetSceneObjectReferenceMetadata();
                        if (!metadata.has_value()
                            || !property.HasPreparedSceneObjectReferenceAccess())
                        {
                            return false;
                        }
                        const Ant::Reflection::PropertyAccessResult currentValue =
                            property.GetValue(exactOwner);
                        if (!currentValue.m_bSuccess
                            || currentValue.m_Value.GetType()
                                != Ant::Reflection::PropertyValueType::
                                    SceneObjectReference)
                        {
                            return false;
                        }
                        const SceneObjectId expectedTarget =
                            currentValue.m_Value.AsSceneObjectReference().m_Id;
                        const auto identity =
                            registry->ResolveFrozenPropertyIdentity(
                                declaringType->GetName(),
                                property.GetName());
                        if (!identity.has_value())
                        {
                            return false;
                        }
                        Ant::Reflection::TypeId expectedType;
                        if (!metadata->GetExpectedReflectedTypeName().empty())
                        {
                            const Ant::Reflection::TypeInfo* const targetType =
                                registry->FindType(
                                    metadata
                                        ->GetExpectedReflectedTypeName());
                            if (targetType == nullptr)
                            {
                                return false;
                            }
                            expectedType = targetType->GetId();
                        }

                        std::uint64_t contextStamp = 0;
                        auto prepared = view.PrepareReflectedReferenceAccess(
                            ownerId,
                            exactOwner,
                            property,
                            *identity,
                            expectedTarget,
                            contextStamp);
                        if (!prepared.HasValue())
                        {
                            return false;
                        }
                        if (g_bFailContextNodeAllocationForTesting.exchange(
                                false,
                                std::memory_order_acq_rel))
                        {
                            Ant::Memory::
                                InjectTrackerMetadataAllocationFailureForTesting();
                        }
                        auto context = Ant::MakeUnique<ContextNode>(
                            std::move(prepared.GetValue()));
                        Context* const contextAddress = &context->m_Context;
                        if (!view.RegisterReflectedBinding(
                                contextAddress,
                                contextStamp,
                                ownerId,
                                exactOwner,
                                *identity,
                                expectedTarget))
                        {
                            return false;
                        }
                        m_Contexts->Append(std::move(context));

                        WorldMutationReferenceFact& fact =
                            facts.emplace_back();
                        fact.m_OwnerId = ownerId;
                        fact.m_DeclaringTypeName = declaringType->GetName();
                        fact.m_PropertyPath = property.GetName();
                        fact.m_TargetId = expectedTarget;
                        fact.m_ExpectedTargetKind =
                            metadata->GetKind()
                                == Ant::Reflection::SceneObjectReferenceKind::
                                    Actor
                            ? SceneObjectKind::Actor
                            : SceneObjectKind::Component;
                        fact.m_ExpectedTargetType = expectedType;
                        fact.m_Policy = metadata->IsRequired()
                            ? WorldMutationReferencePolicy::Required
                            : WorldMutationReferencePolicy::Optional;
                        fact.m_Access.m_Context = contextAddress;
                        fact.m_Access.m_ValidateExpected =
                            &Context::ValidateExpected;
                        if (fact.m_Policy
                                == WorldMutationReferencePolicy::Optional
                            && expectedTarget.IsValid()
                            && property
                                .HasPreparedSceneObjectReferencePatch())
                        {
                            fact.m_Access.m_ApplyNull =
                                &Context::ApplyNull;
                            fact.m_Access.m_RestoreExpected =
                                &Context::RestoreExpected;
                        }
                    }
                }
                return true;
            };

            for (const SceneObjectId actorId : view.GetProjectedActorOrder())
            {
                if (!captureOwner(actorId, view.ResolveActorType(actorId)))
                {
                    rollback();
                    return Result::Failure(
                        WorldMutationError::ReferenceCaptureFailed);
                }
            }
            for (const SceneObjectId componentId :
                view.GetProjectedComponentOrder())
            {
                if (!captureOwner(
                        componentId,
                        view.ResolveComponentType(componentId)))
                {
                    rollback();
                    return Result::Failure(
                        WorldMutationError::ReferenceCaptureFailed);
                }
            }
            if (g_ReflectedCaptureReturnCallbackForTesting != nullptr)
            {
                const auto callback =
                    g_ReflectedCaptureReturnCallbackForTesting;
                void* const context =
                    g_ReflectedCaptureReturnContextForTesting;
                g_ReflectedCaptureReturnCallbackForTesting = nullptr;
                g_ReflectedCaptureReturnContextForTesting = nullptr;
                callback(context);
            }
            return Result::SuccessInPlace(facts);
        }
        catch (const std::bad_alloc&)
        {
            rollback();
            return Result::Failure(WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            rollback();
            return Result::Failure(WorldMutationError::ReferenceCaptureFailed);
        }
    }
}
