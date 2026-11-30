#pragma once

#include "ActorComponent.h"
#include "ActorHandle.h"
#include "Math/Transform.h"
#include "Misc/Assert.h"
#include "Templates/UniquePtr.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    class WorldMutationProjectedReferenceView;
    class SceneComponent;
    class SceneLifecycleDiagnostics;
    enum class SceneLifecycleStage;
    class PreparedWorldReplacementTestAccess;
    class PreparedAuthoredPropertyAccess;
    class WorldMutationBatch;
    class WorldMutationPublicationImage;
    class World;
    class DetachedSceneObjectValidator;
    class WorldAuthoringSnapshot;
    class WorldAuthoringSnapshotTestAccess;

    class Actor
    {
    public:
        explicit Actor(std::string name);
        virtual ~Actor() noexcept;

        Actor(const Actor&) = delete;
        Actor& operator=(const Actor&) = delete;
        Actor(Actor&&) = delete;
        Actor& operator=(Actor&&) = delete;

        const std::string& GetName() const noexcept;
        const std::string& GetDebugLabel() const noexcept;
        void SetDebugLabel(std::string debugLabel);

        World* GetWorld() noexcept;
        const World* GetWorld() const noexcept;
        ActorHandle GetHandle() const noexcept;
        const SceneObjectId& GetSceneObjectId() const noexcept;
        bool IsPendingKill() const noexcept;
        SceneComponent* GetRootComponent() noexcept;
        const SceneComponent* GetRootComponent() const noexcept;
        void SetRootComponent(SceneComponent* rootComponent);
        Ant::Math::Transform GetActorTransform() const;
        void SetActorTransform(const Ant::Math::Transform& transform);
        Ant::Math::Vector3 GetActorLocation() const;
        void SetActorLocation(const Ant::Math::Vector3& location);

        template <typename TComponent, typename... TArgs>
        TComponent& AddComponent(TArgs&&... args)
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");
            PublicOperationScope operationScope(m_World);
            CheckCanMutateStructure();
            ANT_CHECKF(!m_bPendingKill, "Cannot add component to pending kill actor '{}'", m_Name);
            auto component = Ant::MakeUnique<TComponent>(std::forward<TArgs>(args)...);
            ActorComponent* addedComponent = AddComponent(std::move(component));
            ANT_CHECKF(addedComponent != nullptr, "Failed to publish a new component on actor '{}'", m_Name);
            return *static_cast<TComponent*>(addedComponent);
        }

        ActorComponent* AddComponent(Ant::UniquePtr<ActorComponent> component);
        ActorComponent* AddComponentWithId(
            Ant::UniquePtr<ActorComponent> component,
            SceneObjectId id);
        ActorComponent* RestoreComponent(
            Ant::UniquePtr<ActorComponent> component,
            SceneObjectId id);
        bool RemoveComponent(
            ComponentHandle handle,
            SceneComponent* replacementRoot = nullptr);
        ActorComponent* ResolveComponent(ComponentHandle handle) noexcept;
        const ActorComponent* ResolveComponent(ComponentHandle handle) const noexcept;

        template <typename TComponent>
        TComponent* GetComponent() noexcept
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");

            for (ComponentHandle handle : m_ComponentAuthoredOrder)
            {
                if (TComponent* typedComponent = dynamic_cast<TComponent*>(ResolveComponent(handle)))
                {
                    return typedComponent;
                }
            }

            return nullptr;
        }

        template <typename TComponent>
        const TComponent* GetComponent() const noexcept
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");

            for (ComponentHandle handle : m_ComponentAuthoredOrder)
            {
                if (const TComponent* typedComponent = dynamic_cast<const TComponent*>(ResolveComponent(handle)))
                {
                    return typedComponent;
                }
            }

            return nullptr;
        }

        template <typename TVisitor>
        void ForEachComponent(TVisitor&& visitor) const
        {
            if (!CanInvokePublicVisitor())
            {
                return;
            }
            PublicOperationScope operationScope(m_World);
            for (ComponentHandle handle : m_ComponentAuthoredOrder)
            {
                if (const ActorComponent* component = ResolveComponent(handle))
                {
                    visitor(*component);
                }
            }
        }

        template <typename TVisitor>
        void ForEachComponent(TVisitor&& visitor)
        {
            if (!CanInvokePublicVisitor())
            {
                return;
            }
            PublicOperationScope operationScope(m_World);
            for (ComponentHandle handle : m_ComponentAuthoredOrder)
            {
                if (ActorComponent* component = ResolveComponent(handle))
                {
                    visitor(*component);
                }
            }
        }

        std::size_t GetComponentCount() const noexcept;

    protected:
        virtual void OnBeginPlay() {}
        virtual void OnEndPlay() {}
        [[nodiscard]] bool CanMutateAuthoredProperty() const noexcept;

    private:
        friend class Level;
        friend class DetachedSceneObjectValidator;
        friend class ActorComponent;
        friend class SceneComponent;
        friend class World;
        friend class PreparedWorldReplacementTestAccess;
        friend class PreparedAuthoredPropertyAccess;
        friend class WorldMutationBatch;
        friend class WorldMutationProjectedReferenceView;
        friend class WorldMutationBatchTestAccess;
        friend class WorldMutationPublicationImage;
        friend class WorldAuthoringSnapshot;
        friend class WorldAuthoringSnapshotTestAccess;

        struct ComponentSlot final
        {
            Ant::UniquePtr<ActorComponent> m_Component;
            std::uint32_t m_Generation = 1;
        };

        class PublicOperationScope final
        {
        public:
            explicit PublicOperationScope(World* world) noexcept;
            ~PublicOperationScope() noexcept;

            PublicOperationScope(const PublicOperationScope&) = delete;
            PublicOperationScope& operator=(
                const PublicOperationScope&) = delete;

        private:
            World* m_World = nullptr;
        };

        void SetSceneObjectId(SceneObjectId id) noexcept;
        void SetWorldAndHandle(World* world, ActorHandle handle) noexcept;
        void ResetWorldAndHandle() noexcept;
        void MarkPendingKill() noexcept;
        void NotifySerializedAuthoredPropertyChanged() noexcept;
        [[nodiscard]] bool SetDebugLabelConcrete(
            std::string& debugLabel,
            bool bPrepared) noexcept;
        void AdvanceWorldMutationRevisionIfPublished() noexcept;
        void CheckCanMutateStructure() const;
        [[nodiscard]] bool CanInvokePublicVisitor() const noexcept;
        [[nodiscard]] bool ShouldDispatchLifecycleImmediately() const noexcept;
        ActorComponent* ResolveComponentInternal(ComponentHandle handle) noexcept;
        const ActorComponent* ResolveComponentInternal(
            ComponentHandle handle) const noexcept;
        ActorComponent* AddComponentInternal(
            Ant::UniquePtr<ActorComponent> component,
            SceneObjectId explicitId,
            bool bHasExplicitId,
            bool bRestore);
        [[nodiscard]] bool RegisterComponentIdentities();
        void UnregisterComponentIdentities() noexcept;
        void RegisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void UnregisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void DispatchBeginPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void DispatchTick(double deltaSeconds);
        void DispatchEndPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void Shutdown(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void MutationBatchDispatchBeginPlay();
        void MutationBatchDispatchEndPlay();
        void MutationBatchInvokeLegacyInverse(SceneLifecycleStage action);
        void EnsureComponentRecycleCapacity(std::size_t requiredSlotCount);
        static void AdvanceGeneration(std::uint32_t& generation) noexcept;

        std::string m_Name;
        std::string m_DebugLabel;
        World* m_World = nullptr;
        ActorHandle m_Handle;
        SceneObjectId m_SceneObjectId;
        std::vector<ComponentSlot> m_ComponentSlots;
        std::vector<std::uint32_t> m_FreeComponentSlots;
        std::vector<ComponentHandle> m_ComponentAuthoredOrder;
        std::size_t m_ComponentCount = 0;
        std::uint32_t m_NextFreshComponentGeneration = 1;
        SceneComponent* m_RootComponent = nullptr;
        std::size_t m_ComponentRemovalBlockDepth = 0;
        std::size_t m_ComponentRemovalInProgressDepth = 0;
        bool m_bRootRemovalWithoutReplacementInProgress = false;
        bool m_bSceneObjectRegistered = false;
        bool m_bPendingKill = false;
        bool m_bEndPlayPending = false;
        bool m_bHasBegunPlay = false;
        bool m_bMutationBatchStructuralSeal = false;
        std::uint64_t m_MutationBatchGeneration = 0;
        std::uint64_t m_MutationBatchCandidateAssociation = 0;
        std::size_t m_MutationBatchAuthoredWriteDepth = 0;
    };
}
