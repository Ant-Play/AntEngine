#include "Actor.h"

#include "Misc/Guid.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "SceneComponent.h"
#include "SceneLifecycle.h"
#include "SceneObjectRegistry.h"
#include "World.h"

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        SceneObjectId CreateAuthoredId()
        {
            return SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
        }

        void AddActorLifecycleWarning(
            SceneLifecycleDiagnostics* diagnostics,
            SceneLifecycleStage stage,
            const Actor& actor) noexcept
        {
            if (diagnostics == nullptr)
            {
                return;
            }

            diagnostics->Add(SceneLifecycleWarning{
                .m_Stage = stage,
                .m_ActorHandle = actor.GetHandle(),
                .m_ComponentHandle = {},
            });
        }

        class ScopedCounter final
        {
        public:
            explicit ScopedCounter(std::size_t& counter) noexcept
                : m_Counter(counter)
            {
                ++m_Counter;
            }

            ~ScopedCounter() noexcept
            {
                --m_Counter;
            }

        private:
            std::size_t& m_Counter;
        };

        class ScopedBool final
        {
        public:
            ScopedBool(bool& value, bool scopedValue) noexcept
                : m_Value(value)
                , m_Previous(value)
            {
                m_Value = scopedValue;
            }

            ~ScopedBool() noexcept
            {
                m_Value = m_Previous;
            }

        private:
            bool& m_Value;
            bool m_Previous = false;
        };
    }

    Actor::PublicOperationScope::PublicOperationScope(World* world) noexcept
        : m_World(world)
    {
        if (m_World != nullptr)
        {
            ++m_World->m_PublicOperationDepth;
        }
    }

    Actor::PublicOperationScope::~PublicOperationScope() noexcept
    {
        if (m_World != nullptr)
        {
            --m_World->m_PublicOperationDepth;
        }
    }

    Actor::Actor(std::string name)
        : m_Name(name)
        , m_DebugLabel(m_Name)
        , m_SceneObjectId(CreateAuthoredId())
        , m_ComponentSlots(std::size_t{0})
        , m_FreeComponentSlots(std::size_t{0})
        , m_ComponentAuthoredOrder(std::size_t{0})
    {
    }

    Actor::~Actor() noexcept
    {
        SceneLifecycleDiagnostics diagnostics;
        Shutdown(&diagnostics);
    }

    const std::string& Actor::GetName() const noexcept
    {
        return m_Name;
    }

    const std::string& Actor::GetDebugLabel() const noexcept
    {
        return m_DebugLabel;
    }

    void Actor::SetDebugLabel(std::string debugLabel)
    {
        (void)SetDebugLabelConcrete(debugLabel, false);
    }

    bool Actor::SetDebugLabelConcrete(
        std::string& debugLabel,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !PreparedAuthoredPropertyAccess::IsClaimedActor(*this)
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_DebugLabel == debugLabel)
        {
            return false;
        }
        m_DebugLabel.swap(debugLabel);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    World* Actor::GetWorld() noexcept
    {
        return m_World;
    }

    const World* Actor::GetWorld() const noexcept
    {
        return m_World;
    }

    ActorHandle Actor::GetHandle() const noexcept
    {
        return m_Handle;
    }

    const SceneObjectId& Actor::GetSceneObjectId() const noexcept
    {
        return m_SceneObjectId;
    }

    bool Actor::IsPendingKill() const noexcept
    {
        return m_bPendingKill;
    }

    SceneComponent* Actor::GetRootComponent() noexcept
    {
        return m_RootComponent;
    }

    const SceneComponent* Actor::GetRootComponent() const noexcept
    {
        return m_RootComponent;
    }

    void Actor::SetRootComponent(SceneComponent* rootComponent)
    {
        CheckCanMutateStructure();
        if (m_ComponentRemovalInProgressDepth != 0)
        {
            return;
        }
        if (rootComponent == nullptr)
        {
            bool bHasSceneComponent = false;
            ForEachComponent(
                [&](const ActorComponent& component)
                {
                    bHasSceneComponent = bHasSceneComponent
                        || dynamic_cast<const SceneComponent*>(&component) != nullptr;
                });
            ANT_CHECKF(
                !bHasSceneComponent,
                "Cannot clear the root while the actor owns SceneComponents");
            return;
        }

        ANT_CHECKF(rootComponent->GetOwner() == this, "Cannot set a root SceneComponent owned by another actor");
        if (m_RootComponent == rootComponent)
        {
            return;
        }

        rootComponent->DetachFromParent();
        m_RootComponent = rootComponent;
        AdvanceWorldMutationRevisionIfPublished();
    }

    Ant::Math::Transform Actor::GetActorTransform() const
    {
        if (m_RootComponent == nullptr)
        {
            return Ant::Math::Transform::Identity();
        }

        return m_RootComponent->GetWorldTransform();
    }

    void Actor::SetActorTransform(const Ant::Math::Transform& transform)
    {
        if (m_RootComponent != nullptr)
        {
            m_RootComponent->SetRelativeTransform(transform);
        }
    }

    Ant::Math::Vector3 Actor::GetActorLocation() const
    {
        return m_RootComponent != nullptr
            ? m_RootComponent->GetWorldLocation()
            : Ant::Math::Vector3::Zero();
    }

    void Actor::SetActorLocation(const Ant::Math::Vector3& location)
    {
        if (m_RootComponent != nullptr)
        {
            m_RootComponent->SetRelativeLocation(location);
        }
    }

    ActorComponent* Actor::AddComponent(Ant::UniquePtr<ActorComponent> component)
    {
        PublicOperationScope operationScope(m_World);
        return AddComponentInternal(std::move(component), {}, false, false);
    }

    ActorComponent* Actor::AddComponentWithId(
        Ant::UniquePtr<ActorComponent> component,
        SceneObjectId id)
    {
        PublicOperationScope operationScope(m_World);
        return AddComponentInternal(std::move(component), id, true, false);
    }

    ActorComponent* Actor::RestoreComponent(
        Ant::UniquePtr<ActorComponent> component,
        SceneObjectId id)
    {
        PublicOperationScope operationScope(m_World);
        if (m_World == nullptr
            || !m_World->m_SceneObjectRegistry.BeginRestore(
                id,
                SceneObjectKind::Component))
        {
            component.Reset();
            return nullptr;
        }
        try
        {
            ActorComponent* restored = AddComponentInternal(
                std::move(component),
                id,
                true,
                true);
            m_World->m_SceneObjectRegistry.CancelRestore(
                id,
                SceneObjectKind::Component);
            return restored;
        }
        catch (...)
        {
            m_World->m_SceneObjectRegistry.CancelRestore(
                id,
                SceneObjectKind::Component);
            throw;
        }
    }

    ActorComponent* Actor::AddComponentInternal(
        Ant::UniquePtr<ActorComponent> component,
        SceneObjectId explicitId,
        bool bHasExplicitId,
        bool bRestore)
    {
        CheckCanMutateStructure();
        if (!component)
        {
            return nullptr;
        }

        ANT_CHECKF(!m_bPendingKill, "Cannot add component to pending kill actor '{}'", m_Name);
        if ((bHasExplicitId && !explicitId.IsValid()) || (bRestore && m_World == nullptr))
        {
            return nullptr;
        }
        if (m_bRootRemovalWithoutReplacementInProgress
            && dynamic_cast<SceneComponent*>(component.get()) != nullptr)
        {
            return nullptr;
        }

        if (bHasExplicitId)
        {
            component->SetSceneObjectId(explicitId);
        }

        EnsureComponentRecycleCapacity(m_ComponentSlots.size() + 1);
        if (m_ComponentAuthoredOrder.capacity() < m_ComponentCount + 1)
        {
            m_ComponentAuthoredOrder.reserve(m_ComponentCount + 1);
        }

        const bool bReusedComponentSlot = !m_FreeComponentSlots.empty();
        const std::uint32_t previousNextFreshGeneration =
            m_NextFreshComponentGeneration;
        std::uint32_t slotIndex = 0;
        if (bReusedComponentSlot)
        {
            slotIndex = m_FreeComponentSlots.back();
            m_FreeComponentSlots.pop_back();
        }
        else
        {
            slotIndex = static_cast<std::uint32_t>(m_ComponentSlots.size());
            m_ComponentSlots.emplace_back();
            m_ComponentSlots.back().m_Generation = m_NextFreshComponentGeneration;
            AdvanceGeneration(m_NextFreshComponentGeneration);
        }

        ComponentSlot& slot = m_ComponentSlots[slotIndex];
        const ComponentHandle handle(slotIndex, slot.m_Generation);
        ActorComponent* const componentPtr = component.get();
        componentPtr->SetOwnerAndHandle(this, handle);
        slot.m_Component = std::move(component);

        const auto rollbackUnpublishedComponent = [&]() noexcept
        {
            componentPtr->ResetOwnerAndHandle();
            slot.m_Component.reset();
            if (bReusedComponentSlot)
            {
                slot.m_Generation = handle.m_Generation;
                m_FreeComponentSlots.push_back(slotIndex);
                return;
            }

            m_ComponentSlots.pop_back();
            m_NextFreshComponentGeneration = previousNextFreshGeneration;
        };

        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);

        bool bRegistryRegistered = false;
        bool bAuthoredOrderPublished = false;
        try
        {
            if (m_World != nullptr && m_Handle.IsValid())
            {
                bRegistryRegistered = m_World->m_SceneObjectRegistry.RegisterComponent(
                    componentPtr->GetSceneObjectId(),
                    m_Handle,
                    handle,
                    bRestore);
                if (!bRegistryRegistered)
                {
                    rollbackUnpublishedComponent();
                    return nullptr;
                }
            }

            m_ComponentAuthoredOrder.push_back(handle);
            bAuthoredOrderPublished = true;
            ++m_ComponentCount;

            if (m_RootComponent == nullptr)
            {
                m_RootComponent = dynamic_cast<SceneComponent*>(componentPtr);
            }

            if (ShouldDispatchLifecycleImmediately())
            {
                componentPtr->DispatchRegister();
                if (m_bHasBegunPlay)
                {
                    componentPtr->DispatchOwnerBeginPlay();
                }
            }

            if (bRestore
                && !m_World->m_SceneObjectRegistry.ConsumeReservation(
                    componentPtr->GetSceneObjectId(),
                    SceneObjectKind::Component))
            {
                throw std::logic_error(
                    "component restore reservation disappeared before publication");
            }
            AdvanceWorldMutationRevisionIfPublished();
            return componentPtr;
        }
        catch (...)
        {
            SceneLifecycleDiagnostics cleanupDiagnostics;
            componentPtr->DispatchUnregister(&cleanupDiagnostics);
            if (bAuthoredOrderPublished)
            {
                if (bRestore)
                {
                    (void)m_World->m_SceneObjectRegistry.ConsumeReservation(
                        componentPtr->GetSceneObjectId(),
                        SceneObjectKind::Component);
                }
                AdvanceWorldMutationRevisionIfPublished();
                throw;
            }
            if (bRegistryRegistered)
            {
                m_World->m_SceneObjectRegistry.UnregisterComponent(
                    componentPtr->GetSceneObjectId(),
                    m_Handle,
                    handle);
            }
            rollbackUnpublishedComponent();
            throw;
        }
    }

    bool Actor::RemoveComponent(
        ComponentHandle handle,
        SceneComponent* replacementRoot)
    {
        PublicOperationScope operationScope(m_World);
        if (m_ComponentRemovalBlockDepth != 0)
        {
            return false;
        }
        CheckCanMutateStructure();
        ActorComponent* component = ResolveComponent(handle);
        if (component == nullptr || m_bPendingKill)
        {
            return false;
        }

        SceneComponent* const sceneComponent = dynamic_cast<SceneComponent*>(component);
        if (sceneComponent == m_RootComponent)
        {
            bool bHasOtherSceneComponent = false;
            for (ComponentHandle authoredHandle : m_ComponentAuthoredOrder)
            {
                if (authoredHandle != handle
                    && dynamic_cast<SceneComponent*>(ResolveComponent(authoredHandle)) != nullptr)
                {
                    bHasOtherSceneComponent = true;
                    break;
                }
            }

            if (bHasOtherSceneComponent)
            {
                if (replacementRoot == nullptr
                    || replacementRoot == sceneComponent
                    || replacementRoot->GetOwner() != this
                    || ResolveComponent(replacementRoot->GetHandle()) != replacementRoot)
                {
                    return false;
                }
            }
            else if (replacementRoot != nullptr)
            {
                return false;
            }
        }
        else if (replacementRoot != nullptr)
        {
            return false;
        }

        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);
        ScopedCounter removalInProgress(m_ComponentRemovalInProgressDepth);
        ScopedBool rootRemovalWithoutReplacement(
            m_bRootRemovalWithoutReplacementInProgress,
            sceneComponent == m_RootComponent && replacementRoot == nullptr);

        std::exception_ptr lifecycleFailure;
        try
        {
            component->DispatchUnregister();
        }
        catch (...)
        {
            lifecycleFailure = std::current_exception();
        }

        if (m_World != nullptr && m_Handle.IsValid())
        {
            m_World->m_SceneObjectRegistry.UnregisterComponent(
                component->GetSceneObjectId(),
                m_Handle,
                handle);
        }

        if (sceneComponent == m_RootComponent)
        {
            if (replacementRoot != nullptr)
            {
                replacementRoot->DetachFromParent();
            }
            m_RootComponent = replacementRoot;
        }

        const auto authoredIt = std::find(
            m_ComponentAuthoredOrder.begin(),
            m_ComponentAuthoredOrder.end(),
            handle);
        if (authoredIt != m_ComponentAuthoredOrder.end())
        {
            m_ComponentAuthoredOrder.erase(authoredIt);
        }

        ComponentSlot& slot = m_ComponentSlots[handle.m_Index];
        Ant::UniquePtr<ActorComponent> retired = std::move(slot.m_Component);
        retired->ResetOwnerAndHandle();
        AdvanceGeneration(slot.m_Generation);
        m_FreeComponentSlots.push_back(handle.m_Index);
        --m_ComponentCount;
        retired.reset();

        AdvanceWorldMutationRevisionIfPublished();

        if (lifecycleFailure != nullptr)
        {
            std::rethrow_exception(lifecycleFailure);
        }
        return true;
    }

    ActorComponent* Actor::ResolveComponent(ComponentHandle handle) noexcept
    {
        if (m_World != nullptr && !m_World->CanMutateActorStructure())
        {
            return nullptr;
        }
        return ResolveComponentInternal(handle);
    }

    ActorComponent* Actor::ResolveComponentInternal(
        ComponentHandle handle) noexcept
    {
        if (!handle.IsValid() || handle.m_Index >= m_ComponentSlots.size())
        {
            return nullptr;
        }
        ComponentSlot& slot = m_ComponentSlots[handle.m_Index];
        return slot.m_Generation == handle.m_Generation
            ? slot.m_Component.get()
            : nullptr;
    }

    const ActorComponent* Actor::ResolveComponent(ComponentHandle handle) const noexcept
    {
        return ResolveComponentInternal(handle);
    }

    const ActorComponent* Actor::ResolveComponentInternal(
        ComponentHandle handle) const noexcept
    {
        if (!handle.IsValid() || handle.m_Index >= m_ComponentSlots.size())
        {
            return nullptr;
        }
        const ComponentSlot& slot = m_ComponentSlots[handle.m_Index];
        return slot.m_Generation == handle.m_Generation
            ? slot.m_Component.get()
            : nullptr;
    }

    std::size_t Actor::GetComponentCount() const noexcept
    {
        return m_ComponentCount;
    }

    void Actor::SetSceneObjectId(SceneObjectId id) noexcept
    {
        m_SceneObjectId = id;
    }

    void Actor::SetWorldAndHandle(World* world, ActorHandle handle) noexcept
    {
        m_World = world;
        m_Handle = handle;
    }

    void Actor::ResetWorldAndHandle() noexcept
    {
        m_World = nullptr;
        m_Handle = {};
        m_bPendingKill = false;
    }

    void Actor::MarkPendingKill() noexcept
    {
        m_bPendingKill = true;
    }

    void Actor::NotifySerializedAuthoredPropertyChanged() noexcept
    {
        if (m_World != nullptr && m_bSceneObjectRegistered)
        {
            m_World->NotifySerializedAuthoredPropertyChanged(m_Handle);
        }
    }

    void Actor::AdvanceWorldMutationRevisionIfPublished() noexcept
    {
        if (m_World != nullptr && m_bSceneObjectRegistered)
        {
            m_World->AdvanceMutationRevision(m_Handle);
        }
    }

    void Actor::CheckCanMutateStructure() const
    {
        if (m_bMutationBatchStructuralSeal)
        {
            throw std::logic_error(
                "cannot mutate a sealed mutation batch Actor candidate");
        }
        if (m_World != nullptr && !m_World->CanMutateActorStructure())
        {
            throw std::logic_error(
                "cannot add components while the owning World is frozen or consumed");
        }
    }

    bool Actor::CanMutateAuthoredProperty() const noexcept
    {
        if (m_bMutationBatchStructuralSeal)
        {
            return false;
        }
        return m_World == nullptr || m_World->CanMutateAuthoredProperty();
    }

    bool Actor::CanInvokePublicVisitor() const noexcept
    {
        return m_World == nullptr || m_World->CanInvokePublicVisitor();
    }

    bool Actor::ShouldDispatchLifecycleImmediately() const noexcept
    {
        return m_World != nullptr
            && m_Handle.IsValid()
            && !m_World->IsLifecycleDeferred();
    }

    bool Actor::RegisterComponentIdentities()
    {
        if (m_World == nullptr || !m_Handle.IsValid())
        {
            return false;
        }

        std::size_t registeredCount = 0;
        for (ComponentHandle handle : m_ComponentAuthoredOrder)
        {
            ActorComponent* component = ResolveComponentInternal(handle);
            if (component == nullptr
                || !m_World->m_SceneObjectRegistry.RegisterComponent(
                    component->GetSceneObjectId(),
                    m_Handle,
                    handle,
                    false))
            {
                for (std::size_t index = 0; index < registeredCount; ++index)
                {
                    if (ActorComponent* registered = ResolveComponentInternal(
                            m_ComponentAuthoredOrder[index]))
                    {
                        m_World->m_SceneObjectRegistry.UnregisterComponent(
                            registered->GetSceneObjectId(),
                            m_Handle,
                            registered->GetHandle());
                    }
                }
                return false;
            }
            ++registeredCount;
        }
        return true;
    }

    void Actor::UnregisterComponentIdentities() noexcept
    {
        if (m_World == nullptr)
        {
            return;
        }
        for (ComponentHandle handle : m_ComponentAuthoredOrder)
        {
            if (ActorComponent* component = ResolveComponentInternal(handle))
            {
                m_World->m_SceneObjectRegistry.UnregisterComponent(
                    component->GetSceneObjectId(),
                    m_Handle,
                    handle);
            }
        }
    }

    void Actor::RegisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);
        const std::size_t componentCount = m_ComponentAuthoredOrder.size();
        for (std::size_t index = 0; index < componentCount; ++index)
        {
            if (ActorComponent* component = ResolveComponentInternal(
                    m_ComponentAuthoredOrder[index]))
            {
                component->DispatchRegister(diagnostics);
            }
        }
    }

    void Actor::UnregisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);
        const std::size_t componentCount = m_ComponentAuthoredOrder.size();
        for (std::size_t index = 0; index < componentCount; ++index)
        {
            if (ActorComponent* component = ResolveComponentInternal(
                    m_ComponentAuthoredOrder[index]))
            {
                component->DispatchUnregister(diagnostics);
            }
        }
    }

    void Actor::DispatchBeginPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (m_bPendingKill || m_bEndPlayPending)
        {
            return;
        }

        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);

        if (!m_bHasBegunPlay)
        {
            if (diagnostics == nullptr)
            {
                World::LifecycleCallbackScope lifecycleScope(m_World);
                OnBeginPlay();
                m_bHasBegunPlay = true;
            }
            else
            {
                try
                {
                    World::LifecycleCallbackScope lifecycleScope(m_World);
                    OnBeginPlay();
                    m_bHasBegunPlay = true;
                }
                catch (...)
                {
                    AddActorLifecycleWarning(
                        diagnostics,
                        SceneLifecycleStage::ActorBeginPlay,
                        *this);
                    return;
                }
            }
        }

        const std::size_t componentCount = m_ComponentAuthoredOrder.size();
        for (std::size_t index = 0; index < componentCount; ++index)
        {
            if (ActorComponent* component = ResolveComponentInternal(
                    m_ComponentAuthoredOrder[index]))
            {
                component->DispatchOwnerBeginPlay(diagnostics);
            }
        }
    }

    void Actor::DispatchTick(double deltaSeconds)
    {
        if (m_bPendingKill || !m_bHasBegunPlay)
        {
            return;
        }

        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);

        const std::size_t componentCount = m_ComponentAuthoredOrder.size();
        for (std::size_t index = 0; index < componentCount; ++index)
        {
            if (ActorComponent* component = ResolveComponentInternal(
                    m_ComponentAuthoredOrder[index]))
            {
                component->DispatchOwnerTick(deltaSeconds);
            }
        }
    }

    void Actor::DispatchEndPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (!m_bHasBegunPlay && !m_bEndPlayPending)
        {
            return;
        }

        ScopedCounter removalBlock(m_ComponentRemovalBlockDepth);

        if (!m_bEndPlayPending)
        {
            m_bHasBegunPlay = false;
            m_bEndPlayPending = true;
        }

        const std::size_t componentCount = m_ComponentAuthoredOrder.size();
        for (std::size_t index = 0; index < componentCount; ++index)
        {
            if (ActorComponent* component = ResolveComponentInternal(
                    m_ComponentAuthoredOrder[index]))
            {
                component->DispatchOwnerEndPlay(diagnostics);
            }
        }

        m_bEndPlayPending = false;
        if (diagnostics == nullptr)
        {
            World::LifecycleCallbackScope lifecycleScope(m_World);
            OnEndPlay();
        }
        else
        {
            try
            {
                World::LifecycleCallbackScope lifecycleScope(m_World);
                OnEndPlay();
            }
            catch (...)
            {
                AddActorLifecycleWarning(
                    diagnostics,
                    SceneLifecycleStage::ActorEndPlay,
                    *this);
            }
        }
    }

    void Actor::Shutdown(SceneLifecycleDiagnostics* diagnostics)
    {
        DispatchEndPlay(diagnostics);
        UnregisterComponents(diagnostics);
        UnregisterComponentIdentities();
        if (m_World != nullptr && m_bSceneObjectRegistered)
        {
            m_World->m_SceneObjectRegistry.UnregisterActor(
                m_SceneObjectId,
                m_Handle);
            m_bSceneObjectRegistered = false;
        }

        for (ComponentHandle handle : m_ComponentAuthoredOrder)
        {
            if (auto* sceneComponent = dynamic_cast<SceneComponent*>(
                    ResolveComponentInternal(handle)))
            {
                sceneComponent->DetachFromParentUnchecked();
            }
        }
        m_RootComponent = nullptr;
        for (ComponentHandle handle : m_ComponentAuthoredOrder)
        {
            if (ActorComponent* component = ResolveComponentInternal(handle))
            {
                component->ResetOwnerAndHandle();
            }
        }
        m_ComponentAuthoredOrder.clear();
        m_ComponentSlots.clear();
        m_FreeComponentSlots.clear();
        m_ComponentCount = 0;

        ResetWorldAndHandle();
    }

    void Actor::MutationBatchDispatchBeginPlay()
    {
        World::LifecycleCallbackScope lifecycleScope(m_World);
        OnBeginPlay();
        m_bHasBegunPlay = true;
        m_bEndPlayPending = false;
    }

    void Actor::MutationBatchDispatchEndPlay()
    {
        m_bHasBegunPlay = false;
        m_bEndPlayPending = true;
        World::LifecycleCallbackScope lifecycleScope(m_World);
        OnEndPlay();
        m_bEndPlayPending = false;
    }

    void Actor::MutationBatchInvokeLegacyInverse(SceneLifecycleStage action)
    {
        World::LifecycleCallbackScope lifecycleScope(m_World);
        if (action == SceneLifecycleStage::ActorBeginPlay)
        {
            OnEndPlay();
        }
        else if (action == SceneLifecycleStage::ActorEndPlay)
        {
            OnBeginPlay();
        }
    }

    void Actor::EnsureComponentRecycleCapacity(std::size_t requiredSlotCount)
    {
        if (m_FreeComponentSlots.capacity() < requiredSlotCount)
        {
            m_FreeComponentSlots.reserve(requiredSlotCount);
        }
    }

    void Actor::AdvanceGeneration(std::uint32_t& generation) noexcept
    {
        ++generation;
        if (generation == 0)
        {
            generation = 1;
        }
    }
}
