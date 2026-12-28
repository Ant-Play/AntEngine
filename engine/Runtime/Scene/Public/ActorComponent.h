#pragma once

#include "ActorHandle.h"
#include "Identifiers/SceneObjectId.h"

#include <string>

namespace Ant::Reflection
{
    class FrozenPropertyIdentity;
    class PropertyValue;
}

namespace Ant::Scene
{
    class Actor;
    class DetachedSceneObjectValidator;
    class SceneLifecycleDiagnostics;
    enum class SceneLifecycleStage;
    class PreparedWorldReplacementTestAccess;
    class SceneComponent;
    class WorldMutationBatch;
    class PreparedAuthoredPropertyAccess;
    class WorldMutationPublicationImage;
    class WorldAuthoringSnapshot;
    class WorldAuthoringSnapshotTestAccess;

    enum class PreparedSceneObjectReferenceOperation : std::uint8_t
    {
        ValidateExpected,
        ApplyNull,
        RestoreExpected,
    };

    class ActorComponent
    {
    public:
        ActorComponent();
        virtual ~ActorComponent() noexcept;

        ActorComponent(const ActorComponent&) = delete;
        ActorComponent& operator=(const ActorComponent&) = delete;
        ActorComponent(ActorComponent&&) = delete;
        ActorComponent& operator=(ActorComponent&&) = delete;

        Actor* GetOwner() noexcept;
        const Actor* GetOwner() const noexcept;
        ComponentHandle GetHandle() const noexcept;
        const SceneObjectId& GetSceneObjectId() const noexcept;

        bool IsActive() const noexcept;
        void SetActive(bool bActive) noexcept;
        [[nodiscard]] virtual std::string GetAuthoringDiagnostic() const { return {}; }

    protected:
        [[nodiscard]] bool IsRegistered() const noexcept { return m_bRegistered; }
        virtual void OnRegister() {}
        virtual void OnUnregister() {}
        virtual void OnOwnerBeginPlay() {}
        virtual void OnOwnerTick(double deltaSeconds) { (void)deltaSeconds; }
        virtual void OnOwnerEndPlay() {}
        [[nodiscard]] bool CanMutateAuthoredProperty() const noexcept;
        void NotifySerializedAuthoredPropertyChanged() noexcept;
        void NotifyDerivedComponentChanged() noexcept;
        static bool CapturePreparedAuthoredPropertyAuthorization(
            const void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            const Ant::Reflection::PropertyValue& currentValue,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& candidateAssociation);
        static bool ClaimPreparedAuthoredPropertyAuthorization(
            void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        [[nodiscard]] bool IsPreparedAuthoredPropertyClaimed()
            const noexcept;
        static bool CapturePreparedReferenceAuthorization(
            const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget, std::uint64_t& identity, std::uint64_t& context);
        static bool ClaimPreparedReferenceAuthorization(
            const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget, std::uint64_t identity, std::uint64_t context,
            PreparedSceneObjectReferenceOperation operation) noexcept;

    private:
        friend class Actor;
        friend class DetachedSceneObjectValidator;
        friend class PreparedWorldReplacementTestAccess;
        friend class PreparedAuthoredPropertyAccess;
        friend class SceneComponent;
        friend class WorldMutationBatch;
        friend class WorldMutationBatchTestAccess;
        friend class WorldMutationPublicationImage;
        friend class WorldAuthoringSnapshot;
        friend class WorldAuthoringSnapshotTestAccess;

        void SetSceneObjectId(SceneObjectId id) noexcept;
        bool SetActiveConcrete(bool bActive, bool bPrepared) noexcept;
        void SetOwnerAndHandle(Actor* owner, ComponentHandle handle) noexcept;
        void ResetOwnerAndHandle() noexcept;
        void DispatchRegister(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void DispatchUnregister(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void DispatchOwnerBeginPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void DispatchOwnerTick(double deltaSeconds);
        void DispatchOwnerEndPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void MutationBatchDispatch(SceneLifecycleStage action);
        void MutationBatchInvokeLegacyInverse(SceneLifecycleStage action);

        Actor* m_Owner = nullptr;
        ComponentHandle m_Handle;
        SceneObjectId m_SceneObjectId;
        bool m_bActive = true;
        bool m_bRegistered = false;
        bool m_bOwnerBegunPlay = false;
        bool m_bMutationBatchStructuralSeal = false;
        std::uint64_t m_MutationBatchGeneration = 0;
        std::uint64_t m_MutationBatchCandidateAssociation = 0;
        std::size_t m_MutationBatchAuthoredWriteDepth = 0;
    };
}
