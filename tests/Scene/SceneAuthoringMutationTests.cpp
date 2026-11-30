#include "ActorTypeCatalog.h"
#include "PreparedWorldReplacement.h"
#include "SceneReflection.h"
#include "FrozenPropertyIdentity.h"
#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeRegistry.h"
#include "World.h"
#include "WorldMutationBatch.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "PreparedSceneObjectReferenceAccessBridge.h"
#include "TestSupport/PreparedSceneObjectReferenceAccessTestAccess.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "Memory/MemoryTracker.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <new>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeindex>
#include <type_traits>
#include <optional>
#include <utility>
#include <vector>

static_assert(!std::is_copy_constructible_v<Ant::Scene::WorldMutationBatch>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::WorldMutationBatch>);
static_assert(!std::is_copy_constructible_v<Ant::Scene::PreparedWorldMutation>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::PreparedWorldMutation>);
static_assert(!std::is_copy_constructible_v<
    Ant::Scene::WorldMutationObjectBindingCollection>);
static_assert(!std::is_copy_assignable_v<
    Ant::Scene::WorldMutationObjectBindingCollection>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::WorldMutationObjectBindingCollection>);
static_assert(std::is_nothrow_move_assignable_v<
    Ant::Scene::WorldMutationObjectBindingCollection>);
static_assert(!std::is_copy_constructible_v<
    Ant::Scene::WorldMutationPublicationDiagnostics>);
static_assert(!std::is_copy_assignable_v<
    Ant::Scene::WorldMutationPublicationDiagnostics>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::WorldMutationPublicationDiagnostics>);
static_assert(std::is_nothrow_move_assignable_v<
    Ant::Scene::WorldMutationPublicationDiagnostics>);
static_assert(!std::is_copy_constructible_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(!std::is_copy_assignable_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(std::is_nothrow_default_constructible_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(std::is_nothrow_move_assignable_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(std::is_nothrow_destructible_v<
    Ant::Scene::WorldMutationCommitResult>);
static_assert(noexcept(std::declval<Ant::Scene::World&>().BeginMutationBatch()));
static_assert(noexcept(
    std::declval<Ant::Scene::WorldMutationBatch&&>().PrepareCommit()));
static_assert(noexcept(
    std::declval<Ant::Scene::World&>().CommitPreparedMutation(
        std::declval<Ant::Scene::PreparedWorldMutation&&>())));

template <typename T>
concept HasLvaluePreparedPropertyApply = requires(T& value)
{
    value.Apply();
};

static_assert(!std::is_copy_constructible_v<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(!std::is_copy_assignable_v<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(std::is_nothrow_move_assignable_v<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(std::is_nothrow_destructible_v<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(!HasLvaluePreparedPropertyApply<
    Ant::Reflection::PreparedPropertyWrite>);
static_assert(std::is_same_v<
    decltype(std::declval<Ant::Reflection::PreparedPropertyWrite&&>().Apply()),
    bool>);

static_assert(std::is_same_v<
    decltype(std::declval<const Ant::Scene::WorldMutationBatch&>().ResolveActor(
        std::declval<Ant::Scene::SceneObjectId>())),
    const Ant::Scene::Actor*>);
static_assert(std::is_same_v<
    decltype(
        std::declval<const Ant::Scene::WorldMutationBatch&>().ResolveComponent(
            std::declval<Ant::Scene::SceneObjectId>())),
    const Ant::Scene::ActorComponent*>);

namespace
{
    thread_local bool g_bFailNextSceneAuthoringGlobalAllocation = false;
}

void* operator new(std::size_t size)
{
    if (g_bFailNextSceneAuthoringGlobalAllocation)
    {
        g_bFailNextSceneAuthoringGlobalAllocation = false;
        throw std::bad_alloc();
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        return memory;
    }
    throw std::bad_alloc();
}

namespace
{
    void ArmFailNextSceneAuthoringGlobalAllocation(void* context) noexcept
    {
        *static_cast<bool*>(context) = true;
        g_bFailNextSceneAuthoringGlobalAllocation = true;
    }

    void CountWorldReplacementPublication(void* context) noexcept
    {
        ++*static_cast<int*>(context);
    }

    struct ReplacementPublicationTrace final
    {
        std::array<int, 16> m_Events{};
        std::size_t m_EventCount = 0;
        Ant::Scene::World* m_Destination = nullptr;
        Ant::Scene::ActorHandle m_OldHandle;
        bool m_bHookSawOldWorld = false;
        bool m_bActivationSawPublishedWorld = false;

        void Record(int event) noexcept
        {
            if (m_EventCount < m_Events.size())
            {
                m_Events[m_EventCount++] = event;
            }
        }
    };

    void RecordWorldReplacementPublication(void* context) noexcept
    {
        auto& trace = *static_cast<ReplacementPublicationTrace*>(context);
        trace.m_bHookSawOldWorld =
            static_cast<const Ant::Scene::World&>(*trace.m_Destination)
                .ResolveActor(trace.m_OldHandle) != nullptr;
        trace.Record(3);
    }

    class ReplacementPublicationProbeComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        ReplacementPublicationProbeComponent(
            ReplacementPublicationTrace& trace,
            bool bCandidate) noexcept
            : m_Trace(trace)
            , m_bCandidate(bCandidate)
        {
        }

        ~ReplacementPublicationProbeComponent() noexcept override
        {
            if (!m_bCandidate)
            {
                m_Trace.Record(6);
            }
        }

    protected:
        void OnUnregister() override
        {
            if (!m_bCandidate)
            {
                m_Trace.Record(2);
            }
        }

        void OnOwnerEndPlay() override
        {
            if (!m_bCandidate)
            {
                m_Trace.Record(1);
            }
        }

        void OnRegister() override
        {
            if (m_bCandidate)
            {
                m_Trace.m_bActivationSawPublishedWorld =
                    GetOwner() != nullptr
                    && GetOwner()->GetWorld() == m_Trace.m_Destination
                    && static_cast<const Ant::Scene::World&>(
                        *m_Trace.m_Destination)
                        .ResolveActor(GetOwner()->GetHandle())
                        == GetOwner();
                m_Trace.Record(4);
            }
        }

        void OnOwnerBeginPlay() override
        {
            if (m_bCandidate)
            {
                m_Trace.Record(5);
            }
        }

    private:
        ReplacementPublicationTrace& m_Trace;
        bool m_bCandidate = false;
    };

    class CatalogTestActor final : public Ant::Scene::Actor
    {
    public:
        explicit CatalogTestActor(std::string name)
            : Actor(std::move(name))
        {
        }

        ~CatalogTestActor() noexcept override
        {
            ++s_DestructionCount;
        }

        static inline int s_DestructionCount = 0;
    };

    class UnknownReferenceActor final : public Ant::Scene::Actor
    {
    public:
        explicit UnknownReferenceActor(std::string name)
            : Actor(std::move(name))
        {
        }
    };

    class UnknownReferenceComponent final
        : public Ant::Scene::ActorComponent
    {
    };

    class Task4PropertyActor final : public Ant::Scene::Actor
    {
    public:
        explicit Task4PropertyActor(std::string name)
            : Actor(std::move(name))
        {
        }

        ~Task4PropertyActor() noexcept override
        {
            ++s_DestructionCount;
            if (s_DestructionSetterProbe != nullptr)
            {
                ++s_DestructionSetterAttemptCount;
                s_DestructionSetterProbe->SetDebugLabel(
                    "forbidden-destruction-write");
                s_bDestructionSetterChanged =
                    s_bDestructionSetterChanged
                    || s_DestructionSetterProbe->GetDebugLabel()
                        != s_DestructionSetterBaseline;
            }
        }

        template <typename TValue>
        [[nodiscard]] const TValue& Read(
            TValue Task4PropertyActor::* member) const noexcept
        {
            return this->*member;
        }

        template <typename TValue>
        void WriteOrdinary(
            TValue Task4PropertyActor::* member,
            TValue value)
        {
            ++s_OrdinarySetterCalls;
            if (s_bThrowOrdinarySetter)
            {
                throw std::runtime_error("ordinary setter must not run");
            }
            if (!CanMutateAuthoredProperty())
            {
                return;
            }
            this->*member = std::move(value);
            ++m_LocalRevision;
        }

        template <typename TValue>
        [[nodiscard]] bool WritePrepared(
            TValue Task4PropertyActor::* member,
            TValue& value) noexcept
        {
            if (!Ant::Scene::PreparedAuthoredPropertyAccess::IsClaimedActor(
                    *this))
            {
                return false;
            }
            using std::swap;
            swap(this->*member, value);
            ++m_LocalRevision;
            return true;
        }

    protected:
        void OnBeginPlay() override
        {
            if (s_bThrowOnBeginPlay)
            {
                throw std::runtime_error("Task4 reference activation failure");
            }
        }

    public:

        bool m_Bool = true;
        std::int64_t m_Int64 = 10;
        std::uint64_t m_UInt64 = 20;
        float m_Float = 1.5f;
        double m_Double = 2.5;
        Ant::Math::Vector2 m_Vector2{ 1.0, 2.0 };
        Ant::Math::Vector3 m_Vector3{ 3.0, 4.0, 5.0 };
        Ant::Math::Quaternion m_Quaternion =
            Ant::Math::Quaternion::Identity();
        Ant::Math::Transform m_Transform =
            Ant::Math::Transform::Identity();
        Ant::Math::LinearColor m_Color{ 0.1f, 0.2f, 0.3f, 1.0f };
        std::string m_String = "initial-string";
        std::string m_AssetPath = "asset://Initial.asset";
        Ant::Scene::SceneObjectId m_Reference;
        Ant::Scene::SceneObjectId m_RequiredReference;
        std::int64_t m_Normalized = 1;
        std::int64_t m_FinalGetter = 1;
        std::int64_t m_ThrowingPrepare = 1;
        std::int64_t m_CrossFieldLimit = 100;
        std::int64_t m_CrossFieldValue = 10;
        std::uint64_t m_LocalRevision = 0;

        static inline bool s_bThrowOrdinarySetter = false;
        static inline bool s_bThrowPreparedConverter = false;
        static inline bool s_bFinalGetterWrongType = false;
        static inline bool s_bGetterMismatchWrongType = false;
        static inline int s_OrdinarySetterCalls = 0;
        static inline int s_DomainValidatorCalls = 0;
        static inline int s_ObjectValidatorCalls = 0;
        static inline int s_FinalPassSequence = 0;
        static inline int s_FinalGetterOrder = 0;
        static inline int s_FinalValidatorOrder = 0;
        static inline int s_DestructionCount = 0;
        static inline Ant::Scene::Actor* s_DestructionSetterProbe = nullptr;
        static inline std::string s_DestructionSetterBaseline;
        static inline bool s_bDestructionSetterChanged = false;
        static inline int s_DestructionSetterAttemptCount = 0;
        static inline int s_ReferenceValidateCount = 0;
        static inline int s_ReferenceApplyCount = 0;
        static inline int s_ReferenceRestoreCount = 0;
        static inline bool s_bReferenceCaptureFails = false;
        static inline bool s_bReferenceCaptureThrows = false;
        static inline bool
            s_bFailNextOwnedReferenceIdentityAllocation = false;
        static inline int s_ReferenceGetterMode = 0;
        static inline bool s_bThrowOnBeginPlay = false;
        static inline int s_ReferenceCaptureCalls = 0;
        static inline int s_ReferenceCaptureFailOrdinal = 0;
    };

    template <typename TValue, TValue Task4PropertyActor::* TMember>
    bool ApplyTask4Property(
        void* target,
        TValue&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        Ant::Scene::Actor* const actor =
            Ant::Scene::PreparedAuthoredPropertyAccess::
                ClaimActorAuthorization(
                    target,
                    property,
                    authorizationIdentity,
                    candidateAssociation);
        return actor != nullptr
            && static_cast<Task4PropertyActor*>(actor)->WritePrepared(
                TMember,
                value);
    }

    bool ApplyTask4NormalizedInt64(
        void* target,
        std::int64_t&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ++value;
        return ApplyTask4Property<
            std::int64_t,
            &Task4PropertyActor::m_Normalized>(
                target,
                std::move(value),
                property,
                authorizationIdentity,
                candidateAssociation);
    }

    bool CaptureTask4ReferenceAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        const int captureOrdinal =
            ++Task4PropertyActor::s_ReferenceCaptureCalls;
        if (Task4PropertyActor::s_bReferenceCaptureThrows)
        {
            throw std::runtime_error(
                "Task4 reference access preparation failure");
        }
        if (Task4PropertyActor::s_bReferenceCaptureFails
            || (Task4PropertyActor::s_ReferenceCaptureFailOrdinal != 0
                && captureOrdinal
                    == Task4PropertyActor::s_ReferenceCaptureFailOrdinal))
        {
            authorizationIdentity = 0;
            contextStamp = 0;
            return false;
        }
        return Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
            CaptureAuthorization(
                owner,
                property,
                expectedTarget,
                authorizationIdentity,
                contextStamp);
    }

    bool ValidateTask4Reference(
        const void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ValidateExpected);
        if (claimed == nullptr)
        {
            return false;
        }
        auto& actor = *static_cast<Task4PropertyActor*>(claimed);
        ++Task4PropertyActor::s_ReferenceValidateCount;
        return actor.m_Reference == expectedTarget;
    }

    void ApplyTask4ReferenceNull(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ApplyNull);
        if (claimed != nullptr)
        {
            auto& actor = *static_cast<Task4PropertyActor*>(claimed);
            actor.m_Reference = {};
            ++Task4PropertyActor::s_ReferenceApplyCount;
        }
    }

    void RestoreTask4Reference(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        RestoreExpected);
        if (claimed != nullptr)
        {
            auto& actor = *static_cast<Task4PropertyActor*>(claimed);
            actor.m_Reference = expectedTarget;
            ++Task4PropertyActor::s_ReferenceRestoreCount;
        }
    }

    bool ValidateTask4RequiredReference(
        const void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ValidateExpected);
        if (claimed == nullptr)
        {
            return false;
        }
        auto& actor = *static_cast<Task4PropertyActor*>(claimed);
        ++Task4PropertyActor::s_ReferenceValidateCount;
        return actor.m_RequiredReference == expectedTarget;
    }

    Ant::UniquePtr<Task4PropertyActor> g_Task4PropertyActorFactoryStash;

    void DestroyTask4PropertyActorForStorageReuse(void* storage) noexcept
    {
        static_cast<Task4PropertyActor*>(storage)->~Task4PropertyActor();
    }

    class Task4ReferenceComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        Ant::Scene::SceneObjectId m_Reference;

        static inline int s_CaptureCount = 0;
        static inline int s_ValidateCount = 0;
        static inline int s_ApplyCount = 0;
        static inline int s_RestoreCount = 0;
    };

    bool CaptureTask4ComponentReferenceAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        ++Task4ReferenceComponent::s_CaptureCount;
        return Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
            CaptureAuthorization(
                owner,
                property,
                expectedTarget,
                authorizationIdentity,
                contextStamp);
    }

    bool ValidateTask4ComponentReference(
        const void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ValidateExpected);
        if (claimed == nullptr)
        {
            return false;
        }
        ++Task4ReferenceComponent::s_ValidateCount;
        return static_cast<Task4ReferenceComponent*>(claimed)->m_Reference
            == expectedTarget;
    }

    void ApplyTask4ComponentReferenceNull(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ApplyNull);
        if (claimed != nullptr)
        {
            static_cast<Task4ReferenceComponent*>(claimed)->m_Reference = {};
            ++Task4ReferenceComponent::s_ApplyCount;
        }
    }

    void RestoreTask4ComponentReference(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        RestoreExpected);
        if (claimed != nullptr)
        {
            static_cast<Task4ReferenceComponent*>(claimed)->m_Reference =
                expectedTarget;
            ++Task4ReferenceComponent::s_RestoreCount;
        }
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeTask4ReferenceComponent()
    {
        return Ant::MakeUnique<Task4ReferenceComponent>();
    }

    Ant::Reflection::RegistrationResult RegisterTask4ReferenceComponent(
        Ant::Reflection::TypeRegistry& registry)
    {
        using namespace Ant::Reflection;
        TypeInfo componentType(
            TypeId::For<Task4ReferenceComponent>(),
            "Task4ReferenceComponent",
            "Tests",
            sizeof(Task4ReferenceComponent));
        componentType.SetBaseType(
            TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        componentType.SetConstructible(true);
        PropertyInfo reference = PropertyInfo::Create<
            Task4ReferenceComponent,
            Ant::Scene::SceneObjectId>(
                "SceneObjectReference",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const Task4ReferenceComponent& component)
                    -> const Ant::Scene::SceneObjectId&
                {
                    return component.m_Reference;
                },
                [](Task4ReferenceComponent& component,
                   Ant::Scene::SceneObjectId value)
                {
                    component.m_Reference = value;
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Actor(false, "Actor"));
        componentType.AddProperty(
            PropertyInfo::WithSceneObjectReferenceAccess<
                Task4ReferenceComponent>(
                    std::move(reference),
                    PreparedSceneObjectReferenceAccessRegistration<
                        Task4ReferenceComponent>{
                        .m_CaptureAuthorization =
                            &CaptureTask4ComponentReferenceAuthorization,
                        .m_ValidateExpected =
                            &ValidateTask4ComponentReference,
                        .m_ApplyNull =
                            &ApplyTask4ComponentReferenceNull,
                        .m_RestoreExpected =
                            &RestoreTask4ComponentReference,
                    }));
        return Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(componentType),
                .m_RuntimeType =
                    std::type_index(typeid(Task4ReferenceComponent)),
                .m_Factory = &MakeTask4ReferenceComponent,
            });
    }

    class OrderedReferenceBaseActor : public Ant::Scene::Actor
    {
    public:
        explicit OrderedReferenceBaseActor(std::string name)
            : Actor(std::move(name))
        {
        }

        void WriteOrdinary(
            Ant::Scene::SceneObjectId& slot,
            Ant::Scene::SceneObjectId value)
        {
            if (CanMutateAuthoredProperty())
            {
                slot = value;
            }
        }

        [[nodiscard]] bool WritePrepared(
            Ant::Scene::SceneObjectId& slot,
            Ant::Scene::SceneObjectId& value) noexcept
        {
            if (!Ant::Scene::PreparedAuthoredPropertyAccess::
                    IsClaimedActor(*this))
            {
                return false;
            }
            using std::swap;
            swap(slot, value);
            return true;
        }

        Ant::Scene::SceneObjectId m_BaseReference;
    };

    class OrderedReferenceDerivedActor final
        : public OrderedReferenceBaseActor
    {
    public:
        explicit OrderedReferenceDerivedActor(std::string name)
            : OrderedReferenceBaseActor(std::move(name))
        {
        }

        Ant::Scene::SceneObjectId m_DerivedReference;
    };

    class OrderedReferenceComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        void WriteOrdinary(Ant::Scene::SceneObjectId value)
        {
            if (CanMutateAuthoredProperty())
            {
                m_Reference = value;
            }
        }

        [[nodiscard]] bool WritePrepared(
            Ant::Scene::SceneObjectId& value) noexcept
        {
            if (!Ant::Scene::PreparedAuthoredPropertyAccess::
                    IsClaimedComponent(*this))
            {
                return false;
            }
            using std::swap;
            swap(m_Reference, value);
            return true;
        }

        Ant::Scene::SceneObjectId m_Reference;
    };

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    bool ApplyOrderedActorReferenceProperty(
        void* target,
        Ant::Scene::SceneObjectId&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        Ant::Scene::Actor* const claimed =
            Ant::Scene::PreparedAuthoredPropertyAccess::
                ClaimActorAuthorization(
                    target,
                    property,
                    authorizationIdentity,
                    candidateAssociation);
        return claimed != nullptr
            && static_cast<TObject*>(claimed)->WritePrepared(
                static_cast<TObject*>(claimed)->*TMember,
                value);
    }

    bool ApplyOrderedComponentReferenceProperty(
        void* target,
        Ant::Scene::SceneObjectId&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        Ant::Scene::ActorComponent* const claimed =
            Ant::Scene::PreparedAuthoredPropertyAccess::
                ClaimComponentAuthorization(
                    target,
                    property,
                    authorizationIdentity,
                    candidateAssociation);
        return claimed != nullptr
            && static_cast<OrderedReferenceComponent*>(claimed)
                ->WritePrepared(value);
    }

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    bool CaptureOrderedReferenceAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        return Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
            CaptureAuthorization(
                owner,
                property,
                expectedTarget,
                authorizationIdentity,
                contextStamp);
    }

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    bool ValidateOrderedReference(
        const void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ValidateExpected);
        return claimed != nullptr
            && static_cast<TObject*>(claimed)->*TMember == expectedTarget;
    }

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    void ApplyOrderedReferenceNull(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ApplyNull);
        if (claimed != nullptr)
        {
            static_cast<TObject*>(claimed)->*TMember = {};
        }
    }

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    void RestoreOrderedReference(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed =
            Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        RestoreExpected);
        if (claimed != nullptr)
        {
            static_cast<TObject*>(claimed)->*TMember = expectedTarget;
        }
    }

    template <
        typename TObject,
        Ant::Scene::SceneObjectId TObject::* TMember>
    Ant::Reflection::PropertyInfo MakeOrderedActorReferenceProperty(
        std::string name)
    {
        using namespace Ant::Reflection;
        PropertyInfo property = PropertyInfo::CreateWithPreparedWrite<
            TObject,
            Ant::Scene::SceneObjectId>(
                std::move(name),
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const TObject& object)
                    -> const Ant::Scene::SceneObjectId&
                {
                    return object.*TMember;
                },
                [](TObject& object, Ant::Scene::SceneObjectId value)
                {
                    object.WriteOrdinary(object.*TMember, value);
                },
                PreparedPropertyWriteAccess<
                    TObject,
                    Ant::Scene::SceneObjectId>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply =
                        &ApplyOrderedActorReferenceProperty<TObject, TMember>,
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Actor(
                    false,
                    "OrderedReferenceDerivedActor"));
        return PropertyInfo::WithSceneObjectReferenceAccess<TObject>(
            std::move(property),
            PreparedSceneObjectReferenceAccessRegistration<TObject>{
                .m_CaptureAuthorization =
                    &CaptureOrderedReferenceAuthorization<TObject, TMember>,
                .m_ValidateExpected =
                    &ValidateOrderedReference<TObject, TMember>,
                .m_ApplyNull =
                    &ApplyOrderedReferenceNull<TObject, TMember>,
                .m_RestoreExpected =
                    &RestoreOrderedReference<TObject, TMember>,
            });
    }

    Ant::Reflection::PropertyInfo MakeOrderedComponentReferenceProperty()
    {
        using namespace Ant::Reflection;
        PropertyInfo property = PropertyInfo::CreateWithPreparedWrite<
            OrderedReferenceComponent,
            Ant::Scene::SceneObjectId>(
                "ComponentReference",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const OrderedReferenceComponent& component)
                    -> const Ant::Scene::SceneObjectId&
                {
                    return component.m_Reference;
                },
                [](OrderedReferenceComponent& component,
                   Ant::Scene::SceneObjectId value)
                {
                    component.WriteOrdinary(value);
                },
                PreparedPropertyWriteAccess<
                    OrderedReferenceComponent,
                    Ant::Scene::SceneObjectId>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureComponentAuthorization,
                    .m_Apply = &ApplyOrderedComponentReferenceProperty,
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Actor(
                    false,
                    "OrderedReferenceDerivedActor"));
        return PropertyInfo::WithSceneObjectReferenceAccess<
            OrderedReferenceComponent>(
                std::move(property),
                PreparedSceneObjectReferenceAccessRegistration<
                    OrderedReferenceComponent>{
                    .m_CaptureAuthorization =
                        &CaptureOrderedReferenceAuthorization<
                            OrderedReferenceComponent,
                            &OrderedReferenceComponent::m_Reference>,
                    .m_ValidateExpected =
                        &ValidateOrderedReference<
                            OrderedReferenceComponent,
                            &OrderedReferenceComponent::m_Reference>,
                    .m_ApplyNull =
                        &ApplyOrderedReferenceNull<
                            OrderedReferenceComponent,
                            &OrderedReferenceComponent::m_Reference>,
                    .m_RestoreExpected =
                        &RestoreOrderedReference<
                            OrderedReferenceComponent,
                            &OrderedReferenceComponent::m_Reference>,
                });
    }

    Ant::UniquePtr<Ant::Scene::Actor>
    MakeOrderedReferenceDerivedActor(std::string name)
    {
        return Ant::MakeUnique<OrderedReferenceDerivedActor>(
            std::move(name));
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeOrderedReferenceComponent()
    {
        return Ant::MakeUnique<OrderedReferenceComponent>();
    }

    Ant::Reflection::TypeRegistry MakeFrozenOrderedReferenceRegistry()
    {
        using namespace Ant::Reflection;
        TypeRegistry registry;
        const RegistrationResult scene =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!scene.m_bSuccess)
        {
            throw std::logic_error(scene.m_Message);
        }
        TypeInfo base(
            TypeId::For<OrderedReferenceBaseActor>(),
            "OrderedReferenceBaseActor",
            "Tests",
            sizeof(OrderedReferenceBaseActor));
        base.SetBaseType(TypeId::For<Ant::Scene::Actor>(), "Actor");
        base.SetConstructible(false);
        base.AddProperty(MakeOrderedActorReferenceProperty<
            OrderedReferenceBaseActor,
            &OrderedReferenceBaseActor::m_BaseReference>(
                "BaseReference"));
        const RegistrationResult baseRegistration =
            registry.RegisterType(std::move(base));
        if (!baseRegistration.m_bSuccess)
        {
            throw std::logic_error(baseRegistration.m_Message);
        }
        TypeInfo derived(
            TypeId::For<OrderedReferenceDerivedActor>(),
            "OrderedReferenceDerivedActor",
            "Tests",
            sizeof(OrderedReferenceDerivedActor));
        derived.SetBaseType(
            TypeId::For<OrderedReferenceBaseActor>(),
            "OrderedReferenceBaseActor");
        derived.SetConstructible(true);
        derived.AddProperty(MakeOrderedActorReferenceProperty<
            OrderedReferenceDerivedActor,
            &OrderedReferenceDerivedActor::m_DerivedReference>(
                "DerivedReference"));
        const RegistrationResult derivedRegistration =
            registry.RegisterType(std::move(derived));
        if (!derivedRegistration.m_bSuccess)
        {
            throw std::logic_error(derivedRegistration.m_Message);
        }
        TypeInfo component(
            TypeId::For<OrderedReferenceComponent>(),
            "OrderedReferenceComponent",
            "Tests",
            sizeof(OrderedReferenceComponent));
        component.SetBaseType(
            TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        component.SetConstructible(true);
        component.AddProperty(MakeOrderedComponentReferenceProperty());
        const RegistrationResult componentRegistration =
            Ant::Scene::RegisterSceneComponentReflection(
                registry,
                Ant::Scene::SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(component),
                    .m_RuntimeType =
                        std::type_index(typeid(OrderedReferenceComponent)),
                    .m_Factory = &MakeOrderedReferenceComponent,
                });
        if (!componentRegistration.m_bSuccess)
        {
            throw std::logic_error(componentRegistration.m_Message);
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeTask4PropertyActor(
        std::string name)
    {
        if (g_Task4PropertyActorFactoryStash != nullptr)
        {
            if (g_Task4PropertyActorFactoryStash->GetName() != name)
            {
                return nullptr;
            }
            return std::move(g_Task4PropertyActorFactoryStash);
        }
        return Ant::MakeUnique<Task4PropertyActor>(std::move(name));
    }

    class Task4PropertyStaticReset final
    {
    public:
        Task4PropertyStaticReset() noexcept
        {
            Reset();
        }

        ~Task4PropertyStaticReset() noexcept
        {
            Reset();
        }

        static void Reset() noexcept
        {
            Task4PropertyActor::s_bThrowOrdinarySetter = false;
            Task4PropertyActor::s_bThrowPreparedConverter = false;
            Task4PropertyActor::s_bFinalGetterWrongType = false;
            Task4PropertyActor::s_bGetterMismatchWrongType = false;
            Task4PropertyActor::s_OrdinarySetterCalls = 0;
            Task4PropertyActor::s_DomainValidatorCalls = 0;
            Task4PropertyActor::s_ObjectValidatorCalls = 0;
            Task4PropertyActor::s_FinalPassSequence = 0;
            Task4PropertyActor::s_FinalGetterOrder = 0;
            Task4PropertyActor::s_FinalValidatorOrder = 0;
            Task4PropertyActor::s_DestructionCount = 0;
            Task4PropertyActor::s_DestructionSetterProbe = nullptr;
            Task4PropertyActor::s_DestructionSetterBaseline.clear();
            Task4PropertyActor::s_bDestructionSetterChanged = false;
            Task4PropertyActor::s_DestructionSetterAttemptCount = 0;
            Task4PropertyActor::s_ReferenceValidateCount = 0;
            Task4PropertyActor::s_ReferenceApplyCount = 0;
            Task4PropertyActor::s_ReferenceRestoreCount = 0;
            Task4PropertyActor::s_bReferenceCaptureFails = false;
            Task4PropertyActor::s_bReferenceCaptureThrows = false;
            Task4PropertyActor::
                s_bFailNextOwnedReferenceIdentityAllocation = false;
            Task4PropertyActor::s_ReferenceGetterMode = 0;
            Task4PropertyActor::s_bThrowOnBeginPlay = false;
            Task4PropertyActor::s_ReferenceCaptureCalls = 0;
            Task4PropertyActor::s_ReferenceCaptureFailOrdinal = 0;
            g_Task4PropertyActorFactoryStash.Reset();
        }
    };

    struct DiscardReentryState final
    {
        Ant::Scene::World* m_BoundDestination = nullptr;
        Ant::Scene::World* m_CallReceiver = nullptr;
        bool m_bBoundMutationAccepted = false;
        bool m_bReceiverMutationAccepted = false;
        int m_DestructionCount = 0;
    };

    class DiscardReentryActor final : public Ant::Scene::Actor
    {
    public:
        DiscardReentryActor(
            std::string name,
            DiscardReentryState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~DiscardReentryActor() noexcept override
        {
            ++m_State.m_DestructionCount;
            try
            {
                m_State.m_bBoundMutationAccepted =
                    m_State.m_BoundDestination != nullptr
                    && m_State.m_BoundDestination->SpawnActor(
                        "Bound discard reentry").IsValid();
            }
            catch (...)
            {
            }
            try
            {
                m_State.m_bReceiverMutationAccepted =
                    m_State.m_CallReceiver != nullptr
                    && m_State.m_CallReceiver->SpawnActor(
                        "Receiver discard reentry").IsValid();
            }
            catch (...)
            {
            }
        }

    private:
        DiscardReentryState& m_State;
    };

    struct PrepareDuringOperationState final
    {
        Ant::Scene::World* m_Destination = nullptr;
        Ant::Scene::World* m_Source = nullptr;
        Ant::Scene::WorldReplacementPrepareError m_Error =
            Ant::Scene::WorldReplacementPrepareError::None;
        std::string m_CompatibilityError;
        bool m_bUseCompatibilityWrapper = false;
        bool m_bUnexpectedSuccess = false;
        int m_AttemptCount = 0;

        void Attempt() noexcept
        {
            ++m_AttemptCount;
            if (m_bUseCompatibilityWrapper)
            {
                Ant::Scene::WorldReplacementResult result =
                    m_Destination->ReplaceContents(std::move(*m_Source));
                m_bUnexpectedSuccess = result.m_bPublished;
                m_CompatibilityError = std::move(result.m_ErrorMessage);
                return;
            }
            auto preparation = m_Destination->PrepareReplacement(
                std::move(*m_Source));
            m_bUnexpectedSuccess = preparation.HasValue();
            if (!preparation)
            {
                m_Error = preparation.GetError();
            }
        }
    };

    class PrepareFromActorConstructor final : public Ant::Scene::Actor
    {
    public:
        PrepareFromActorConstructor(
            std::string name,
            PrepareDuringOperationState& state)
            : Actor(std::move(name))
        {
            state.Attempt();
        }
    };

    class PrepareFromActorDestructor final : public Ant::Scene::Actor
    {
    public:
        PrepareFromActorDestructor(
            std::string name,
            PrepareDuringOperationState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~PrepareFromActorDestructor() noexcept override
        {
            m_State.Attempt();
        }

    private:
        PrepareDuringOperationState& m_State;
    };

    struct PreflightDuringOperationState final
    {
        Ant::Scene::World* m_Destination = nullptr;
        std::optional<Ant::Scene::PreparedWorldReplacement>* m_Prepared =
            nullptr;
        Ant::Scene::WorldReplacementCommitStatus m_Status =
            Ant::Scene::WorldReplacementCommitStatus::Published;
        std::size_t m_ObservedOperationDepth = 0;
        int m_AttemptCount = 0;

        void Attempt() noexcept
        {
            ++m_AttemptCount;
            m_ObservedOperationDepth =
                Ant::Scene::PreparedWorldReplacementTestAccess::
                    GetPublicOperationDepth(*m_Destination);
            if (m_Prepared == nullptr || !m_Prepared->has_value())
            {
                return;
            }
            auto preflight = m_Destination->PreflightPreparedReplacement(
                std::move(m_Prepared->value()));
            m_Status = preflight.HasValue()
                ? Ant::Scene::WorldReplacementCommitStatus::Published
                : preflight.GetError();
        }
    };

    class PreflightFromComponentConstructor final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit PreflightFromComponentConstructor(
            PreflightDuringOperationState& state)
        {
            state.Attempt();
        }
    };

    class PreflightFromComponentDestructor final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit PreflightFromComponentDestructor(
            PreflightDuringOperationState& state) noexcept
            : m_State(state)
        {
        }

        ~PreflightFromComponentDestructor() noexcept override
        {
            m_State.Attempt();
        }

    private:
        PreflightDuringOperationState& m_State;
    };

    class SecondCatalogActor final : public Ant::Scene::Actor
    {
    public:
        explicit SecondCatalogActor(std::string name)
            : Actor(std::move(name))
        {
        }
    };

    class IntermediateCatalogActor : public Ant::Scene::Actor
    {
    public:
        explicit IntermediateCatalogActor(std::string name)
            : Actor(std::move(name))
        {
        }
    };

    class TransitiveCatalogActor final : public IntermediateCatalogActor
    {
    public:
        explicit TransitiveCatalogActor(std::string name)
            : IntermediateCatalogActor(std::move(name))
        {
        }
    };

    class UnregisteredCatalogActor final : public Ant::Scene::Actor
    {
    public:
        explicit UnregisteredCatalogActor(std::string name)
            : Actor(std::move(name))
        {
        }
    };

    class FactoryLifecycleProbeComponent final
        : public Ant::Scene::ActorComponent
    {
    protected:
        void OnRegister() override
        {
            ++s_RegisterCount;
        }

    public:
        static inline int s_RegisterCount = 0;
    };

    class WrongFactoryActor final : public Ant::Scene::Actor
    {
    public:
        explicit WrongFactoryActor(std::string name)
            : Actor(std::move(name))
        {
            AddComponent<FactoryLifecycleProbeComponent>();
        }

        ~WrongFactoryActor() noexcept override
        {
            ++s_DestructionCount;
        }

        static inline int s_DestructionCount = 0;
    };

    class ThrowOnRegisterComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnRegister() override
        {
            throw std::runtime_error("component register failure");
        }
    };

    class ThrowOnUnregisterComponent final : public Ant::Scene::ActorComponent
    {
    protected:
        void OnUnregister() override
        {
            throw std::runtime_error("component unregister failure");
        }
    };

    class PreparedTeardownProbeSceneComponent final
        : public Ant::Scene::SceneComponent
    {
    public:
        explicit PreparedTeardownProbeSceneComponent(bool bRoot)
            : m_bRoot(bRoot)
        {
        }

        ~PreparedTeardownProbeSceneComponent() override
        {
            const bool bIsolated = GetAttachParent() == nullptr
                && GetAttachChildCount() == 0;
            if (m_bRoot)
            {
                ++s_RootDestructionCount;
                s_bRootWasIsolated = bIsolated;
            }
            else
            {
                ++s_ChildDestructionCount;
                s_bChildWasIsolated = bIsolated;
            }
        }

        static void Reset() noexcept
        {
            s_RootDestructionCount = 0;
            s_ChildDestructionCount = 0;
            s_bRootWasIsolated = false;
            s_bChildWasIsolated = false;
        }

        static inline int s_RootDestructionCount = 0;
        static inline int s_ChildDestructionCount = 0;
        static inline bool s_bRootWasIsolated = false;
        static inline bool s_bChildWasIsolated = false;

    private:
        bool m_bRoot = false;
    };

    class ActorWithThrowingRegisterComponent final : public Ant::Scene::Actor
    {
    public:
        explicit ActorWithThrowingRegisterComponent(std::string name)
            : Actor(std::move(name))
        {
            AddComponent<ThrowOnRegisterComponent>();
        }
    };

    Ant::UniquePtr<Ant::Scene::Actor> MakeCatalogTestActor(std::string name)
    {
        return Ant::MakeUnique<CatalogTestActor>(std::move(name));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSecondCatalogActor(std::string name)
    {
        return Ant::MakeUnique<SecondCatalogActor>(std::move(name));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeTransitiveCatalogActor(std::string name)
    {
        return Ant::MakeUnique<TransitiveCatalogActor>(std::move(name));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeNullCatalogActor(std::string)
    {
        return nullptr;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeWrongFactoryActor(std::string name)
    {
        return Ant::MakeUnique<WrongFactoryActor>(std::move(name));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeWrongNameCatalogActor(std::string)
    {
        return Ant::MakeUnique<CatalogTestActor>("Factory Changed Name");
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeThrowingCatalogActor(std::string)
    {
        Ant::UniquePtr<CatalogTestActor> provisional =
            Ant::MakeUnique<CatalogTestActor>("Throwing Provisional");
        throw std::runtime_error("catalog factory failure");
    }

    int g_CatalogFactoryInvocationCount = 0;
    Ant::Scene::World* g_RestoreFactoryWorld = nullptr;
    Ant::Scene::SceneObjectId g_RestoreFactoryId;
    bool g_RestoreFactoryReleaseResult = true;

    Ant::UniquePtr<Ant::Scene::Actor> MakeCountingCatalogTestActor(
        std::string name)
    {
        ++g_CatalogFactoryInvocationCount;
        return Ant::MakeUnique<CatalogTestActor>(std::move(name));
    }

    struct MutationBatchFactoryReentryState final
    {
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::WorldMutationError m_BeginError =
            Ant::Scene::WorldMutationError::None;
        bool m_bSpawnAccepted = false;
        std::size_t m_FactoryCalls = 0;
    };

    MutationBatchFactoryReentryState* g_MutationBatchFactoryReentry = nullptr;

    Ant::UniquePtr<Ant::Scene::Actor> MakeMutationBatchReentryActor(
        std::string name)
    {
        MutationBatchFactoryReentryState& state =
            *g_MutationBatchFactoryReentry;
        ++state.m_FactoryCalls;
        auto nested = state.m_World->BeginMutationBatch();
        state.m_BeginError = nested.HasValue()
            ? Ant::Scene::WorldMutationError::None
            : nested.GetError();
        try
        {
            state.m_bSpawnAccepted =
                state.m_World->SpawnActor("Factory reentry").IsValid();
        }
        catch (const std::logic_error&)
        {
            state.m_bSpawnAccepted = false;
        }
        return Ant::MakeUnique<CatalogTestActor>(std::move(name));
    }

    struct MutationBatchDiscardReentryState final
    {
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::WorldMutationError m_BeginError =
            Ant::Scene::WorldMutationError::None;
        bool m_bSpawnAccepted = false;
        std::uint64_t m_ActiveGenerationSeen = 0;
        std::size_t m_DestructionCount = 0;
    };

    MutationBatchDiscardReentryState* g_MutationBatchDiscardReentry = nullptr;

    class MutationBatchDiscardReentryActor final : public Ant::Scene::Actor
    {
    public:
        explicit MutationBatchDiscardReentryActor(std::string name)
            : Actor(std::move(name))
        {
        }

        ~MutationBatchDiscardReentryActor() noexcept override
        {
            MutationBatchDiscardReentryState& state =
                *g_MutationBatchDiscardReentry;
            ++state.m_DestructionCount;
            state.m_ActiveGenerationSeen =
                Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(
                    *state.m_World);
            auto nested = state.m_World->BeginMutationBatch();
            state.m_BeginError = nested.HasValue()
                ? Ant::Scene::WorldMutationError::None
                : nested.GetError();
            try
            {
                state.m_bSpawnAccepted =
                    state.m_World->SpawnActor("Destructor reentry").IsValid();
            }
            catch (...)
            {
                state.m_bSpawnAccepted = false;
            }
        }
    };

    Ant::UniquePtr<Ant::Scene::Actor> MakeMutationBatchDiscardReentryActor(
        std::string name)
    {
        return Ant::MakeUnique<MutationBatchDiscardReentryActor>(
            std::move(name));
    }

    struct MutationReferenceCell final
    {
        Ant::Scene::SceneObjectId m_OwnerId;
        Ant::Scene::SceneObjectId m_TargetId;
        Ant::Scene::SceneObjectId m_RestoreTargetId;
        std::size_t m_ValidateCount = 0;
        std::size_t m_ApplyNullCount = 0;
        std::size_t m_RestoreCount = 0;
        bool m_bExpectedMatches = true;
    };

    bool ValidateMutationReference(
        void* context,
        Ant::Scene::SceneObjectId owner,
        Ant::Scene::SceneObjectId expectedTarget) noexcept
    {
        auto& cell = *static_cast<MutationReferenceCell*>(context);
        ++cell.m_ValidateCount;
        return cell.m_bExpectedMatches && cell.m_OwnerId == owner
            && cell.m_TargetId == expectedTarget;
    }

    void ApplyMutationReferenceNull(void* context) noexcept
    {
        auto& cell = *static_cast<MutationReferenceCell*>(context);
        ++cell.m_ApplyNullCount;
        cell.m_TargetId = {};
    }

    void RestoreMutationReference(void* context) noexcept
    {
        auto& cell = *static_cast<MutationReferenceCell*>(context);
        ++cell.m_RestoreCount;
        cell.m_TargetId = cell.m_RestoreTargetId;
    }

    class FakeWorldMutationReferenceSource final
        : public Ant::Scene::IWorldMutationReferenceSource
    {
    public:
        [[nodiscard]] Ant::Result<
            std::vector<Ant::Scene::WorldMutationReferenceFact>,
            Ant::Scene::WorldMutationError>
        Capture(
            const Ant::Scene::WorldMutationProjectedReferenceView& view) const override
        {
            ++m_CaptureCount;
            m_bSawProjectedActorOrder =
                view.GetProjectedActorOrder().size() == m_ExpectedActorCount;
            if (m_ProbeProjectedId.IsValid())
            {
                m_bSawProjectedProbe =
                    view.ResolveActor(m_ProbeProjectedId) != nullptr
                    || view.ResolveComponent(m_ProbeProjectedId) != nullptr;
            }
            if (m_ProbeRemovedId.IsValid())
            {
                m_bSawRemovedOnlyAtBegin =
                    view.ResolveActor(m_ProbeRemovedId) == nullptr
                    && view.ResolveComponent(m_ProbeRemovedId) == nullptr
                    && (view.ResolveBeginEntryActor(m_ProbeRemovedId) != nullptr
                        || view.ResolveBeginEntryComponent(m_ProbeRemovedId)
                            != nullptr);
            }
            if (m_World != nullptr)
            {
                auto nested = m_World->BeginMutationBatch();
                m_ReentryError = nested.HasValue()
                    ? Ant::Scene::WorldMutationError::None
                    : nested.GetError();
            }
            if (m_bThrow)
            {
                throw std::runtime_error("reference capture failure");
            }
            if (m_Failure.has_value())
            {
                return Ant::Result<
                    std::vector<Ant::Scene::WorldMutationReferenceFact>,
                    Ant::Scene::WorldMutationError>::Failure(*m_Failure);
            }

            std::vector<Ant::Scene::WorldMutationReferenceFact> facts;
            for (const auto& fact : m_Facts)
            {
                if (view.ResolveActor(fact.m_OwnerId) != nullptr
                    || view.ResolveComponent(fact.m_OwnerId) != nullptr)
                {
                    facts.push_back(fact);
                }
            }
            return Ant::Result<
                std::vector<Ant::Scene::WorldMutationReferenceFact>,
                Ant::Scene::WorldMutationError>::Success(std::move(facts));
        }

        std::vector<Ant::Scene::WorldMutationReferenceFact> m_Facts;
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::SceneObjectId m_ProbeProjectedId;
        Ant::Scene::SceneObjectId m_ProbeRemovedId;
        std::size_t m_ExpectedActorCount = 0;
        bool m_bThrow = false;
        std::optional<Ant::Scene::WorldMutationError> m_Failure;
        mutable std::size_t m_CaptureCount = 0;
        mutable bool m_bSawProjectedActorOrder = false;
        mutable bool m_bSawProjectedProbe = false;
        mutable bool m_bSawRemovedOnlyAtBegin = false;
        mutable Ant::Scene::WorldMutationError m_ReentryError =
            Ant::Scene::WorldMutationError::None;
    };

    Ant::Scene::WorldMutationReferenceFact MakeMutationReferenceFact(
        MutationReferenceCell& cell,
        Ant::Scene::WorldMutationReferencePolicy policy,
        bool bProvideNullPatch = false)
    {
        if (bProvideNullPatch && !cell.m_RestoreTargetId.IsValid())
        {
            cell.m_RestoreTargetId = cell.m_TargetId;
        }
        return Ant::Scene::WorldMutationReferenceFact{
            .m_OwnerId = cell.m_OwnerId,
            .m_DeclaringTypeName = "ReferenceOwner",
            .m_PropertyPath = "Target",
            .m_TargetId = cell.m_TargetId,
            .m_ExpectedTargetKind = Ant::Scene::SceneObjectKind::Actor,
            .m_Policy = policy,
            .m_Access = Ant::Scene::WorldMutationReferencePatch{
                .m_Context = &cell,
                .m_ValidateExpected = &ValidateMutationReference,
                .m_ApplyNull = bProvideNullPatch
                    ? &ApplyMutationReferenceNull
                    : nullptr,
                .m_RestoreExpected = bProvideNullPatch
                    ? &RestoreMutationReference
                    : nullptr,
            },
        };
    }

    enum class MutationLifecyclePrepareOutcome : std::uint8_t
    {
        Success,
        ReturnedError,
        NullToken,
        Throw,
    };

    struct MutationLifecycleState final
    {
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::Actor* m_SetterProbe = nullptr;
        std::string m_SetterProbeBaseline;
        bool* m_ExternalPublished = nullptr;
        MutationLifecyclePrepareOutcome m_PrepareOutcome =
            MutationLifecyclePrepareOutcome::Success;
        int m_Counter = 0;
        int m_PrepareCount = 0;
        int m_ArmCount = 0;
        int m_CompensateCount = 0;
        int m_ValidateCount = 0;
        int m_CompensatorDestructionCount = 0;
        int m_TargetDestructionCount = 0;
        std::array<int, 4> m_ForwardValues{};
        std::size_t m_ForwardValueCount = 0;
        std::array<int, 4> m_CompensatedValues{};
        std::size_t m_CompensatedValueCount = 0;
        bool m_bThrowOnBegin = false;
        bool m_bThrowOnEnd = false;
        bool m_bThrowOnComponentBegin = false;
        bool m_bArmFails = false;
        bool m_bCompensateFails = false;
        bool m_bValidateFails = false;
        bool m_bActivationSawExternal = false;
        bool m_bMutationReentryAccepted = false;
        bool m_bSetterProbeChanged = false;
        int m_SetterProbeAttemptCount = 0;
        MutationReferenceCell* m_ReferenceToInvalidateOnEnd = nullptr;
        Task4PropertyActor* m_ReflectedReferenceOwnerToInvalidateOnEnd =
            nullptr;
    };

    MutationLifecycleState* g_MutationLifecycleState = nullptr;

    void AttemptMutationLifecycleAuthoredSetter(
        MutationLifecycleState& state) noexcept
    {
        if (state.m_SetterProbe == nullptr)
        {
            return;
        }
        ++state.m_SetterProbeAttemptCount;
        state.m_SetterProbe->SetDebugLabel("forbidden-phase-write");
        state.m_bSetterProbeChanged =
            state.m_bSetterProbeChanged
            || state.m_SetterProbe->GetDebugLabel()
                != state.m_SetterProbeBaseline;
    }

    class MutationLifecycleCompensator final
        : public Ant::Scene::IWorldMutationLifecycleCompensator
    {
    public:
        explicit MutationLifecycleCompensator(
            MutationLifecycleState& state) noexcept
            : m_State(state)
        {
        }

        ~MutationLifecycleCompensator() noexcept override
        {
            ++m_State.m_CompensatorDestructionCount;
            if (m_State.m_World != nullptr)
            {
                auto nested = m_State.m_World->BeginMutationBatch();
                m_State.m_bMutationReentryAccepted = nested.HasValue();
            }
        }

        [[nodiscard]] Ant::Scene::WorldMutationLifecycleArmOutcome
        ArmAtActionEntry() noexcept override
        {
            ++m_State.m_ArmCount;
            AttemptMutationLifecycleAuthoredSetter(m_State);
            m_Snapshot = m_State.m_Counter;
            m_bReferenceExpectedSnapshot =
                m_State.m_ReferenceToInvalidateOnEnd == nullptr
                || m_State.m_ReferenceToInvalidateOnEnd
                    ->m_bExpectedMatches;
            if (m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd != nullptr)
            {
                m_ReflectedReferenceSnapshot =
                    m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd
                        ->m_Reference;
            }
            return m_State.m_bArmFails
                ? Ant::Scene::WorldMutationLifecycleArmOutcome::Failed
                : Ant::Scene::WorldMutationLifecycleArmOutcome::Armed;
        }

        [[nodiscard]] Ant::Scene::WorldMutationLifecycleCompensationOutcome
        Compensate() noexcept override
        {
            ++m_State.m_CompensateCount;
            AttemptMutationLifecycleAuthoredSetter(m_State);
            if (m_State.m_bCompensateFails)
            {
                return Ant::Scene::
                    WorldMutationLifecycleCompensationOutcome::Failed;
            }
            m_State.m_Counter = m_Snapshot;
            if (m_State.m_CompensatedValueCount
                < m_State.m_CompensatedValues.size())
            {
                m_State.m_CompensatedValues[
                    m_State.m_CompensatedValueCount++] = m_State.m_Counter;
            }
            if (m_State.m_ReferenceToInvalidateOnEnd != nullptr)
            {
                m_State.m_ReferenceToInvalidateOnEnd->m_bExpectedMatches =
                    m_bReferenceExpectedSnapshot;
            }
            if (m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd != nullptr)
            {
                m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd
                    ->m_Reference = m_ReflectedReferenceSnapshot;
            }
            return Ant::Scene::
                WorldMutationLifecycleCompensationOutcome::Restored;
        }

        [[nodiscard]] bool ValidateRestored() const noexcept override
        {
            ++m_State.m_ValidateCount;
            AttemptMutationLifecycleAuthoredSetter(m_State);
            return !m_State.m_bValidateFails
                && m_State.m_Counter == m_Snapshot
                && (m_State.m_ReferenceToInvalidateOnEnd == nullptr
                    || m_State.m_ReferenceToInvalidateOnEnd
                        ->m_bExpectedMatches
                        == m_bReferenceExpectedSnapshot)
                && (m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd
                        == nullptr
                    || m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd
                        ->m_Reference == m_ReflectedReferenceSnapshot);
        }

    private:
        MutationLifecycleState& m_State;
        int m_Snapshot = 0;
        bool m_bReferenceExpectedSnapshot = true;
        Ant::Scene::SceneObjectId m_ReflectedReferenceSnapshot;
    };

    Ant::Result<
        Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>,
        Ant::Scene::WorldMutationError>
    PrepareMutationLifecycleCompensator(MutationLifecycleState& state)
    {
        ++state.m_PrepareCount;
        AttemptMutationLifecycleAuthoredSetter(state);
        using Result = Ant::Result<
            Ant::UniquePtr<
                Ant::Scene::IWorldMutationLifecycleCompensator>,
            Ant::Scene::WorldMutationError>;
        switch (state.m_PrepareOutcome)
        {
        case MutationLifecyclePrepareOutcome::ReturnedError:
            return Result::Failure(
                Ant::Scene::WorldMutationError::InvalidArgument);
        case MutationLifecyclePrepareOutcome::NullToken:
            return Result::Success({});
        case MutationLifecyclePrepareOutcome::Throw:
            throw std::runtime_error("compensator preparation failure");
        case MutationLifecyclePrepareOutcome::Success:
            break;
        }
        Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator> token =
            Ant::MakeUnique<MutationLifecycleCompensator>(state);
        return Result::Success(std::move(token));
    }

    class TransactionalMutationActor final
        : public Ant::Scene::Actor
        , public Ant::Scene::IWorldMutationTransactionalLifecycle
    {
    public:
        TransactionalMutationActor(
            std::string name,
            MutationLifecycleState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~TransactionalMutationActor() noexcept override
        {
            ++m_State.m_TargetDestructionCount;
        }

        [[nodiscard]] Ant::Result<
            Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>,
            Ant::Scene::WorldMutationError>
        PrepareCompensator(
            Ant::Scene::SceneLifecycleStage) override
        {
            return PrepareMutationLifecycleCompensator(m_State);
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_State.m_Counter;
            AttemptMutationLifecycleAuthoredSetter(m_State);
            m_State.m_bActivationSawExternal =
                m_State.m_ExternalPublished != nullptr
                && *m_State.m_ExternalPublished;
            SetDebugLabel("blocked activation write");
            if (m_State.m_bThrowOnBegin)
            {
                throw std::runtime_error("transactional begin failure");
            }
        }

        void OnEndPlay() override
        {
            --m_State.m_Counter;
            AttemptMutationLifecycleAuthoredSetter(m_State);
            if (m_State.m_ReferenceToInvalidateOnEnd != nullptr)
            {
                m_State.m_ReferenceToInvalidateOnEnd->m_bExpectedMatches =
                    false;
            }
            if (m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd != nullptr)
            {
                m_State.m_ReflectedReferenceOwnerToInvalidateOnEnd
                    ->m_Reference = {};
            }
            if (m_State.m_bThrowOnEnd)
            {
                throw std::runtime_error("transactional end failure");
            }
        }

    private:
        MutationLifecycleState& m_State;
    };

    class TransactionalMutationComponent final
        : public Ant::Scene::ActorComponent
        , public Ant::Scene::IWorldMutationTransactionalLifecycle
    {
    public:
        explicit TransactionalMutationComponent(
            MutationLifecycleState& state) noexcept
            : m_State(state)
        {
        }

        ~TransactionalMutationComponent() noexcept override
        {
            ++m_State.m_TargetDestructionCount;
        }

        [[nodiscard]] Ant::Result<
            Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>,
            Ant::Scene::WorldMutationError>
        PrepareCompensator(Ant::Scene::SceneLifecycleStage) override
        {
            return PrepareMutationLifecycleCompensator(m_State);
        }

    protected:
        void OnRegister() override
        {
            ++m_State.m_Counter;
            if (m_State.m_ForwardValueCount < m_State.m_ForwardValues.size())
            {
                m_State.m_ForwardValues[m_State.m_ForwardValueCount++] =
                    m_State.m_Counter;
            }
        }

        void OnOwnerBeginPlay() override
        {
            ++m_State.m_Counter;
            if (m_State.m_ForwardValueCount < m_State.m_ForwardValues.size())
            {
                m_State.m_ForwardValues[m_State.m_ForwardValueCount++] =
                    m_State.m_Counter;
            }
            if (m_State.m_bThrowOnComponentBegin)
            {
                throw std::runtime_error("transactional component begin failure");
            }
        }

    private:
        MutationLifecycleState& m_State;
    };

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeTransactionalMutationComponent()
    {
        return Ant::MakeUnique<TransactionalMutationComponent>(
            *g_MutationLifecycleState);
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeTransactionalMutationActor(
        std::string name)
    {
        return Ant::MakeUnique<TransactionalMutationActor>(
            std::move(name),
            *g_MutationLifecycleState);
    }

    class LegacyThrowMutationActor final : public Ant::Scene::Actor
    {
    public:
        LegacyThrowMutationActor(
            std::string name,
            MutationLifecycleState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_State.m_Counter;
            throw std::runtime_error("legacy begin failure");
        }

        void OnEndPlay() override
        {
            // Deliberately does not restore the custom counter.
        }

    private:
        MutationLifecycleState& m_State;
    };

    Ant::UniquePtr<Ant::Scene::Actor> MakeLegacyThrowMutationActor(
        std::string name)
    {
        return Ant::MakeUnique<LegacyThrowMutationActor>(
            std::move(name),
            *g_MutationLifecycleState);
    }

    struct MutationExternalState final
    {
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::SceneObjectId m_NewActorId;
        bool m_bExpected = true;
        bool m_bPublished = false;
        bool m_bRollbackFails = false;
        bool m_bPublishSawNewGraph = false;
        bool m_bRollbackSawOldGraph = false;
        bool m_bMutationReentryAccepted = false;
        int m_ValidateCount = 0;
        int m_PublishCount = 0;
        int m_RollbackCount = 0;
    };

    struct AuthoredSetterPhaseProbe final
    {
        Ant::Scene::Actor* m_Live = nullptr;
        Ant::Scene::Actor* m_Candidate = nullptr;
        std::string m_LiveBaseline;
        std::string m_CandidateBaseline;
        bool m_bChanged = false;
        int m_AttemptCount = 0;
        int m_CaptureCount = 0;
        int m_ValidateCount = 0;
        int m_PublishCount = 0;
        int m_RollbackCount = 0;

        void Attempt() noexcept
        {
            ++m_AttemptCount;
            if (m_Live != nullptr)
            {
                m_Live->SetDebugLabel("forbidden-live-phase-write");
                m_bChanged = m_bChanged
                    || m_Live->GetDebugLabel() != m_LiveBaseline;
            }
            if (m_Candidate != nullptr)
            {
                m_Candidate->SetDebugLabel(
                    "forbidden-candidate-phase-write");
                m_bChanged = m_bChanged
                    || m_Candidate->GetDebugLabel()
                        != m_CandidateBaseline;
            }
        }
    };

    class AuthoredSetterPhaseReferenceSource final
        : public Ant::Scene::IWorldMutationReferenceSource
    {
    public:
        explicit AuthoredSetterPhaseReferenceSource(
            AuthoredSetterPhaseProbe& probe) noexcept
            : m_Probe(probe)
        {
        }

        [[nodiscard]] Ant::Result<
            std::vector<Ant::Scene::WorldMutationReferenceFact>,
            Ant::Scene::WorldMutationError>
        Capture(
            const Ant::Scene::WorldMutationProjectedReferenceView&) const
            override
        {
            ++m_Probe.m_CaptureCount;
            m_Probe.Attempt();
            return Ant::Result<
                std::vector<Ant::Scene::WorldMutationReferenceFact>,
                Ant::Scene::WorldMutationError>::Success(
                    std::vector<Ant::Scene::WorldMutationReferenceFact>(
                        std::size_t{0}));
        }

    private:
        AuthoredSetterPhaseProbe& m_Probe;
    };

    bool ValidateAuthoredSetterPhase(void* context) noexcept
    {
        auto& probe = *static_cast<AuthoredSetterPhaseProbe*>(context);
        ++probe.m_ValidateCount;
        probe.Attempt();
        return true;
    }

    void PublishAuthoredSetterPhase(void* context) noexcept
    {
        auto& probe = *static_cast<AuthoredSetterPhaseProbe*>(context);
        ++probe.m_PublishCount;
        probe.Attempt();
    }

    Ant::Scene::WorldMutationExternalRollbackOutcome
    RollbackAuthoredSetterPhase(void* context) noexcept
    {
        auto& probe = *static_cast<AuthoredSetterPhaseProbe*>(context);
        ++probe.m_RollbackCount;
        probe.Attempt();
        return Ant::Scene::WorldMutationExternalRollbackOutcome::Restored;
    }

    bool ValidateMutationExternal(void* context) noexcept
    {
        auto& state = *static_cast<MutationExternalState*>(context);
        ++state.m_ValidateCount;
        return state.m_bExpected;
    }

    void PublishMutationExternal(void* context) noexcept
    {
        auto& state = *static_cast<MutationExternalState*>(context);
        ++state.m_PublishCount;
        state.m_bPublishSawNewGraph = state.m_World != nullptr
            && state.m_World->GetSceneObjectRegistry()
                .ResolveActor(state.m_NewActorId).IsResolved();
        state.m_bPublished = true;
        auto nested = state.m_World->BeginMutationBatch();
        state.m_bMutationReentryAccepted = nested.HasValue();
    }

    Ant::Scene::WorldMutationExternalRollbackOutcome
    RollbackMutationExternal(void* context) noexcept
    {
        auto& state = *static_cast<MutationExternalState*>(context);
        ++state.m_RollbackCount;
        state.m_bRollbackSawOldGraph = state.m_World != nullptr
            && !state.m_World->GetSceneObjectRegistry()
                .ResolveActor(state.m_NewActorId).IsResolved();
        state.m_bPublished = false;
        return state.m_bRollbackFails
            ? Ant::Scene::WorldMutationExternalRollbackOutcome::Failed
            : Ant::Scene::WorldMutationExternalRollbackOutcome::Restored;
    }

    struct MutationExternalAuthorizationProbe final
    {
        using AuthorizationToken = Ant::Scene::WorldMutationBatchTestAccess::
            ExternalPublicationAuthorizationToken;

        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::World* m_WrongWorld = nullptr;
        std::uint64_t m_Generation = 0;
        std::uint64_t m_AuthorizationIdentity = 0;
        std::optional<AuthorizationToken> m_Token;
        std::optional<AuthorizationToken> m_StaleToken;
        int m_PublishTarget = 0;
        int m_RollbackTarget = 0;
        int m_DeniedTarget = 0;
        bool m_bPublishAuthorized = false;
        bool m_bRollbackAuthorized = false;
        bool m_bWrongWorldDenied = false;
        bool m_bWrongGenerationDenied = false;
        bool m_bWrongOperationDenied = false;
        bool m_bWrongPhaseDenied = false;
        bool m_bWrongDepthDenied = false;
        bool m_bNestedDenied = false;
        bool m_bStaleIdentityDenied = false;
    };

    bool ValidateMutationExternalAuthorization(void*) noexcept
    {
        return true;
    }

    void PublishMutationExternalAuthorization(void* context) noexcept
    {
        using Access = Ant::Scene::WorldMutationBatchTestAccess;
        auto& probe =
            *static_cast<MutationExternalAuthorizationProbe*>(context);
        probe.m_bPublishAuthorized = probe.m_Token.has_value()
            && Access::TryExternalPublicationAction(
                *probe.m_World,
                *probe.m_Token,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_PublishTarget);
        probe.m_bWrongWorldDenied = !Access::TryExternalPublicationAction(
            *probe.m_WrongWorld,
            probe.m_Generation,
            probe.m_AuthorizationIdentity,
            Access::ExternalPublicationOperation::Publish,
            &probe.m_DeniedTarget);
        probe.m_bWrongGenerationDenied =
            !Access::TryExternalPublicationAction(
                *probe.m_World,
                probe.m_Generation + 1,
                probe.m_AuthorizationIdentity,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_DeniedTarget);
        probe.m_bWrongOperationDenied =
            !Access::TryExternalPublicationAction(
                *probe.m_World,
                probe.m_Generation,
                probe.m_AuthorizationIdentity,
                Access::ExternalPublicationOperation::Rollback,
                &probe.m_DeniedTarget);
        probe.m_bWrongPhaseDenied =
            !Access::TryExternalPublicationActionAtWrongPhase(
                *probe.m_World,
                probe.m_Generation,
                probe.m_AuthorizationIdentity,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_DeniedTarget);
        probe.m_bWrongDepthDenied =
            !Access::TryExternalPublicationActionAtDepth(
                *probe.m_World,
                probe.m_Generation,
                probe.m_AuthorizationIdentity,
                Access::ExternalPublicationOperation::Publish,
                2,
                &probe.m_DeniedTarget);
        probe.m_bNestedDenied =
            !Access::TryNestedExternalPublicationAction(
                *probe.m_World,
                probe.m_Generation,
                probe.m_AuthorizationIdentity,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_DeniedTarget);
        if (probe.m_StaleToken.has_value())
        {
            probe.m_bStaleIdentityDenied =
                !Access::TryExternalPublicationAction(
                    *probe.m_World,
                    *probe.m_StaleToken,
                    Access::ExternalPublicationOperation::Publish,
                    &probe.m_DeniedTarget);
        }
    }

    Ant::Scene::WorldMutationExternalRollbackOutcome
    RollbackMutationExternalAuthorization(void* context) noexcept
    {
        using Access = Ant::Scene::WorldMutationBatchTestAccess;
        auto& probe =
            *static_cast<MutationExternalAuthorizationProbe*>(context);
        probe.m_bRollbackAuthorized = probe.m_Token.has_value()
            && Access::TryExternalPublicationAction(
                *probe.m_World,
                *probe.m_Token,
                Access::ExternalPublicationOperation::Rollback,
                &probe.m_RollbackTarget);
        return Ant::Scene::WorldMutationExternalRollbackOutcome::Restored;
    }

    struct CrossWorldAuthorizationProbe final
    {
        using AuthorizationToken = Ant::Scene::WorldMutationBatchTestAccess::
            ExternalPublicationAuthorizationToken;

        Ant::Scene::World* m_LiveWorld = nullptr;
        std::optional<AuthorizationToken> m_RejectedToken;
        std::optional<AuthorizationToken> m_ExpectedToken;
        int m_RejectedTarget = 0;
        int m_ExpectedTarget = 0;
        bool m_bRejected = false;
        bool m_bExpectedAuthorized = false;
    };

    void PublishCrossWorldAuthorization(void* context) noexcept
    {
        using Access = Ant::Scene::WorldMutationBatchTestAccess;
        auto& probe = *static_cast<CrossWorldAuthorizationProbe*>(context);
        probe.m_bRejected = probe.m_RejectedToken.has_value()
            && !Access::TryExternalPublicationAction(
                *probe.m_LiveWorld,
                *probe.m_RejectedToken,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_RejectedTarget);
        probe.m_bExpectedAuthorized = probe.m_ExpectedToken.has_value()
            && Access::TryExternalPublicationAction(
                *probe.m_LiveWorld,
                *probe.m_ExpectedToken,
                Access::ExternalPublicationOperation::Publish,
                &probe.m_ExpectedTarget);
    }

    Ant::Scene::WorldMutationExternalRollbackOutcome
    RollbackCrossWorldAuthorization(void*) noexcept
    {
        return Ant::Scene::WorldMutationExternalRollbackOutcome::Restored;
    }

    class PlacementWorldSlot final
    {
    public:
        ~PlacementWorldSlot()
        {
            Destroy();
        }

        Ant::Scene::World& Construct()
        {
            m_World = std::construct_at(
                reinterpret_cast<Ant::Scene::World*>(m_Storage.data()));
            return *m_World;
        }

        void Destroy() noexcept
        {
            if (m_World != nullptr)
            {
                std::destroy_at(m_World);
                m_World = nullptr;
            }
        }

    private:
        alignas(Ant::Scene::World)
            std::array<std::byte, sizeof(Ant::Scene::World)> m_Storage{};
        Ant::Scene::World* m_World = nullptr;
    };

    template <typename TActor>
    Ant::Reflection::TypeInfo MakeReflectedActorType(
        std::string reflectedTypeName,
        bool bConstructible);

    Ant::Reflection::TypeRegistry
    MakeFrozenRegistryWithTransactionalMutationActor()
    {
        Ant::Reflection::TypeRegistry registry;
        const auto sceneRegistration =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }
        const auto actorRegistration = registry.RegisterType(
            MakeReflectedActorType<TransactionalMutationActor>(
                "TransactionalMutationActor",
                true));
        if (!actorRegistration.m_bSuccess)
        {
            throw std::logic_error(actorRegistration.m_Message);
        }
        const auto legacyRegistration = registry.RegisterType(
            MakeReflectedActorType<LegacyThrowMutationActor>(
                "LegacyThrowMutationActor",
                true));
        if (!legacyRegistration.m_bSuccess)
        {
            throw std::logic_error(legacyRegistration.m_Message);
        }
        Ant::Reflection::TypeInfo componentType(
            Ant::Reflection::TypeId::For<TransactionalMutationComponent>(),
            "TransactionalMutationComponent",
            "Test",
            sizeof(TransactionalMutationComponent));
        componentType.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        componentType.SetConstructible(true);
        const auto componentRegistration =
            Ant::Scene::RegisterSceneComponentReflection(
                registry,
                Ant::Scene::SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(componentType),
                    .m_RuntimeType = std::type_index(
                        typeid(TransactionalMutationComponent)),
                    .m_Factory = &MakeTransactionalMutationComponent,
                });
        if (!componentRegistration.m_bSuccess)
        {
            throw std::logic_error(componentRegistration.m_Message);
        }
        const auto freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeReservationProbingActor(
        std::string)
    {
        ++g_CatalogFactoryInvocationCount;
        g_RestoreFactoryReleaseResult =
            g_RestoreFactoryWorld->ReleaseSceneObjectIdReservation(
                g_RestoreFactoryId);
        throw std::runtime_error("restore factory failure");
    }

    template <typename TActor>
    Ant::Reflection::TypeInfo MakeReflectedActorType(
        std::string reflectedTypeName,
        bool bConstructible = true)
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<TActor>(),
            std::move(reflectedTypeName),
            "Test",
            sizeof(TActor));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        type.SetConstructible(bConstructible);
        return type;
    }

    Ant::Reflection::RegistrationResult RegisterCatalogTestActor(
        Ant::Scene::ActorTypeCatalog& catalog,
        std::string reflectedTypeName = "CatalogTestActor",
        Ant::Scene::ActorFactory factory = &MakeCatalogTestActor)
    {
        return catalog.RegisterType<CatalogTestActor>(
            std::move(reflectedTypeName),
            factory);
    }

    Ant::Reflection::TypeRegistry MakeFrozenRegistryWithCatalogTestActor(
        bool bConstructible = true)
    {
        Ant::Reflection::TypeRegistry registry;
        const auto sceneRegistration = Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }
        const auto actorRegistration = registry.RegisterType(
            MakeReflectedActorType<CatalogTestActor>(
                "CatalogTestActor",
                bConstructible));
        if (!actorRegistration.m_bSuccess)
        {
            throw std::logic_error(actorRegistration.m_Message);
        }
        const auto freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    template <
        typename TValue,
        TValue Task4PropertyActor::* TMember,
        typename Ant::Reflection::PreparedPropertyWriteAccess<
            Task4PropertyActor,
            TValue>::ApplyFn TApply =
                &ApplyTask4Property<TValue, TMember>>
    Ant::Reflection::PropertyInfo MakeTask4AutomaticProperty(
        std::string name,
        Ant::Reflection::PropertyValueType valueType,
        Ant::Reflection::PropertyFlags flags =
            Ant::Reflection::PropertyFlags::Editable
                | Ant::Reflection::PropertyFlags::Serializable,
        Ant::Reflection::PropertyTransactionPolicy policy =
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
        Ant::Reflection::PropertyInfo::ValueDomainValidator domain = {},
        Ant::Reflection::PropertyInfo::ObjectValueValidator object = {},
        std::optional<Ant::Reflection::SceneObjectReferenceMetadata>
            reference = std::nullopt)
    {
        return Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<
            Task4PropertyActor,
            TValue>(
                std::move(name),
                valueType,
                flags,
                policy,
                [](const Task4PropertyActor& actor) -> const TValue&
                {
                    return actor.Read(TMember);
                },
                [](Task4PropertyActor& actor, TValue value)
                {
                    actor.WriteOrdinary(TMember, std::move(value));
                },
                Ant::Reflection::PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    TValue>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = TApply,
                },
                Ant::Reflection::PropertyEditorMetadata{},
                std::move(domain),
                std::move(object),
                std::move(reference));
    }

    Ant::Reflection::TypeRegistry MakeFrozenRegistryWithTask4PropertyActor(
        bool bAlternateFingerprint = false,
        bool bIncludeReferenceMatrix = false,
        bool bIncludeTransactionalMutationActor = false)
    {
        using namespace Ant::Reflection;
        TypeRegistry registry;
        const RegistrationResult sceneRegistration =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }

        TypeInfo actorType = MakeReflectedActorType<Task4PropertyActor>(
            "Task4PropertyActor");
        actorType.AddProperty(MakeTask4AutomaticProperty<
            bool,
            &Task4PropertyActor::m_Bool>("Bool", PropertyValueType::Bool));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::int64_t,
            &Task4PropertyActor::m_Int64>(
                "Int64",
                PropertyValueType::Int64,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const PropertyValue& value)
                {
                    ++Task4PropertyActor::s_DomainValidatorCalls;
                    return value.AsInt64() >= 0
                        ? PropertyValidationResult::Success()
                        : PropertyValidationResult::Failure(
                            "negative int64 rejected");
                },
                [](const void* object, const PropertyValue& value)
                {
                    ++Task4PropertyActor::s_ObjectValidatorCalls;
                    const auto& actor =
                        *static_cast<const Task4PropertyActor*>(object);
                    return static_cast<std::uint64_t>(value.AsInt64())
                            <= actor.m_UInt64
                        ? PropertyValidationResult::Success()
                        : PropertyValidationResult::Failure(
                            "int64 exceeds uint64 limit");
                }));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::uint64_t,
            &Task4PropertyActor::m_UInt64>(
                "UInt64",
                PropertyValueType::UInt64));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            float,
            &Task4PropertyActor::m_Float>("Float", PropertyValueType::Float));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            double,
            &Task4PropertyActor::m_Double>(
                "Double",
                PropertyValueType::Double));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::string,
            &Task4PropertyActor::m_String>(
                "String",
                PropertyValueType::String));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            Ant::Math::Vector2,
            &Task4PropertyActor::m_Vector2>(
                "Vector2",
                PropertyValueType::Vector2));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            Ant::Math::Vector3,
            &Task4PropertyActor::m_Vector3>(
                "Vector3",
                PropertyValueType::Vector3));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            Ant::Math::Quaternion,
            &Task4PropertyActor::m_Quaternion>(
                "Quaternion",
                PropertyValueType::Quaternion));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            Ant::Math::Transform,
            &Task4PropertyActor::m_Transform>(
                "Transform",
                PropertyValueType::Transform));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            Ant::Math::LinearColor,
            &Task4PropertyActor::m_Color>(
                "LinearColor",
                PropertyValueType::LinearColor));

        PropertyInfo assetProperty(
            "AssetReference",
            PropertyValueType::AssetReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const void* object)
            {
                const auto& actor =
                    *static_cast<const Task4PropertyActor*>(object);
                return PropertyAccessResult::Success(
                    PropertyValue::FromAssetReference(actor.m_AssetPath));
            },
            [](void* object, const PropertyValue& value)
            {
                auto& actor = *static_cast<Task4PropertyActor*>(object);
                actor.WriteOrdinary(
                    &Task4PropertyActor::m_AssetPath,
                    value.AsAssetReference().m_Path);
                return PropertyAccessResult::Success();
            },
            PropertyEditorMetadata{});
        actorType.AddProperty(PropertyInfo::WithPreparedWrite<
            Task4PropertyActor,
            std::string>(
                std::move(assetProperty),
                PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    std::string>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = &ApplyTask4Property<
                        std::string,
                        &Task4PropertyActor::m_AssetPath>,
                },
                [](const PropertyValue& value)
                {
                    return value.AsAssetReference().m_Path;
                }));

        PropertyInfo referenceProperty(
            "SceneObjectReference",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const void* object)
            {
                switch (Task4PropertyActor::s_ReferenceGetterMode)
                {
                case 1:
                    return PropertyAccessResult::Failure(
                        "Task4 reference getter failure");
                case 2:
                    throw std::runtime_error(
                        "Task4 reference getter exception");
                case 3:
                    return PropertyAccessResult::Success(
                        PropertyValue::FromString(
                            "Task4 reference getter wrong type"));
                default:
                    break;
                }
                if (Task4PropertyActor::
                        s_bFailNextOwnedReferenceIdentityAllocation)
                {
                    Task4PropertyActor::
                        s_bFailNextOwnedReferenceIdentityAllocation = false;
                    Ant::Memory::
                        InjectTrackerMetadataAllocationFailureForTesting();
                }
                const auto& actor =
                    *static_cast<const Task4PropertyActor*>(object);
                return PropertyAccessResult::Success(
                    PropertyValue::FromSceneObjectReference(
                        actor.m_Reference));
            },
            [](void* object, const PropertyValue& value)
            {
                auto& actor = *static_cast<Task4PropertyActor*>(object);
                actor.WriteOrdinary(
                    &Task4PropertyActor::m_Reference,
                    value.AsSceneObjectReference().m_Id);
                return PropertyAccessResult::Success();
            },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(
                false,
                bIncludeReferenceMatrix
                    ? "Task4PropertyActor"
                    : "Actor"));
        referenceProperty = PropertyInfo::WithPreparedWrite<
            Task4PropertyActor,
            Ant::Scene::SceneObjectId>(
                std::move(referenceProperty),
                PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    Ant::Scene::SceneObjectId>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = &ApplyTask4Property<
                        Ant::Scene::SceneObjectId,
                        &Task4PropertyActor::m_Reference>,
                },
                [](const PropertyValue& value)
                {
                    return value.AsSceneObjectReference().m_Id;
                });
        actorType.AddProperty(
            PropertyInfo::WithSceneObjectReferenceAccess<
                Task4PropertyActor>(
                    std::move(referenceProperty),
                    PreparedSceneObjectReferenceAccessRegistration<
                        Task4PropertyActor>{
                        .m_CaptureAuthorization =
                            &CaptureTask4ReferenceAuthorization,
                        .m_ValidateExpected = &ValidateTask4Reference,
                        .m_ApplyNull = &ApplyTask4ReferenceNull,
                        .m_RestoreExpected = &RestoreTask4Reference,
                    }));

        if (bIncludeReferenceMatrix)
        {
            PropertyInfo requiredReference = MakeTask4AutomaticProperty<
                Ant::Scene::SceneObjectId,
                &Task4PropertyActor::m_RequiredReference>(
                    "RequiredSceneObjectReference",
                    PropertyValueType::SceneObjectReference,
                    PropertyFlags::Editable | PropertyFlags::Serializable,
                    PropertyTransactionPolicy::AutomaticValue,
                    {},
                    {},
                    SceneObjectReferenceMetadata::Actor(
                        true,
                        "Task4PropertyActor"));
            actorType.AddProperty(
                PropertyInfo::WithSceneObjectReferenceAccess<
                    Task4PropertyActor>(
                        std::move(requiredReference),
                        PreparedSceneObjectReferenceAccessRegistration<
                            Task4PropertyActor>{
                            .m_CaptureAuthorization =
                                &CaptureTask4ReferenceAuthorization,
                            .m_ValidateExpected =
                                &ValidateTask4RequiredReference,
                            .m_ApplyNull = nullptr,
                            .m_RestoreExpected = nullptr,
                        }));
        }

        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::int64_t,
            &Task4PropertyActor::m_Normalized,
            &ApplyTask4NormalizedInt64>(
                "Normalized",
                PropertyValueType::Int64));

        PropertyInfo finalGetter(
            "FinalGetter",
            PropertyValueType::Int64,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const void* object)
            {
                Task4PropertyActor::s_FinalGetterOrder =
                    ++Task4PropertyActor::s_FinalPassSequence;
                if (Task4PropertyActor::s_bFinalGetterWrongType)
                {
                    return PropertyAccessResult::Success(
                        PropertyValue::FromString("wrong-final-type"));
                }
                const auto& actor =
                    *static_cast<const Task4PropertyActor*>(object);
                return PropertyAccessResult::Success(
                    PropertyValue::FromInt64(actor.m_FinalGetter));
            },
            [](void* object, const PropertyValue& value)
            {
                auto& actor = *static_cast<Task4PropertyActor*>(object);
                actor.WriteOrdinary(
                    &Task4PropertyActor::m_FinalGetter,
                    value.AsInt64());
                return PropertyAccessResult::Success();
            },
            PropertyEditorMetadata{},
            {},
            [](const void*, const PropertyValue&)
            {
                Task4PropertyActor::s_FinalValidatorOrder =
                    ++Task4PropertyActor::s_FinalPassSequence;
                return PropertyValidationResult::Success();
            });
        actorType.AddProperty(PropertyInfo::WithPreparedWrite<
            Task4PropertyActor,
            std::int64_t>(
                std::move(finalGetter),
                PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    std::int64_t>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = &ApplyTask4Property<
                        std::int64_t,
                        &Task4PropertyActor::m_FinalGetter>,
                },
                [](const PropertyValue& value)
                {
                    return value.AsInt64();
                }));

        PropertyInfo getterMismatch(
            "GetterMismatch",
            PropertyValueType::Int64,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const void* object)
            {
                if (Task4PropertyActor::s_bGetterMismatchWrongType)
                {
                    return PropertyAccessResult::Success(
                        PropertyValue::FromString("mismatched getter"));
                }
                const auto& actor =
                    *static_cast<const Task4PropertyActor*>(object);
                return PropertyAccessResult::Success(
                    PropertyValue::FromInt64(actor.m_FinalGetter));
            },
            [](void* object, const PropertyValue& value)
            {
                auto& actor = *static_cast<Task4PropertyActor*>(object);
                actor.WriteOrdinary(
                    &Task4PropertyActor::m_FinalGetter,
                    value.AsInt64());
                return PropertyAccessResult::Success();
            },
            PropertyEditorMetadata{});
        actorType.AddProperty(PropertyInfo::WithPreparedWrite<
            Task4PropertyActor,
            std::int64_t>(
                std::move(getterMismatch),
                PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    std::int64_t>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = &ApplyTask4Property<
                        std::int64_t,
                        &Task4PropertyActor::m_FinalGetter>,
                },
                [](const PropertyValue& value)
                {
                    return value.AsInt64();
                }));

        PropertyInfo throwingPrepare =
            PropertyInfo::Create<Task4PropertyActor, std::int64_t>(
                "ThrowingPrepare",
                PropertyValueType::Int64,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const Task4PropertyActor& actor)
                {
                    return actor.m_ThrowingPrepare;
                },
                [](Task4PropertyActor& actor, std::int64_t value)
                {
                    actor.WriteOrdinary(
                        &Task4PropertyActor::m_ThrowingPrepare,
                        value);
                },
                PropertyEditorMetadata{});
        actorType.AddProperty(PropertyInfo::WithPreparedWrite<
            Task4PropertyActor,
            std::int64_t>(
                std::move(throwingPrepare),
                PreparedPropertyWriteAccess<
                    Task4PropertyActor,
                    std::int64_t>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply = &ApplyTask4Property<
                        std::int64_t,
                        &Task4PropertyActor::m_ThrowingPrepare>,
                },
                [](const PropertyValue& value)
                {
                    if (Task4PropertyActor::s_bThrowPreparedConverter)
                    {
                        throw std::runtime_error("typed preparer failure");
                    }
                    return value.AsInt64();
                }));

        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::int64_t,
            &Task4PropertyActor::m_CrossFieldLimit>(
                "CrossFieldLimit",
                PropertyValueType::Int64));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::int64_t,
            &Task4PropertyActor::m_CrossFieldValue>(
                "CrossFieldValue",
                PropertyValueType::Int64,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                {},
                [](const void* object, const PropertyValue& value)
                {
                    const auto& actor =
                        *static_cast<const Task4PropertyActor*>(object);
                    return value.AsInt64() <= actor.m_CrossFieldLimit
                        ? PropertyValidationResult::Success()
                        : PropertyValidationResult::Failure(
                            "cross-field limit rejected");
                }));

        actorType.AddProperty(PropertyInfo(
            "ReadOnlyAuthored",
            PropertyValueType::Int64,
            PropertyFlags::Serializable | PropertyFlags::ReadOnly,
            PropertyTransactionPolicy::NotTransactional,
            [](const void*)
            {
                return PropertyAccessResult::Success(
                    PropertyValue::FromInt64(1));
            },
            {},
            PropertyEditorMetadata{}));
        actorType.AddProperty(MakeTask4AutomaticProperty<
            std::int64_t,
            &Task4PropertyActor::m_Int64>(
                "NonAuthored",
                PropertyValueType::Int64,
                PropertyFlags::Editable,
                PropertyTransactionPolicy::NotTransactional));
        if (bAlternateFingerprint)
        {
            actorType.AddProperty(PropertyInfo(
                "FingerprintOnly",
                PropertyValueType::Int64,
                PropertyFlags::ReadOnly,
                PropertyTransactionPolicy::NotTransactional,
                [](const void*)
                {
                    return PropertyAccessResult::Success(
                        PropertyValue::FromInt64(0));
                },
                {},
                PropertyEditorMetadata{}));
        }

        const RegistrationResult registration =
            registry.RegisterType(std::move(actorType));
        if (!registration.m_bSuccess)
        {
            throw std::logic_error(registration.m_Message);
        }
        if (bIncludeReferenceMatrix)
        {
            const RegistrationResult targetRegistration =
                registry.RegisterType(
                    MakeReflectedActorType<CatalogTestActor>(
                        "CatalogTestActor"));
            if (!targetRegistration.m_bSuccess)
            {
                throw std::logic_error(targetRegistration.m_Message);
            }
        }
        if (bIncludeTransactionalMutationActor)
        {
            const RegistrationResult lifecycleRegistration =
                registry.RegisterType(
                    MakeReflectedActorType<TransactionalMutationActor>(
                        "TransactionalMutationActor",
                        true));
            if (!lifecycleRegistration.m_bSuccess)
            {
                throw std::logic_error(lifecycleRegistration.m_Message);
            }
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    int g_CountedPreparedGetterCalls = 0;
    bool g_bThrowCountedPreparedValidation = false;

    struct TwinRegistryCallbackState final
    {
        int m_GetterCalls = 0;
        int m_ValidatorCalls = 0;
    };

    struct TwinReferenceRegistryCallbackState final
    {
        int m_GetterCalls = 0;
        int m_CaptureCalls = 0;
        int m_ValidatorCalls = 0;
    };

    std::array<TwinReferenceRegistryCallbackState, 2>
        g_TwinReferenceCallbacks;
    int g_ForeignReferenceCaptureCalls = 0;

    template <std::size_t TIndex>
    bool CaptureTwinReferenceAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        ++g_TwinReferenceCallbacks[TIndex].m_CaptureCalls;
        return Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
            CaptureAuthorization(
                owner,
                property,
                expectedTarget,
                authorizationIdentity,
                contextStamp);
    }

    bool CaptureForeignReferenceAuthorization(
        const void*,
        const Ant::Reflection::FrozenPropertyIdentity&,
        Ant::Scene::SceneObjectId,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        ++g_ForeignReferenceCaptureCalls;
        authorizationIdentity = 0x4f524549474eULL;
        contextStamp = 0x5354414d50ULL;
        return true;
    }

    Ant::Reflection::TypeRegistry MakeFrozenTwinReferenceRegistry(
        std::size_t callbackIndex,
        bool bForeignCapture = false)
    {
        using namespace Ant::Reflection;
        if (callbackIndex >= g_TwinReferenceCallbacks.size())
        {
            throw std::logic_error("invalid twin reference callback index");
        }
        TypeRegistry registry;
        const RegistrationResult sceneRegistration =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }

        TypeInfo actorType = MakeReflectedActorType<Task4PropertyActor>(
            "Task4PropertyActor");
        PropertyInfo reference =
            PropertyInfo::CreateWithPreparedWrite<
                Task4PropertyActor,
                Ant::Scene::SceneObjectId>(
                    "SceneObjectReference",
                    PropertyValueType::SceneObjectReference,
                    PropertyFlags::Editable | PropertyFlags::Serializable,
                    PropertyTransactionPolicy::AutomaticValue,
                    [callbackIndex](const Task4PropertyActor& actor)
                        -> const Ant::Scene::SceneObjectId&
                    {
                        ++g_TwinReferenceCallbacks[callbackIndex]
                            .m_GetterCalls;
                        return actor.m_Reference;
                    },
                    [](Task4PropertyActor& actor,
                       Ant::Scene::SceneObjectId target)
                    {
                        actor.WriteOrdinary(
                            &Task4PropertyActor::m_Reference,
                            target);
                    },
                    PreparedPropertyWriteAccess<
                        Task4PropertyActor,
                        Ant::Scene::SceneObjectId>{
                        .m_CaptureAuthorization =
                            &Ant::Scene::PreparedAuthoredPropertyAccess::
                                CaptureActorAuthorization,
                        .m_Apply = &ApplyTask4Property<
                            Ant::Scene::SceneObjectId,
                            &Task4PropertyActor::m_Reference>,
                    },
                    PropertyEditorMetadata{},
                    {},
                    [callbackIndex](const void*, const PropertyValue&)
                    {
                        ++g_TwinReferenceCallbacks[callbackIndex]
                            .m_ValidatorCalls;
                        return PropertyValidationResult::Success();
                    },
                    SceneObjectReferenceMetadata::Actor(false, "Actor"));
        using Registration = PreparedSceneObjectReferenceAccessRegistration<
            Task4PropertyActor>;
        Registration access{
            .m_CaptureAuthorization = bForeignCapture
                ? &CaptureForeignReferenceAuthorization
                : callbackIndex == 0
                    ? &CaptureTwinReferenceAuthorization<0>
                    : &CaptureTwinReferenceAuthorization<1>,
            .m_ValidateExpected = &ValidateTask4Reference,
            .m_ApplyNull = &ApplyTask4ReferenceNull,
            .m_RestoreExpected = &RestoreTask4Reference,
        };
        actorType.AddProperty(
            PropertyInfo::WithSceneObjectReferenceAccess<
                Task4PropertyActor>(
                    std::move(reference),
                    access));
        const RegistrationResult actorRegistration =
            registry.RegisterType(std::move(actorType));
        if (!actorRegistration.m_bSuccess)
        {
            throw std::logic_error(actorRegistration.m_Message);
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::Reflection::TypeRegistry MakeFrozenTwinCallbackRegistry(
        TwinRegistryCallbackState& callbacks)
    {
        using namespace Ant::Reflection;
        TypeRegistry registry;
        const RegistrationResult sceneRegistration =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }
        TypeInfo actorType = MakeReflectedActorType<CatalogTestActor>(
            "CatalogTestActor");
        actorType.AddProperty(
            PropertyInfo::CreateWithPreparedWrite<
                CatalogTestActor,
                std::string>(
                "TwinLabel",
                PropertyValueType::String,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [&callbacks](const CatalogTestActor& actor)
                    -> const std::string&
                {
                    ++callbacks.m_GetterCalls;
                    return actor.GetDebugLabel();
                },
                [](CatalogTestActor& actor, const std::string& value)
                {
                    actor.SetDebugLabel(value);
                },
                PreparedPropertyWriteAccess<
                    CatalogTestActor,
                    std::string>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            ApplyActorDebugLabel,
                },
                PropertyEditorMetadata{},
                {},
                [&callbacks](const void*, const PropertyValue&)
                {
                    ++callbacks.m_ValidatorCalls;
                    return PropertyValidationResult::Success();
                }));
        const RegistrationResult registration =
            registry.RegisterType(std::move(actorType));
        if (!registration.m_bSuccess)
        {
            throw std::logic_error(registration.m_Message);
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::Reflection::TypeRegistry
    MakeFrozenRegistryWithCountedPreparedActorProperty()
    {
        Ant::Reflection::TypeRegistry registry;
        const auto sceneRegistration =
            Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }
        Ant::Reflection::TypeInfo actorType =
            MakeReflectedActorType<CatalogTestActor>("CatalogTestActor");
        actorType.AddProperty(
            Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<
                CatalogTestActor,
                std::string>(
                "CountedLabel",
                Ant::Reflection::PropertyValueType::String,
                Ant::Reflection::PropertyFlags::Editable
                    | Ant::Reflection::PropertyFlags::Serializable,
                Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
                [](const CatalogTestActor& actor) -> const std::string&
                {
                    ++g_CountedPreparedGetterCalls;
                    return actor.GetDebugLabel();
                },
                [](CatalogTestActor& actor, const std::string& value)
                {
                    actor.SetDebugLabel(value);
                },
                Ant::Reflection::PreparedPropertyWriteAccess<
                    CatalogTestActor,
                    std::string>{
                    .m_CaptureAuthorization =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            CaptureActorAuthorization,
                    .m_Apply =
                        &Ant::Scene::PreparedAuthoredPropertyAccess::
                            ApplyActorDebugLabel,
                },
                Ant::Reflection::PropertyEditorMetadata{},
                {},
                [](const void*, const Ant::Reflection::PropertyValue&)
                {
                    if (g_bThrowCountedPreparedValidation)
                    {
                        throw std::bad_alloc();
                    }
                    return Ant::Reflection::PropertyValidationResult::Success();
                }));
        const auto actorRegistration =
            registry.RegisterType(std::move(actorType));
        if (!actorRegistration.m_bSuccess)
        {
            throw std::logic_error(actorRegistration.m_Message);
        }
        const auto freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::Reflection::TypeRegistry MakeFrozenRegistryWithCatalogActors()
    {
        Ant::Reflection::TypeRegistry registry;
        const auto sceneRegistration = Ant::Scene::RegisterSceneReflection(registry);
        if (!sceneRegistration.m_bSuccess)
        {
            throw std::logic_error(sceneRegistration.m_Message);
        }
        const auto firstRegistration = registry.RegisterType(
            MakeReflectedActorType<CatalogTestActor>("CatalogTestActor"));
        if (!firstRegistration.m_bSuccess)
        {
            throw std::logic_error(firstRegistration.m_Message);
        }
        const auto secondRegistration = registry.RegisterType(
            MakeReflectedActorType<SecondCatalogActor>("SecondCatalogActor"));
        if (!secondRegistration.m_bSuccess)
        {
            throw std::logic_error(secondRegistration.m_Message);
        }
        const auto freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::logic_error(freeze.m_Message);
        }
        return registry;
    }

    Ant::Scene::SceneObjectId MakeSceneObjectId()
    {
        return Ant::Scene::SceneObjectId::Create(
            Ant::Guid::NewGuid()).GetValue();
    }

    struct ComponentFingerprint final
    {
        Ant::Scene::ComponentHandle m_Handle;
        Ant::Scene::SceneObjectId m_Id;
        std::type_index m_RuntimeType{ typeid(void) };
        bool m_bActive = false;
        Ant::Scene::SceneObjectId m_AttachParentId;
        std::vector<Ant::Scene::SceneObjectId> m_AttachChildIds;

        bool operator==(const ComponentFingerprint&) const = default;
    };

    struct ActorFingerprint final
    {
        Ant::Scene::ActorHandle m_Handle;
        Ant::Scene::SceneObjectId m_Id;
        std::string m_Name;
        std::string m_DebugLabel;
        std::type_index m_RuntimeType{ typeid(void) };
        bool m_bPendingKill = false;
        Ant::Scene::SceneObjectId m_RootId;
        std::vector<ComponentFingerprint> m_Components;

        bool operator==(const ActorFingerprint&) const = default;
    };

    struct WorldFingerprint final
    {
        std::size_t m_ActorCount = 0;
        std::vector<Ant::Scene::SceneObjectId> m_ActorAuthoredOrder;
        std::vector<Ant::Scene::SceneObjectId> m_ComponentAuthoredOrder;
        std::vector<ActorFingerprint> m_Actors;

        bool operator==(const WorldFingerprint&) const = default;
    };

    WorldFingerprint CaptureWorldFingerprint(const Ant::Scene::World& world)
    {
        WorldFingerprint fingerprint{
            .m_ActorCount = world.GetActorCount(),
            .m_ActorAuthoredOrder = world.GetSceneObjectRegistry()
                .GetActorAuthoredOrderSnapshot(),
            .m_ComponentAuthoredOrder = world.GetSceneObjectRegistry()
                .GetComponentAuthoredOrderSnapshot(),
        };

        world.ForEachActor(
            [&](const Ant::Scene::Actor& actor)
            {
                ActorFingerprint actorFingerprint{
                    .m_Handle = actor.GetHandle(),
                    .m_Id = actor.GetSceneObjectId(),
                    .m_Name = actor.GetName(),
                    .m_DebugLabel = actor.GetDebugLabel(),
                    .m_RuntimeType = std::type_index(typeid(actor)),
                    .m_bPendingKill = actor.IsPendingKill(),
                    .m_RootId = actor.GetRootComponent() != nullptr
                        ? actor.GetRootComponent()->GetSceneObjectId()
                        : Ant::Scene::SceneObjectId{},
                };
                actor.ForEachComponent(
                    [&](const Ant::Scene::ActorComponent& component)
                    {
                        ComponentFingerprint componentFingerprint{
                            .m_Handle = component.GetHandle(),
                            .m_Id = component.GetSceneObjectId(),
                            .m_RuntimeType = std::type_index(typeid(component)),
                            .m_bActive = component.IsActive(),
                        };
                        if (const auto* sceneComponent =
                                dynamic_cast<const Ant::Scene::SceneComponent*>(
                                    &component))
                        {
                            if (const Ant::Scene::SceneComponent* parent =
                                    sceneComponent->GetAttachParent())
                            {
                                componentFingerprint.m_AttachParentId =
                                    parent->GetSceneObjectId();
                            }
                            for (std::size_t childIndex = 0;
                                 childIndex < sceneComponent->GetAttachChildCount();
                                 ++childIndex)
                            {
                                componentFingerprint.m_AttachChildIds.push_back(
                                    sceneComponent->GetAttachChild(childIndex)
                                        ->GetSceneObjectId());
                            }
                        }
                        actorFingerprint.m_Components.push_back(
                            std::move(componentFingerprint));
                    });
                fingerprint.m_Actors.push_back(std::move(actorFingerprint));
            });

        return fingerprint;
    }

    struct PreparedReplacementGraphFixture final
    {
        PreparedReplacementGraphFixture()
            : m_Staging(Ant::Scene::WorldLifecycleMode::Deferred)
        {
            m_FirstHandle = m_Staging.SpawnActor("First");
            m_First = m_Staging.ResolveActor(m_FirstHandle);
            if (m_First == nullptr)
            {
                throw std::logic_error("failed to create first staging actor");
            }
            m_FirstRoot = &m_First->AddComponent<Ant::Scene::SceneComponent>();
            m_FirstChild = &m_First->AddComponent<Ant::Scene::SceneComponent>();
            m_FirstChild->AttachTo(*m_FirstRoot);

            m_SecondHandle = m_Staging.SpawnActor("Second");
            m_Second = m_Staging.ResolveActor(m_SecondHandle);
            if (m_Second == nullptr)
            {
                throw std::logic_error("failed to create second staging actor");
            }
            m_SecondRoot = &m_Second->AddComponent<Ant::Scene::SceneComponent>();
        }

        Ant::Scene::World m_Destination;
        Ant::Scene::World m_Staging;
        Ant::Scene::ActorHandle m_FirstHandle;
        Ant::Scene::ActorHandle m_SecondHandle;
        Ant::Scene::Actor* m_First = nullptr;
        Ant::Scene::Actor* m_Second = nullptr;
        Ant::Scene::SceneComponent* m_FirstRoot = nullptr;
        Ant::Scene::SceneComponent* m_FirstChild = nullptr;
        Ant::Scene::SceneComponent* m_SecondRoot = nullptr;
    };

    template <typename TRepair>
    void CheckPreparedReplacementFailureIsAtomic(
        PreparedReplacementGraphFixture& fixture,
        Ant::Scene::WorldReplacementPrepareError expectedError,
        TRepair&& repair)
    {
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(fixture.m_Destination);
        const WorldFingerprint stagingBefore =
            CaptureWorldFingerprint(fixture.m_Staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(fixture.m_Destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(fixture.m_Staging);
        const std::uint64_t destinationRevision =
            fixture.m_Destination.GetMutationRevision();
        const std::uint64_t stagingRevision =
            fixture.m_Staging.GetMutationRevision();

        auto preparation = fixture.m_Destination.PrepareReplacement(
            std::move(fixture.m_Staging));

        if (preparation.HasValue())
        {
            repair();
            FAIL_CHECK("invalid staging graph was prepared successfully");
            return;
        }

        CHECK(preparation.GetError() == expectedError);
        CHECK(CaptureWorldFingerprint(fixture.m_Destination)
            == destinationBefore);
        CHECK(CaptureWorldFingerprint(fixture.m_Staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(fixture.m_Destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(fixture.m_Staging)
            == stagingInternalBefore);
        CHECK(fixture.m_Destination.GetMutationRevision()
            == destinationRevision);
        CHECK(fixture.m_Staging.GetMutationRevision() == stagingRevision);

        repair();
        Ant::Scene::ActorHandle mutableProbe;
        CHECK_NOTHROW(
            mutableProbe = fixture.m_Staging.SpawnActor("Still Mutable"));
        CHECK(mutableProbe.IsValid());
    }

    void CheckFailedTypedRestoreIsAtomic(
        Ant::Scene::ActorFactory factory,
        std::string_view requestedTypeName,
        bool bExpectThrow)
    {
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            factory).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));

        const Ant::Scene::SceneObjectId id = MakeSceneObjectId();
        const Ant::Scene::ActorHandle original =
            world.SpawnActorWithId("Original", id);
        REQUIRE(original.IsValid());
        REQUIRE(world.ReserveSceneObjectId(id));
        REQUIRE(world.DestroyActor(original));
        world.ProcessPendingDestroy();
        REQUIRE(world.IsSceneObjectIdReserved(id));

        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();
        Ant::Scene::ActorHandle restored;
        bool bThrew = false;
        try
        {
            restored = world.RestoreActorByType(
                requestedTypeName,
                "Requested",
                id);
        }
        catch (const std::runtime_error&)
        {
            bThrew = true;
        }

        CHECK(bThrew == bExpectThrow);
        CHECK_FALSE(restored.IsValid());
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revisionBefore);
        CHECK(world.IsSceneObjectIdReserved(id));
    }

    void CheckFailedTypedCreateAndLoadAreAtomic(
        Ant::Scene::ActorFactory factory,
        std::string_view requestedTypeName,
        bool bExpectThrow)
    {
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            factory).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        REQUIRE(world.SpawnActor("Existing").IsValid());

        const WorldFingerprint createBefore = CaptureWorldFingerprint(world);
        const std::uint64_t createRevision = world.GetMutationRevision();
        Ant::Scene::ActorHandle created;
        bool bCreateThrew = false;
        try
        {
            created = world.SpawnActorByType(
                requestedTypeName,
                "Requested Create");
        }
        catch (const std::runtime_error&)
        {
            bCreateThrew = true;
        }
        CHECK(bCreateThrew == bExpectThrow);
        CHECK_FALSE(created.IsValid());
        CHECK(CaptureWorldFingerprint(world) == createBefore);
        CHECK(world.GetMutationRevision() == createRevision);

        const WorldFingerprint loadBefore = CaptureWorldFingerprint(world);
        const std::uint64_t loadRevision = world.GetMutationRevision();
        Ant::Scene::ActorHandle loaded;
        bool bLoadThrew = false;
        try
        {
            loaded = world.SpawnActorByTypeWithId(
                requestedTypeName,
                "Requested Load",
                MakeSceneObjectId());
        }
        catch (const std::runtime_error&)
        {
            bLoadThrew = true;
        }
        CHECK(bLoadThrew == bExpectThrow);
        CHECK_FALSE(loaded.IsValid());
        CHECK(CaptureWorldFingerprint(world) == loadBefore);
        CHECK(world.GetMutationRevision() == loadRevision);
    }

    static_assert(!std::is_copy_constructible_v<Ant::Scene::ActorTypeCatalog>);
    static_assert(!std::is_copy_assignable_v<Ant::Scene::ActorTypeCatalog>);
    static_assert(!std::is_move_constructible_v<Ant::Scene::ActorTypeCatalog>);
    static_assert(!std::is_move_assignable_v<Ant::Scene::ActorTypeCatalog>);
    static_assert(!std::is_default_constructible_v<Ant::Scene::ActorTypeDescriptor>);
    static_assert(!std::is_aggregate_v<Ant::Scene::ActorTypeDescriptor>);

    template <typename TActor>
    concept CatalogRegisterableActor = requires(
        Ant::Scene::ActorTypeCatalog& catalog,
        std::string reflectedTypeName,
        Ant::Scene::ActorFactory factory)
    {
        catalog.template RegisterType<TActor>(
            std::move(reflectedTypeName),
            factory);
    };

    static_assert(CatalogRegisterableActor<CatalogTestActor>);
    static_assert(!CatalogRegisterableActor<void>);
    static_assert(!CatalogRegisterableActor<int>);
    static_assert(noexcept(std::declval<const Ant::Scene::ActorTypeCatalog&>()
        .GetReflectedTypeName(std::declval<const Ant::Scene::Actor&>())));
    static_assert(noexcept(std::declval<const Ant::Scene::ActorTypeCatalog&>()
        .IsCompatibleWith(std::declval<const Ant::Reflection::TypeRegistry&>())));
    static_assert(!std::is_copy_constructible_v<
        Ant::Scene::PreparedWorldReplacement>);
    static_assert(!std::is_copy_assignable_v<
        Ant::Scene::PreparedWorldReplacement>);
    static_assert(std::is_nothrow_move_constructible_v<
        Ant::Scene::PreparedWorldReplacement>);
    static_assert(std::is_nothrow_move_assignable_v<
        Ant::Scene::PreparedWorldReplacement>);
    static_assert(!std::is_copy_constructible_v<
        Ant::Scene::WorldReplacementCommitPermit>);
    static_assert(!std::is_copy_assignable_v<
        Ant::Scene::WorldReplacementCommitPermit>);
    static_assert(std::is_nothrow_move_constructible_v<
        Ant::Scene::WorldReplacementCommitPermit>);
    static_assert(std::is_nothrow_move_assignable_v<
        Ant::Scene::WorldReplacementCommitPermit>);
    static_assert(noexcept(std::declval<Ant::Scene::World&>()
        .PrepareReplacement(std::declval<Ant::Scene::World&&>())));
    static_assert(noexcept(std::declval<Ant::Scene::World&>()
        .PreflightPreparedReplacement(
            std::declval<Ant::Scene::PreparedWorldReplacement&&>())));
    static_assert(noexcept(std::declval<Ant::Scene::World&>()
        .CommitPreparedReplacement(
            std::declval<Ant::Scene::WorldReplacementCommitPermit&&>(),
            Ant::Scene::WorldReplacementPublicationHook::NoOp())));
    static_assert(noexcept(std::declval<Ant::Scene::World&>()
        .CommitPreparedReplacement(
            std::declval<Ant::Scene::PreparedWorldReplacement&&>())));
}

TEST_CASE(
    "World replacement NoOp publication hook is a real noexcept capability",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    const Ant::Scene::WorldReplacementPublicationHook publication =
        Ant::Scene::WorldReplacementPublicationHook::NoOp();

    REQUIRE(publication.IsValid());
    REQUIRE(publication.m_Invoke != nullptr);
    static_assert(noexcept(publication.m_Invoke(publication.m_Context)));
    CHECK_NOTHROW(publication.m_Invoke(nullptr));
}

TEST_CASE(
    "Prepared World replacement preflight rejects a stale destination atomically",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    CatalogTestActor::s_DestructionCount = 0;

    Ant::Scene::World destination;
    REQUIRE(destination.SpawnActor("Existing").IsValid());
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor<CatalogTestActor>("Candidate").IsValid());

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement prepared(
        std::move(preparation.GetValue()));
    REQUIRE(prepared.IsPrepared());
    CHECK(CatalogTestActor::s_DestructionCount == 0);

    REQUIRE(destination.SpawnActor("Mutation after prepare").IsValid());
    const WorldFingerprint commitEntry =
        CaptureWorldFingerprint(destination);
    const auto commitEntryInternal =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination);
    const std::uint64_t commitEntryRevision =
        destination.GetMutationRevision();

    auto preflight =
        destination.PreflightPreparedReplacement(std::move(prepared));

    REQUIRE_FALSE(preflight.HasValue());
    CHECK(preflight.GetError()
        == Ant::Scene::WorldReplacementCommitStatus::StaleDestination);
    CHECK_FALSE(prepared.IsPrepared());
    CHECK(CatalogTestActor::s_DestructionCount == 1);
    CHECK(CaptureWorldFingerprint(destination) == commitEntry);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(destination) == commitEntryInternal);
    CHECK(destination.GetMutationRevision() == commitEntryRevision);
    CHECK(destination.GetActorCount() == 2);
}

TEST_CASE(
    "Prepared World replacement rejection projections are one-shot and preserve owned receipts",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementCommitStatus;

    SECTION("wrong destination projects the same owned rejection")
    {
        Ant::Scene::World boundDestination;
        Ant::Scene::World callDestination;
        Ant::Scene::World enumStaging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(enumStaging.SpawnActor("Enum Candidate").IsValid());
        auto enumPreparation = boundDestination.PrepareReplacement(
            std::move(enumStaging));
        REQUIRE(enumPreparation.HasValue());
        Ant::Scene::PreparedWorldReplacement enumPrepared(
            std::move(enumPreparation.GetValue()));

        auto preflight = callDestination.PreflightPreparedReplacement(
            std::move(enumPrepared));

        REQUIRE_FALSE(preflight.HasValue());
        CHECK(preflight.GetError()
            == WorldReplacementCommitStatus::WrongDestination);
        CHECK_FALSE(enumPrepared.IsPrepared());

        const Ant::Scene::WorldReplacementResult repeated =
            callDestination.CommitPreparedReplacement(
                std::move(enumPrepared));
        CHECK(repeated.m_Status
            == WorldReplacementCommitStatus::InvalidOrConsumedToken);
        CHECK_FALSE(repeated.m_bPublished);
        CHECK(repeated.m_ErrorMessage.empty());

        Ant::Scene::World receiptStaging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(receiptStaging.SpawnActor("Receipt Candidate").IsValid());
        auto receiptPreparation = boundDestination.PrepareReplacement(
            std::move(receiptStaging));
        REQUIRE(receiptPreparation.HasValue());

        const Ant::Scene::WorldReplacementResult receipt =
            callDestination.CommitPreparedReplacement(
                std::move(receiptPreparation.GetValue()));

        CHECK(receipt.m_Status
            == WorldReplacementCommitStatus::WrongDestination);
        CHECK_FALSE(receipt.m_bPublished);
        CHECK(receipt.m_ErrorMessage
            == "prepared World replacement belongs to a different destination");
        CHECK(receipt.m_PublishedMutationRevision == 0);
        CHECK_FALSE(receipt.m_bAuthoredMutationDuringActivation);
    }

    SECTION("service changes classify before their revision edge")
    {
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);

        Ant::Scene::World destination;
        destination.SetTypeRegistry(&registry);
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&registry);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());

        destination.SetTypeRegistry(nullptr);
        const Ant::Scene::WorldReplacementResult receipt =
            destination.CommitPreparedReplacement(
                std::move(preparation.GetValue()));

        CHECK(receipt.m_Status
            == WorldReplacementCommitStatus::TypeSystemChanged);
        CHECK_FALSE(receipt.m_bPublished);
        CHECK(receipt.m_ErrorMessage
            == "prepared World replacement type services changed");
        CHECK(receipt.m_PublishedMutationRevision == 0);
        CHECK_FALSE(receipt.m_bAuthoredMutationDuringActivation);
    }

    SECTION("a valid stale State retains its prebuilt receipt")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        REQUIRE(destination.SpawnActor("Mutation").IsValid());

        const Ant::Scene::WorldReplacementResult receipt =
            destination.CommitPreparedReplacement(
                std::move(preparation.GetValue()));

        CHECK(receipt.m_Status
            == WorldReplacementCommitStatus::StaleDestination);
        CHECK_FALSE(receipt.m_bPublished);
        CHECK(receipt.m_ErrorMessage
            == "prepared World replacement destination is stale");
        CHECK(receipt.m_PublishedMutationRevision == 0);
        CHECK_FALSE(receipt.m_bAuthoredMutationDuringActivation);
    }
}

TEST_CASE(
    "Rejected prepared State destruction suppresses reentry on bound and receiving Worlds",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    Ant::Scene::World boundDestination;
    REQUIRE(boundDestination.SpawnActor("Bound Existing").IsValid());
    Ant::Scene::World callReceiver;
    REQUIRE(callReceiver.SpawnActor("Receiver Existing").IsValid());

    DiscardReentryState state{
        .m_BoundDestination = &boundDestination,
        .m_CallReceiver = &callReceiver,
    };
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor<DiscardReentryActor>(
        "Candidate",
        state).IsValid());
    auto preparation = boundDestination.PrepareReplacement(
        std::move(staging));
    REQUIRE(preparation.HasValue());

    const WorldFingerprint boundEntry =
        CaptureWorldFingerprint(boundDestination);
    const WorldFingerprint receiverEntry =
        CaptureWorldFingerprint(callReceiver);
    const auto boundInternalEntry =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(boundDestination);
    const auto receiverInternalEntry =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(callReceiver);

    auto preflight = callReceiver.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));

    REQUIRE_FALSE(preflight.HasValue());
    CHECK(preflight.GetError()
        == Ant::Scene::WorldReplacementCommitStatus::WrongDestination);
    CHECK(state.m_DestructionCount == 1);
    CHECK_FALSE(state.m_bBoundMutationAccepted);
    CHECK_FALSE(state.m_bReceiverMutationAccepted);
    CHECK(CaptureWorldFingerprint(boundDestination) == boundEntry);
    CHECK(CaptureWorldFingerprint(callReceiver) == receiverEntry);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(boundDestination)
        == boundInternalEntry);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(callReceiver)
        == receiverInternalEntry);

    CHECK(boundDestination.SpawnActor("Bound restored").IsValid());
    CHECK(callReceiver.SpawnActor("Receiver restored").IsValid());
}

TEST_CASE(
    "Prepare rejects source construction and destination destruction operation windows",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementPrepareError;

    SECTION("source Actor construction")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        PrepareDuringOperationState state{
            .m_Destination = &destination,
            .m_Source = &staging,
        };

        const Ant::Scene::ActorHandle spawned =
            staging.SpawnActor<PrepareFromActorConstructor>(
                "Constructor reentry",
                state);

        REQUIRE(spawned.IsValid());
        CHECK(state.m_AttemptCount == 1);
        CHECK_FALSE(state.m_bUnexpectedSuccess);
        CHECK(state.m_Error
            == WorldReplacementPrepareError::SourceOperationInProgress);
        CHECK(staging.ResolveActor(spawned) != nullptr);
        CHECK(staging.GetActorCount() == 1);
        CHECK(destination.GetActorCount() == 0);
    }

    SECTION("destination pending-destroy Actor destruction")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        PrepareDuringOperationState state{
            .m_Destination = &destination,
            .m_Source = &staging,
        };
        const Ant::Scene::ActorHandle doomed =
            destination.SpawnActor<PrepareFromActorDestructor>(
                "Destructor reentry",
                state);
        REQUIRE(doomed.IsValid());
        const std::uint64_t beforeDestroyRevision =
            destination.GetMutationRevision();

        REQUIRE(destination.DestroyActor(doomed));
        destination.ProcessPendingDestroy();

        CHECK(state.m_AttemptCount == 1);
        CHECK_FALSE(state.m_bUnexpectedSuccess);
        CHECK(state.m_Error
            == WorldReplacementPrepareError::DestinationOperationInProgress);
        CHECK(destination.GetActorCount() == 0);
        CHECK(destination.GetMutationRevision() == beforeDestroyRevision + 1);
        CHECK(staging.GetActorCount() == 1);
        CHECK(staging.SpawnActor("Source restored").IsValid());
    }

    SECTION("source Actor construction compatibility message")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        PrepareDuringOperationState state{
            .m_Destination = &destination,
            .m_Source = &staging,
            .m_bUseCompatibilityWrapper = true,
        };

        const Ant::Scene::ActorHandle spawned =
            staging.SpawnActor<PrepareFromActorConstructor>(
                "Compatibility constructor reentry",
                state);

        REQUIRE(spawned.IsValid());
        CHECK(state.m_AttemptCount == 1);
        CHECK_FALSE(state.m_bUnexpectedSuccess);
        CHECK(state.m_CompatibilityError
            == "replacement World operation is already in progress");
        CHECK(staging.ResolveActor(spawned) != nullptr);
        CHECK(destination.GetActorCount() == 0);
    }

    SECTION("destination Actor destruction compatibility message")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        PrepareDuringOperationState state{
            .m_Destination = &destination,
            .m_Source = &staging,
            .m_bUseCompatibilityWrapper = true,
        };
        const Ant::Scene::ActorHandle doomed =
            destination.SpawnActor<PrepareFromActorDestructor>(
                "Compatibility destructor reentry",
                state);
        REQUIRE(doomed.IsValid());

        REQUIRE(destination.DestroyActor(doomed));
        destination.ProcessPendingDestroy();

        CHECK(state.m_AttemptCount == 1);
        CHECK_FALSE(state.m_bUnexpectedSuccess);
        CHECK(state.m_CompatibilityError
            == "destination World operation is already in progress");
        CHECK(destination.GetActorCount() == 0);
        CHECK(staging.GetActorCount() == 1);
    }
}

TEST_CASE(
    "ReplaceContents maps validated preparation failures to its generic legacy receipt",
    "[Scene][Authoring][PreparedReplacement][Commit][Compatibility]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Scene::World destination;
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle candidateHandle =
        staging.SpawnActor("Candidate");
    Ant::Scene::Actor* candidate = staging.ResolveActor(candidateHandle);
    REQUIRE(candidate != nullptr);
    const Ant::Scene::SceneObjectId candidateId =
        candidate->GetSceneObjectId();
    Access::SetActorId(*candidate, {});

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));

    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_Status
        == Ant::Scene::WorldReplacementCommitStatus::InvalidOrConsumedToken);
    CHECK(result.m_ErrorMessage == "world replacement preparation failed");
    CHECK(destination.GetActorCount() == 0);
    CHECK(staging.GetActorCount() == 1);

    Access::SetActorId(*candidate, candidateId);
    CHECK(staging.SpawnActor("Still mutable").IsValid());
}

TEST_CASE(
    "Public callback and component lifetime boundaries keep replacement preflight busy",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementCommitStatus;

    SECTION("component constructor")
    {
        Ant::Scene::World destination;
        Ant::Scene::Actor* owner = destination.ResolveActor(
            destination.SpawnActor("Owner"));
        REQUIRE(owner != nullptr);
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        std::optional<Ant::Scene::PreparedWorldReplacement> prepared;
        prepared.emplace(std::move(preparation.GetValue()));
        PreflightDuringOperationState state{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };

        owner->AddComponent<PreflightFromComponentConstructor>(state);

        CHECK(state.m_AttemptCount == 1);
        CHECK(state.m_ObservedOperationDepth > 0);
        CHECK(state.m_Status == WorldReplacementCommitStatus::DestinationBusy);
        CHECK(owner->GetComponentCount() == 1);
    }

    SECTION("component removal destructor")
    {
        Ant::Scene::World destination;
        Ant::Scene::Actor* owner = destination.ResolveActor(
            destination.SpawnActor("Owner"));
        REQUIRE(owner != nullptr);
        std::optional<Ant::Scene::PreparedWorldReplacement> prepared;
        PreflightDuringOperationState state{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        auto& doomed = owner->AddComponent<
            PreflightFromComponentDestructor>(state);
        const Ant::Scene::ComponentHandle doomedHandle = doomed.GetHandle();
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        prepared.emplace(std::move(preparation.GetValue()));

        REQUIRE(owner->RemoveComponent(doomedHandle));

        CHECK(state.m_AttemptCount == 1);
        CHECK(state.m_ObservedOperationDepth > 0);
        CHECK(state.m_Status == WorldReplacementCommitStatus::DestinationBusy);
        CHECK(owner->GetComponentCount() == 0);
    }

    SECTION("rejected by-value RestoreComponent parameter destruction")
    {
        Ant::Scene::World destination;
        Ant::Scene::Actor* owner = destination.ResolveActor(
            destination.SpawnActor("Owner"));
        REQUIRE(owner != nullptr);
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        std::optional<Ant::Scene::PreparedWorldReplacement> prepared;
        prepared.emplace(std::move(preparation.GetValue()));
        PreflightDuringOperationState state{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };
        Ant::UniquePtr<Ant::Scene::ActorComponent> rejected =
            Ant::MakeUnique<PreflightFromComponentDestructor>(state);

        CHECK(owner->RestoreComponent(std::move(rejected), {}) == nullptr);

        CHECK(state.m_AttemptCount == 1);
        CHECK(state.m_ObservedOperationDepth > 0);
        CHECK(state.m_Status == WorldReplacementCommitStatus::DestinationBusy);
        CHECK(owner->GetComponentCount() == 0);
    }

    SECTION("World actor visitor")
    {
        Ant::Scene::World destination;
        REQUIRE(destination.SpawnActor("Existing").IsValid());
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        std::optional<Ant::Scene::PreparedWorldReplacement> prepared;
        prepared.emplace(std::move(preparation.GetValue()));
        PreflightDuringOperationState state{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };

        destination.ForEachActor(
            [&](const Ant::Scene::Actor&) { state.Attempt(); });

        CHECK(state.m_AttemptCount == 1);
        CHECK(state.m_ObservedOperationDepth > 0);
        CHECK(state.m_Status == WorldReplacementCommitStatus::DestinationBusy);
        CHECK(destination.GetActorCount() == 1);
    }

    SECTION("Actor component visitor")
    {
        Ant::Scene::World destination;
        Ant::Scene::Actor* owner = destination.ResolveActor(
            destination.SpawnActor("Owner"));
        REQUIRE(owner != nullptr);
        owner->AddComponent<Ant::Scene::ActorComponent>();
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        std::optional<Ant::Scene::PreparedWorldReplacement> prepared;
        prepared.emplace(std::move(preparation.GetValue()));
        PreflightDuringOperationState state{
            .m_Destination = &destination,
            .m_Prepared = &prepared,
        };

        owner->ForEachComponent(
            [&](Ant::Scene::ActorComponent&) { state.Attempt(); });

        CHECK(state.m_AttemptCount == 1);
        CHECK(state.m_ObservedOperationDepth > 0);
        CHECK(state.m_Status == WorldReplacementCommitStatus::DestinationBusy);
        CHECK(owner->GetComponentCount() == 1);
    }
}

TEST_CASE(
    "World replacement permit arms the full public gate and Abort releases it exactly once",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementCommitStatus;
    CatalogTestActor::s_DestructionCount = 0;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World destination;
    const Ant::Scene::ActorHandle existing =
        destination.SpawnActor("Existing");
    REQUIRE(existing.IsValid());
    Ant::Scene::Actor* existingActor = destination.ResolveActor(existing);
    REQUIRE(existingActor != nullptr);
    existingActor->AddComponent<Ant::Scene::ActorComponent>();

    Ant::Scene::World firstStaging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(firstStaging.SpawnActor<CatalogTestActor>("First Candidate")
        .IsValid());
    auto firstPreparation = destination.PrepareReplacement(
        std::move(firstStaging));
    REQUIRE(firstPreparation.HasValue());

    Ant::Scene::World secondStaging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(secondStaging.SpawnActor<CatalogTestActor>("Second Candidate")
        .IsValid());
    auto secondPreparation = destination.PrepareReplacement(
        std::move(secondStaging));
    REQUIRE(secondPreparation.HasValue());

    auto firstPreflight = destination.PreflightPreparedReplacement(
        std::move(firstPreparation.GetValue()));

    REQUIRE(firstPreflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(
        std::move(firstPreflight.GetValue()));
    REQUIRE(permit.IsArmed());
    CHECK(CatalogTestActor::s_DestructionCount == 0);

    auto secondPreflight = destination.PreflightPreparedReplacement(
        std::move(secondPreparation.GetValue()));
    REQUIRE_FALSE(secondPreflight.HasValue());
    CHECK(secondPreflight.GetError()
        == WorldReplacementCommitStatus::DestinationBusy);
    CHECK(CatalogTestActor::s_DestructionCount == 1);

    const auto armedFingerprint =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination);
    CHECK_THROWS_AS(destination.SpawnActor("Blocked"), std::logic_error);
    CHECK_FALSE(destination.DestroyActor(existing));
    CHECK(destination.ResolveActor(existing) == nullptr);
    CHECK(static_cast<const Ant::Scene::World&>(destination)
        .ResolveActor(existing) != nullptr);
    CHECK_FALSE(destination.ReserveSceneObjectId(
        Ant::Scene::SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue()));
    destination.SetTypeRegistry(&registry);
    CHECK(destination.GetTypeRegistry() == nullptr);
    destination.BeginPlay();
    destination.Tick(1.0 / 60.0);
    destination.EndPlay();
    destination.ProcessPendingDestroy();
    destination.EndFrame();
    std::size_t actorVisitorCount = 0;
    destination.ForEachActor(
        [&](const Ant::Scene::Actor&) { ++actorVisitorCount; });
    CHECK(actorVisitorCount == 0);
    std::size_t componentVisitorCount = 0;
    existingActor->ForEachComponent(
        [&](const Ant::Scene::ActorComponent&)
        {
            ++componentVisitorCount;
        });
    CHECK(componentVisitorCount == 0);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(destination) == armedFingerprint);

    Ant::Scene::WorldReplacementCommitPermit moved(std::move(permit));
    CHECK_FALSE(permit.IsArmed());
    REQUIRE(moved.IsArmed());
    moved.Abort();
    CHECK_FALSE(moved.IsArmed());
    moved.Abort();
    CHECK(CatalogTestActor::s_DestructionCount == 2);

    CHECK(destination.ResolveActor(existing) == existingActor);
    CHECK(destination.SpawnActor("Unblocked").IsValid());
    destination.SetTypeRegistry(&registry);
    CHECK(destination.GetTypeRegistry() == &registry);
}

TEST_CASE(
    "World replacement permit identity wraps skips zero and move assignment aborts the old gate",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Scene::World wrappedDestination;
    Ant::Scene::World wrappedStaging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(wrappedStaging.SpawnActor("Wrapped Candidate").IsValid());
    auto wrappedPreparation = wrappedDestination.PrepareReplacement(
        std::move(wrappedStaging));
    REQUIRE(wrappedPreparation.HasValue());
    Access::SetNextReplacementPermitId(
        wrappedDestination,
        std::numeric_limits<std::uint64_t>::max());

    auto wrappedPreflight = wrappedDestination.PreflightPreparedReplacement(
        std::move(wrappedPreparation.GetValue()));

    REQUIRE(wrappedPreflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit wrappedPermit(
        std::move(wrappedPreflight.GetValue()));
    REQUIRE(wrappedPermit.IsArmed());
    CHECK(Access::GetActiveReplacementPermitId(wrappedDestination) == 1);
    CHECK_FALSE(Access::TryReleaseReplacementPermitGate(
        wrappedDestination,
        2));
    CHECK(Access::GetActiveReplacementPermitId(wrappedDestination) == 1);
    REQUIRE(Access::TryReleaseReplacementPermitGate(
        wrappedDestination,
        1));
    CHECK_FALSE(wrappedPermit.IsArmed());
    wrappedPermit.Abort();
    CHECK(Access::GetActiveReplacementPermitId(wrappedDestination) == 0);

    CatalogTestActor::s_DestructionCount = 0;
    Ant::Scene::World firstDestination;
    Ant::Scene::World firstStaging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(firstStaging.SpawnActor<CatalogTestActor>("First").IsValid());
    auto firstPreparation = firstDestination.PrepareReplacement(
        std::move(firstStaging));
    REQUIRE(firstPreparation.HasValue());
    auto firstPreflight = firstDestination.PreflightPreparedReplacement(
        std::move(firstPreparation.GetValue()));
    REQUIRE(firstPreflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit firstPermit(
        std::move(firstPreflight.GetValue()));

    Ant::Scene::World secondDestination;
    Ant::Scene::World secondStaging(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(secondStaging.SpawnActor<CatalogTestActor>("Second").IsValid());
    auto secondPreparation = secondDestination.PrepareReplacement(
        std::move(secondStaging));
    REQUIRE(secondPreparation.HasValue());
    auto secondPreflight = secondDestination.PreflightPreparedReplacement(
        std::move(secondPreparation.GetValue()));
    REQUIRE(secondPreflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit secondPermit(
        std::move(secondPreflight.GetValue()));

    firstPermit = std::move(secondPermit);

    CHECK(CatalogTestActor::s_DestructionCount == 1);
    CHECK(firstDestination.SpawnActor("First gate released").IsValid());
    CHECK_THROWS_AS(
        secondDestination.SpawnActor("Second still blocked"),
        std::logic_error);
    CHECK_FALSE(secondPermit.IsArmed());
    REQUIRE(firstPermit.IsArmed());
    firstPermit.Abort();
    CHECK(CatalogTestActor::s_DestructionCount == 2);
    CHECK(secondDestination.SpawnActor("Second gate released").IsValid());
}

TEST_CASE(
    "Wrong destination and invalid publication hook leave permits rejected and armed",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementCommitStatus;

    SECTION("wrong destination")
    {
        Ant::Scene::World destination;
        Ant::Scene::World callReceiver;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        int hookCount = 0;
        const Ant::Scene::WorldReplacementPublicationHook hook{
            .m_Context = &hookCount,
            .m_Invoke = &CountWorldReplacementPublication,
        };

        const Ant::Scene::WorldReplacementResult rejected =
            callReceiver.CommitPreparedReplacement(
                std::move(permit),
                hook);

        CHECK(rejected.m_Status
            == WorldReplacementCommitStatus::WrongDestination);
        CHECK_FALSE(rejected.m_bPublished);
        CHECK(rejected.m_ErrorMessage
            == "prepared World replacement belongs to a different destination");
        CHECK(hookCount == 0);
        REQUIRE(permit.IsArmed());
        CHECK_THROWS_AS(destination.SpawnActor("Still blocked"), std::logic_error);

        const Ant::Scene::WorldReplacementResult repeated =
            callReceiver.CommitPreparedReplacement(
                std::move(permit),
                hook);
        CHECK(repeated.m_Status
            == WorldReplacementCommitStatus::InvalidOrConsumedToken);
        CHECK_FALSE(repeated.m_bPublished);
        CHECK(repeated.m_ErrorMessage.empty());
        CHECK(hookCount == 0);
        REQUIRE(permit.IsArmed());

        permit.Abort();
        CHECK(destination.SpawnActor("Released").IsValid());
    }

    SECTION("invalid hook")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto preparation = destination.PrepareReplacement(
            std::move(staging));
        REQUIRE(preparation.HasValue());
        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));

        const Ant::Scene::WorldReplacementResult rejected =
            destination.CommitPreparedReplacement(
                std::move(permit),
                Ant::Scene::WorldReplacementPublicationHook{});

        CHECK(rejected.m_Status
            == WorldReplacementCommitStatus::InvalidPublicationHook);
        CHECK_FALSE(rejected.m_bPublished);
        CHECK(rejected.m_ErrorMessage
            == "world replacement publication hook is invalid");
        REQUIRE(permit.IsArmed());

        int hookCount = 0;
        const Ant::Scene::WorldReplacementPublicationHook validHook{
            .m_Context = &hookCount,
            .m_Invoke = &CountWorldReplacementPublication,
        };
        const Ant::Scene::WorldReplacementResult repeated =
            destination.CommitPreparedReplacement(
                std::move(permit),
                validHook);
        CHECK(repeated.m_Status
            == WorldReplacementCommitStatus::InvalidOrConsumedToken);
        CHECK_FALSE(repeated.m_bPublished);
        CHECK(repeated.m_ErrorMessage.empty());
        CHECK(hookCount == 0);
        REQUIRE(permit.IsArmed());

        permit.Abort();
        CHECK(destination.SpawnActor("Released").IsValid());
    }
}

TEST_CASE(
    "Accepted World replacement linearizes hook between retirement and activation",
    "[Scene][Authoring][PreparedReplacement][Commit]")
{
    using Ant::Scene::WorldReplacementCommitStatus;

    ReplacementPublicationTrace trace;
    Ant::Scene::World destination;
    trace.m_Destination = &destination;
    Ant::Scene::World* const destinationAddress = &destination;
    trace.m_OldHandle = destination.SpawnActor("Old");
    REQUIRE(trace.m_OldHandle.IsValid());
    Ant::Scene::Actor* oldActor = destination.ResolveActor(trace.m_OldHandle);
    REQUIRE(oldActor != nullptr);
    oldActor->AddComponent<ReplacementPublicationProbeComponent>(trace, false);
    destination.BeginPlay();

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagingHandle =
        staging.SpawnActor("Candidate");
    REQUIRE(stagingHandle.IsValid());
    Ant::Scene::Actor* candidate = staging.ResolveActor(stagingHandle);
    REQUIRE(candidate != nullptr);
    const Ant::Scene::SceneObjectId candidateId =
        candidate->GetSceneObjectId();
    candidate->AddComponent<ReplacementPublicationProbeComponent>(trace, true);

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(
        std::move(preflight.GetValue()));
    REQUIRE(permit.IsArmed());
    const std::uint64_t acceptedRevision =
        destination.GetMutationRevision();
    const Ant::Scene::WorldReplacementPublicationHook hook{
        .m_Context = &trace,
        .m_Invoke = &RecordWorldReplacementPublication,
    };

    const Ant::Scene::WorldReplacementResult result =
        destination.CommitPreparedReplacement(std::move(permit), hook);

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    REQUIRE(result.m_bPublished);
    CHECK_FALSE(permit.IsArmed());
    CHECK(&destination == destinationAddress);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps[0].m_StagingHandle == stagingHandle);
    const Ant::Scene::ActorHandle publishedHandle =
        result.m_HandleRemaps[0].m_PublishedHandle;
    CHECK(publishedHandle.IsValid());
    CHECK(publishedHandle != stagingHandle);
    CHECK(publishedHandle != trace.m_OldHandle);
    CHECK(destination.ResolveActor(trace.m_OldHandle) == nullptr);
    CHECK(destination.ResolveActor(stagingHandle) == nullptr);
    REQUIRE(destination.ResolveActor(publishedHandle) == candidate);
    CHECK(destination.GetSceneObjectRegistry().ResolveActor(candidateId).m_Actor
        == candidate);
    CHECK(candidate->GetWorld() == &destination);
    CHECK(candidate->GetHandle() == publishedHandle);
    CHECK(destination.GetActorCount() == 1);
    CHECK(staging.GetActorCount() == 0);
    CHECK(trace.m_bHookSawOldWorld);
    CHECK(trace.m_bActivationSawPublishedWorld);
    REQUIRE(trace.m_EventCount == 6);
    CHECK(std::vector<int>(
        trace.m_Events.begin(),
        trace.m_Events.begin() + trace.m_EventCount)
        == std::vector<int>{ 1, 2, 3, 4, 5, 6 });
    CHECK(result.m_PublishedMutationRevision
        == destination.GetMutationRevision());
    CHECK(result.m_PublishedMutationRevision == acceptedRevision + 1);
    CHECK_FALSE(result.m_bAuthoredMutationDuringActivation);
}

TEST_CASE(
    "Prepared World replacement rejects operand contract violations without mutation",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Ant::Scene::WorldReplacementPrepareError;

    SECTION("self replacement")
    {
        Ant::Scene::World world;
        REQUIRE(world.SpawnActor("Existing").IsValid());
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const auto internalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();

        auto preparation = world.PrepareReplacement(std::move(world));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::SelfReplacement);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(world) == internalBefore);
        CHECK(world.GetMutationRevision() == revision);
    }

    SECTION("destination lifecycle must be immediate")
    {
        Ant::Scene::World destination(
            Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(staging);

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::DestinationDeferredLifecycle);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
    }

    SECTION("source lifecycle must be deferred")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging;
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(staging);

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::SourceNotDeferred);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
    }

    SECTION("different non-null type registries reject")
    {
        Ant::Reflection::TypeRegistry destinationRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(destinationRegistry)
            .m_bSuccess);
        REQUIRE(destinationRegistry.Freeze().m_bSuccess);
        Ant::Reflection::TypeRegistry stagingRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(stagingRegistry)
            .m_bSuccess);
        REQUIRE(stagingRegistry.Freeze().m_bSuccess);

        Ant::Scene::World destination;
        destination.SetTypeRegistry(&destinationRegistry);
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&stagingRegistry);
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(staging);
        const std::uint64_t destinationRevision =
            destination.GetMutationRevision();
        const std::uint64_t stagingRevision = staging.GetMutationRevision();

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::TypeRegistryMismatch);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
        CHECK(destination.GetMutationRevision() == destinationRevision);
        CHECK(staging.GetMutationRevision() == stagingRevision);
    }
}

TEST_CASE(
    "Prepared World replacement transfers candidates to a frozen private owner",
    "[Scene][Authoring][PreparedReplacement]")
{
    CatalogTestActor::s_DestructionCount = 0;

    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World destination;
    destination.SetTypeRegistry(&registry);
    REQUIRE(destination.SetActorTypeCatalog(&catalog));
    REQUIRE(destination.SpawnActor("Destination Actor").IsValid());
    const WorldFingerprint destinationBefore =
        CaptureWorldFingerprint(destination);
    const std::uint64_t destinationRevision =
        destination.GetMutationRevision();

    std::optional<Ant::Scene::PreparedWorldReplacement> retained;
    CatalogTestActor* candidate = nullptr;
    Ant::Scene::ActorHandle candidateHandle;
    Ant::Scene::SceneObjectId candidateId;
    Ant::Scene::SceneObjectId rootId;
    Ant::Scene::SceneObjectId childId;
    Ant::Scene::World* sourceAddress = nullptr;

    {
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        sourceAddress = &staging;
        staging.SetTypeRegistry(&registry);
        REQUIRE(staging.SetActorTypeCatalog(&catalog));
        candidateHandle = staging.SpawnActor<CatalogTestActor>("Candidate");
        candidate = dynamic_cast<CatalogTestActor*>(
            staging.ResolveActor(candidateHandle));
        REQUIRE(candidate != nullptr);
        candidate->SetDebugLabel("Prepared Candidate");
        auto& root = candidate->AddComponent<Ant::Scene::SceneComponent>();
        auto& child = candidate->AddComponent<Ant::Scene::SceneComponent>();
        child.AttachTo(root);
        candidateId = candidate->GetSceneObjectId();
        rootId = root.GetSceneObjectId();
        childId = child.GetSceneObjectId();

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE(preparation.HasValue());
        retained.emplace(std::move(preparation.GetValue()));
        REQUIRE(retained->IsPrepared());
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(destination.GetMutationRevision() == destinationRevision);

        CHECK(staging.GetActorCount() == 0);
        CHECK(staging.GetSceneObjectRegistry().ResolveActor(candidateId).m_Status
            == Ant::Scene::SceneObjectResolveStatus::NotFound);
        CHECK(static_cast<const Ant::Scene::World&>(staging)
            .ResolveActor(candidateHandle) == nullptr);
        CHECK_THROWS_AS(staging.SpawnActor("Rejected"), std::logic_error);

        REQUIRE(candidate->GetWorld() != nullptr);
        CHECK(candidate->GetWorld() != sourceAddress);
        Ant::Scene::World* privateOwner = candidate->GetWorld();
        CHECK(privateOwner->ResolveActor(candidateHandle) == nullptr);
        const Ant::Scene::World& frozenOwner = *privateOwner;
        CHECK(frozenOwner.ResolveActor(candidate->GetHandle()) == candidate);
        CHECK(frozenOwner.GetSceneObjectRegistry().ResolveActor(candidateId)
            .m_Actor == candidate);
        CHECK(frozenOwner.GetSceneObjectRegistry().ResolveComponent(rootId)
            .m_Component == &root);
        CHECK(frozenOwner.GetSceneObjectRegistry().ResolveComponent(childId)
            .m_Component == &child);

        CHECK_THROWS_AS(
            candidate->AddComponent<Ant::Scene::ActorComponent>(),
            std::logic_error);
        CHECK_THROWS_AS(candidate->SetRootComponent(&child), std::logic_error);
        CHECK(candidate->GetRootComponent() == &root);
        CHECK_THROWS_AS(child.AttachTo(root), std::logic_error);
        child.DetachFromParent();
        CHECK(child.GetAttachParent() == &root);
        REQUIRE(root.GetAttachChildCount() == 1);
        CHECK(root.GetAttachChild(0) == &child);

        const std::uint64_t sourceRevision = staging.GetMutationRevision();
        staging.SetTypeRegistry(nullptr);
        CHECK(staging.GetTypeRegistry() == &registry);
        CHECK_FALSE(staging.SetActorTypeCatalog(nullptr));
        CHECK(staging.GetActorTypeCatalog() == &catalog);
        CHECK(staging.GetMutationRevision() == sourceRevision);

        const std::uint64_t ownerRevision = privateOwner->GetMutationRevision();
        privateOwner->SetTypeRegistry(nullptr);
        CHECK(privateOwner->GetTypeRegistry() == &registry);
        CHECK_FALSE(privateOwner->SetActorTypeCatalog(nullptr));
        CHECK(privateOwner->GetActorTypeCatalog() == &catalog);
        CHECK(privateOwner->GetMutationRevision() == ownerRevision);
    }

    REQUIRE(retained.has_value());
    CHECK(retained->IsPrepared());
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetName() == "Candidate");
    CHECK(candidate->GetWorld() != sourceAddress);
    CHECK(CatalogTestActor::s_DestructionCount == 0);

    Ant::Scene::PreparedWorldReplacement moved(std::move(*retained));
    CHECK(moved.IsPrepared());
    CHECK_FALSE(retained->IsPrepared());
    retained.reset();
    CHECK(CatalogTestActor::s_DestructionCount == 0);
    moved = Ant::Scene::PreparedWorldReplacement(std::move(moved));
    CHECK(moved.IsPrepared());

    {
        Ant::Scene::PreparedWorldReplacement discarded(std::move(moved));
        CHECK(discarded.IsPrepared());
        CHECK_FALSE(moved.IsPrepared());
    }
    CHECK(CatalogTestActor::s_DestructionCount == 1);
    CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
    CHECK(destination.GetMutationRevision() == destinationRevision);
}

TEST_CASE(
    "Discarding a prepared reverse-slot hierarchy isolates every component before destruction",
    "[Scene][Authoring][PreparedReplacement]")
{
    PreparedTeardownProbeSceneComponent::Reset();
    Ant::Scene::World destination;
    std::optional<Ant::Scene::PreparedWorldReplacement> retained;

    {
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor* actor = staging.ResolveActor(
            staging.SpawnActor("Reverse Slot Hierarchy"));
        REQUIRE(actor != nullptr);
        auto& child = actor->AddComponent<
            PreparedTeardownProbeSceneComponent>(false);
        auto& root = actor->AddComponent<
            PreparedTeardownProbeSceneComponent>(true);
        actor->SetRootComponent(&root);
        child.AttachTo(root);
        REQUIRE(child.GetHandle().m_Index < root.GetHandle().m_Index);

        auto preparation = destination.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        retained.emplace(std::move(preparation.GetValue()));
        REQUIRE(retained->IsPrepared());
        CHECK(child.GetAttachParent() == &root);
        REQUIRE(root.GetAttachChildCount() == 1);
        CHECK(root.GetAttachChild(0) == &child);
        child.DetachFromParent();
        CHECK(child.GetAttachParent() == &root);
    }

    CHECK(PreparedTeardownProbeSceneComponent::s_RootDestructionCount == 0);
    CHECK(PreparedTeardownProbeSceneComponent::s_ChildDestructionCount == 0);
    retained.reset();
    CHECK(PreparedTeardownProbeSceneComponent::s_RootDestructionCount == 1);
    CHECK(PreparedTeardownProbeSceneComponent::s_ChildDestructionCount == 1);
    CHECK(PreparedTeardownProbeSceneComponent::s_bRootWasIsolated);
    CHECK(PreparedTeardownProbeSceneComponent::s_bChildWasIsolated);
    CHECK(destination.GetActorCount() == 0);
}

TEST_CASE(
    "Prepared private owner retains recycled storage order reservations and effective services",
    "[Scene][Authoring][PreparedReplacement]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World destination;
    destination.SetTypeRegistry(&registry);
    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);

    const Ant::Scene::ActorHandle firstHandle = staging.SpawnActor("First");
    Ant::Scene::Actor* first = staging.ResolveActor(firstHandle);
    REQUIRE(first != nullptr);
    auto& root = first->AddComponent<Ant::Scene::SceneComponent>();
    auto& retiredComponent = first->AddComponent<Ant::Scene::ActorComponent>();
    auto& child = first->AddComponent<Ant::Scene::SceneComponent>();
    child.AttachTo(root);
    const Ant::Scene::SceneObjectId retiredComponentId =
        retiredComponent.GetSceneObjectId();
    const Ant::Scene::ComponentHandle retiredComponentHandle =
        retiredComponent.GetHandle();
    REQUIRE(staging.ReserveSceneObjectId(retiredComponentId));
    REQUIRE(first->RemoveComponent(retiredComponentHandle));
    auto& recycledComponent = first->AddComponent<Ant::Scene::ActorComponent>();
    REQUIRE(recycledComponent.GetHandle().m_Index
        == retiredComponentHandle.m_Index);
    CHECK(recycledComponent.GetHandle().m_Generation
        != retiredComponentHandle.m_Generation);

    const Ant::Scene::ActorHandle retiredActorHandle =
        staging.SpawnActor("Retired");
    Ant::Scene::Actor* retiredActor = staging.ResolveActor(retiredActorHandle);
    REQUIRE(retiredActor != nullptr);
    const Ant::Scene::ActorHandle thirdHandle = staging.SpawnActor("Third");
    REQUIRE(thirdHandle.IsValid());
    Ant::Scene::Actor* thirdActor = staging.ResolveActor(thirdHandle);
    REQUIRE(thirdActor != nullptr);
    const Ant::Scene::SceneObjectId retiredActorId =
        retiredActor->GetSceneObjectId();
    REQUIRE(staging.ReserveSceneObjectId(retiredActorId));
    REQUIRE(staging.DestroyActor(retiredActorHandle));
    staging.ProcessPendingDestroy();

    const Ant::Scene::ActorHandle recycledActorHandle =
        staging.SpawnActor("Recycled");
    REQUIRE(recycledActorHandle.IsValid());
    Ant::Scene::Actor* recycledActor =
        staging.ResolveActor(recycledActorHandle);
    REQUIRE(recycledActor != nullptr);
    REQUIRE(recycledActorHandle.m_Index == retiredActorHandle.m_Index);
    CHECK(recycledActorHandle.m_Generation
        != retiredActorHandle.m_Generation);
    REQUIRE(staging.DestroyActor(thirdHandle));

    const std::vector<Ant::Scene::SceneObjectId> expectedActorOrder =
        staging.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot();
    const std::vector<Ant::Scene::SceneObjectId> expectedComponentOrder =
        staging.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
    const Ant::Scene::SceneObjectId firstId = first->GetSceneObjectId();
    const Ant::Scene::SceneObjectId rootId = root.GetSceneObjectId();
    const Ant::Scene::SceneObjectId childId = child.GetSceneObjectId();
    const Ant::Scene::SceneObjectId recycledComponentId =
        recycledComponent.GetSceneObjectId();

    auto preparation = destination.PrepareReplacement(std::move(staging));

    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement retained(
        std::move(preparation.GetValue()));
    REQUIRE(retained.IsPrepared());
    REQUIRE(first->GetWorld() != nullptr);
    const Ant::Scene::World& owner = *first->GetWorld();
    CHECK(owner.GetTypeRegistry() == &registry);
    CHECK(owner.GetActorTypeCatalog() == nullptr);
    CHECK(owner.GetActorCount() == 3);
    CHECK(owner.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot()
        == expectedActorOrder);
    CHECK(owner.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot()
        == expectedComponentOrder);
    CHECK(owner.IsSceneObjectIdReserved(retiredActorId));
    CHECK(owner.IsSceneObjectIdReserved(retiredComponentId));
    CHECK(owner.GetSceneObjectRegistry().ResolveActor(firstId).m_Actor == first);
    CHECK(owner.GetSceneObjectRegistry().ResolveComponent(rootId).m_Component
        == &root);
    CHECK(owner.GetSceneObjectRegistry().ResolveComponent(childId).m_Component
        == &child);
    CHECK(owner.GetSceneObjectRegistry().ResolveComponent(recycledComponentId)
        .m_Component == &recycledComponent);
    CHECK(owner.ResolveActor(retiredActorHandle) == nullptr);
    CHECK(owner.ResolveActor(recycledActor->GetHandle()) == recycledActor);
    REQUIRE(owner.ResolveActor(thirdActor->GetHandle()) == thirdActor);
    CHECK(thirdActor->IsPendingKill());
    CHECK(root.GetAttachChildCount() == 1);
    CHECK(root.GetAttachChild(0) == &child);
    CHECK(child.GetAttachParent() == &root);

    std::size_t iteratedActorCount = 0;
    owner.ForEachActor(
        [&](const Ant::Scene::Actor&) { ++iteratedActorCount; });
    CHECK(iteratedActorCount == 2);
    CHECK(staging.GetActorCount() == 0);
    CHECK(staging.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot()
        .empty());
    CHECK(staging.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot()
        .empty());
    CHECK_FALSE(staging.IsSceneObjectIdReserved(retiredActorId));
    CHECK_FALSE(staging.IsSceneObjectIdReserved(retiredComponentId));
}

TEST_CASE(
    "Prepared private owner preserves staging actor free-list LIFO order across destination extension",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Scene::World destination;
    for (int actorIndex = 0; actorIndex < 7; ++actorIndex)
    {
        REQUIRE(destination.SpawnActor(
            "Destination " + std::to_string(actorIndex)).IsValid());
    }

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    std::vector<Ant::Scene::ActorHandle> stagingHandles;
    for (int actorIndex = 0; actorIndex < 4; ++actorIndex)
    {
        const Ant::Scene::ActorHandle handle = staging.SpawnActor(
            "Staging " + std::to_string(actorIndex));
        REQUIRE(handle.IsValid());
        stagingHandles.push_back(handle);
    }
    Ant::Scene::Actor* retainedActor = staging.ResolveActor(stagingHandles[0]);
    REQUIRE(retainedActor != nullptr);

    REQUIRE(staging.DestroyActor(stagingHandles[2]));
    staging.ProcessPendingDestroy();
    REQUIRE(staging.DestroyActor(stagingHandles[1]));
    staging.ProcessPendingDestroy();
    REQUIRE(Access::CaptureWorldInternalFingerprint(staging).m_FreeActorSlots
        == std::vector<std::uint32_t>{ 2, 1 });

    auto preparation = destination.PrepareReplacement(std::move(staging));

    REQUIRE(preparation.HasValue());
    Ant::Scene::PreparedWorldReplacement retained(
        std::move(preparation.GetValue()));
    REQUIRE(retained.IsPrepared());
    REQUIRE(retainedActor->GetWorld() != nullptr);
    CHECK(Access::CaptureWorldInternalFingerprint(*retainedActor->GetWorld())
        .m_FreeActorSlots
        == std::vector<std::uint32_t>{ 4, 5, 6, 2, 1 });
    CHECK(Access::CaptureWorldInternalFingerprint(*retainedActor->GetWorld())
        .m_FreeActorSlots.back() == 1);
    CHECK(destination.GetActorCount() == 7);
    CHECK(staging.GetActorCount() == 0);
}

TEST_CASE(
    "Prepared World replacement rejects catalog mismatch and unknown actor types",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Ant::Scene::WorldReplacementPrepareError;

    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog destinationCatalog;
    REQUIRE(RegisterCatalogTestActor(destinationCatalog).m_bSuccess);
    REQUIRE(destinationCatalog.Freeze(registry).m_bSuccess);
    Ant::Scene::ActorTypeCatalog otherCatalog;
    REQUIRE(RegisterCatalogTestActor(otherCatalog).m_bSuccess);
    REQUIRE(otherCatalog.Freeze(registry).m_bSuccess);

    SECTION("different catalog instances")
    {
        Ant::Scene::World destination;
        destination.SetTypeRegistry(&registry);
        REQUIRE(destination.SetActorTypeCatalog(&destinationCatalog));
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&registry);
        REQUIRE(staging.SetActorTypeCatalog(&otherCatalog));
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(staging);

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::ActorTypeCatalogMismatch);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
    }

    SECTION("unknown exact dynamic actor type")
    {
        Ant::Scene::World destination;
        destination.SetTypeRegistry(&registry);
        REQUIRE(destination.SetActorTypeCatalog(&destinationCatalog));
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&registry);
        REQUIRE(staging.SetActorTypeCatalog(&destinationCatalog));
        REQUIRE(staging.SpawnActor<UnregisteredCatalogActor>("Unknown")
            .IsValid());
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(staging);
        const std::uint64_t destinationRevision =
            destination.GetMutationRevision();
        const std::uint64_t stagingRevision = staging.GetMutationRevision();

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError()
            == WorldReplacementPrepareError::UnknownActorType);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
        CHECK(destination.GetMutationRevision() == destinationRevision);
        CHECK(staging.GetMutationRevision() == stagingRevision);
    }
}

TEST_CASE(
    "Prepared World replacement validates identity registry and authored order",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;
    using Error = Ant::Scene::WorldReplacementPrepareError;

    SECTION("zero actor identity")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId original =
            fixture.m_First->GetSceneObjectId();
        Access::SetActorId(*fixture.m_First, {});
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidIdentity,
            [&]() { Access::SetActorId(*fixture.m_First, original); });
    }

    SECTION("duplicate actor identity")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId original =
            fixture.m_Second->GetSceneObjectId();
        Access::SetActorId(
            *fixture.m_Second,
            fixture.m_First->GetSceneObjectId());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidIdentity,
            [&]() { Access::SetActorId(*fixture.m_Second, original); });
    }

    SECTION("duplicate component identity")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId original =
            fixture.m_FirstChild->GetSceneObjectId();
        Access::SetComponentId(
            *fixture.m_FirstChild,
            fixture.m_FirstRoot->GetSceneObjectId());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidIdentity,
            [&]()
            {
                Access::SetComponentId(*fixture.m_FirstChild, original);
            });
    }

    SECTION("missing live registry entry")
    {
        PreparedReplacementGraphFixture fixture;
        Access::RemoveLiveEntry(
            fixture.m_Staging,
            fixture.m_First->GetSceneObjectId());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::RestoreActorEntry(
                    *fixture.m_First->GetWorld(),
                    *fixture.m_First);
            });
    }

    SECTION("extra live registry entry")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId extra = Access::AddExtraActorEntry(
            fixture.m_Staging,
            fixture.m_FirstHandle);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::RemoveLiveEntry(*fixture.m_First->GetWorld(), extra);
            });
    }

    SECTION("registry actor handle mismatch")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetRegistryActorHandle(
            fixture.m_Staging,
            fixture.m_First->GetSceneObjectId(),
            fixture.m_SecondHandle);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::SetRegistryActorHandle(
                    *fixture.m_First->GetWorld(),
                    fixture.m_First->GetSceneObjectId(),
                    fixture.m_FirstHandle);
            });
    }

    SECTION("registry component owner mismatch")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetRegistryActorHandle(
            fixture.m_Staging,
            fixture.m_FirstChild->GetSceneObjectId(),
            fixture.m_SecondHandle);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::SetRegistryActorHandle(
                    *fixture.m_First->GetWorld(),
                    fixture.m_FirstChild->GetSceneObjectId(),
                    fixture.m_FirstHandle);
            });
    }

    SECTION("actor registry authored order duplicate")
    {
        PreparedReplacementGraphFixture fixture;
        Access::PushActorAuthoredId(
            fixture.m_Staging,
            fixture.m_First->GetSceneObjectId());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidAuthoredOrder,
            [&]()
            {
                Access::PopActorAuthoredId(*fixture.m_First->GetWorld());
            });
    }

    SECTION("component registry authored order duplicate")
    {
        PreparedReplacementGraphFixture fixture;
        Access::PushComponentAuthoredId(
            fixture.m_Staging,
            fixture.m_FirstRoot->GetSceneObjectId());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidAuthoredOrder,
            [&]()
            {
                Access::PopComponentAuthoredId(*fixture.m_First->GetWorld());
            });
    }

    SECTION("actor component authored order duplicate")
    {
        PreparedReplacementGraphFixture fixture;
        Access::PushActorComponentHandle(
            *fixture.m_First,
            fixture.m_FirstRoot->GetHandle());
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidAuthoredOrder,
            [&]() { Access::PopActorComponentHandle(*fixture.m_First); });
    }

    SECTION("actor component order disagrees with its registry projection")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SwapActorComponentAuthoredOrder(*fixture.m_First, 0, 1);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidAuthoredOrder,
            [&]()
            {
                Access::SwapActorComponentAuthoredOrder(
                    *fixture.m_First,
                    0,
                    1);
            });
    }

    SECTION("component free-list contains a live-external slot")
    {
        PreparedReplacementGraphFixture fixture;
        Access::PushFreeComponentSlot(
            *fixture.m_First,
            Ant::Scene::ComponentHandle::InvalidIndex);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]() { Access::PopFreeComponentSlot(*fixture.m_First); });
    }

    SECTION("reservation restore is left in flight")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId id =
            fixture.m_First->GetSceneObjectId();
        REQUIRE(fixture.m_Staging.ReserveSceneObjectId(id));
        Access::SetReservationRestoreInFlight(fixture.m_Staging, id, true);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::SetReservationRestoreInFlight(
                    *fixture.m_First->GetWorld(),
                    id,
                    false);
            });
    }

    SECTION("reservation kind is outside the closed enum domain")
    {
        PreparedReplacementGraphFixture fixture;
        const Ant::Scene::SceneObjectId id =
            fixture.m_Second->GetSceneObjectId();
        REQUIRE(fixture.m_Staging.ReserveSceneObjectId(id));
        REQUIRE(fixture.m_Staging.DestroyActor(fixture.m_SecondHandle));
        fixture.m_Staging.ProcessPendingDestroy();
        REQUIRE(fixture.m_Staging.ResolveActor(fixture.m_SecondHandle)
            == nullptr);
        Access::SetReservationKind(
            fixture.m_Staging,
            id,
            static_cast<Ant::Scene::SceneObjectKind>(0xff));
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRegistry,
            [&]()
            {
                Access::SetReservationKind(
                    *fixture.m_First->GetWorld(),
                    id,
                    Ant::Scene::SceneObjectKind::Actor);
            });
    }
}

TEST_CASE(
    "Prepared World replacement validates roots and attachment hierarchy",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;
    using Error = Ant::Scene::WorldReplacementPrepareError;

    SECTION("missing root")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetRoot(*fixture.m_First, nullptr);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRoot,
            [&]()
            {
                Access::SetRoot(*fixture.m_First, fixture.m_FirstRoot);
            });
    }

    SECTION("foreign root")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetRoot(*fixture.m_First, fixture.m_SecondRoot);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidRoot,
            [&]()
            {
                Access::SetRoot(*fixture.m_First, fixture.m_FirstRoot);
            });
    }

    SECTION("non-root SceneComponent may be an unattached forest root")
    {
        PreparedReplacementGraphFixture fixture;
        Access::RemoveChild(*fixture.m_FirstRoot, *fixture.m_FirstChild);
        Access::SetParent(*fixture.m_FirstChild, nullptr);
        auto preparation = fixture.m_Destination.PrepareReplacement(
            std::move(fixture.m_Staging));
        REQUIRE(preparation.HasValue());
    }

    SECTION("asymmetric child list")
    {
        PreparedReplacementGraphFixture fixture;
        Access::RemoveChild(*fixture.m_FirstRoot, *fixture.m_FirstChild);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidHierarchy,
            [&]()
            {
                Access::AddChild(*fixture.m_FirstRoot, *fixture.m_FirstChild);
            });
    }

    SECTION("cross actor attachment")
    {
        PreparedReplacementGraphFixture fixture;
        Access::RemoveChild(*fixture.m_FirstRoot, *fixture.m_FirstChild);
        Access::SetParent(*fixture.m_FirstChild, fixture.m_SecondRoot);
        Access::AddChild(*fixture.m_SecondRoot, *fixture.m_FirstChild);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidHierarchy,
            [&]()
            {
                Access::RemoveChild(
                    *fixture.m_SecondRoot,
                    *fixture.m_FirstChild);
                Access::SetParent(
                    *fixture.m_FirstChild,
                    fixture.m_FirstRoot);
                Access::AddChild(
                    *fixture.m_FirstRoot,
                    *fixture.m_FirstChild);
            });
    }

    SECTION("attachment cycle")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetParent(*fixture.m_FirstRoot, fixture.m_FirstChild);
        Access::AddChild(*fixture.m_FirstChild, *fixture.m_FirstRoot);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::InvalidHierarchy,
            [&]()
            {
                Access::SetParent(*fixture.m_FirstRoot, nullptr);
                Access::RemoveChild(
                    *fixture.m_FirstChild,
                    *fixture.m_FirstRoot);
            });
    }
}

TEST_CASE(
    "Prepared World replacement reports each frozen and lifecycle state branch",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;
    using Error = Ant::Scene::WorldReplacementPrepareError;

    const auto checkDestinationFlag = [](
        auto setFlag,
        Error expected)
    {
        PreparedReplacementGraphFixture fixture;
        setFlag(fixture.m_Destination, true);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            expected,
            [&]() { setFlag(fixture.m_Destination, false); });
    };

    SECTION("destination frozen")
    {
        checkDestinationFlag(
            &Access::SetSourceInFlight,
            Error::DestinationFrozenOrConsumed);
    }
    SECTION("destination replacement in progress")
    {
        checkDestinationFlag(
            &Access::SetDestinationReplacementInProgress,
            Error::DestinationReplacementInProgress);
    }
    SECTION("destination lifecycle callback")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetLifecycleCallbackDepth(fixture.m_Destination, 1);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::DestinationLifecycleCallback,
            [&]()
            {
                Access::SetLifecycleCallbackDepth(
                    fixture.m_Destination,
                    0);
            });
    }
    SECTION("destination lifecycle retirement")
    {
        checkDestinationFlag(
            &Access::SetLifecycleRetirement,
            Error::DestinationLifecycleRetirement);
    }
    SECTION("source in flight")
    {
        PreparedReplacementGraphFixture fixture;
        Access::SetSourceInFlight(fixture.m_Staging, true);
        CheckPreparedReplacementFailureIsAtomic(
            fixture,
            Error::SourceFrozenOrConsumed,
            [&]() { Access::SetSourceInFlight(fixture.m_Staging, false); });
    }
}

TEST_CASE(
    "Prepared World replacement catches capacity and allocation failures before detach",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Access = Ant::Scene::PreparedWorldReplacementTestAccess;
    using Error = Ant::Scene::WorldReplacementPrepareError;

    SECTION("lifecycle diagnostic capacity overflow")
    {
        Ant::Scene::World destination;
        Ant::Scene::Actor* destinationActor = destination.ResolveActor(
            destination.SpawnActor("Destination"));
        REQUIRE(destinationActor != nullptr);
        destinationActor->AddComponent<Ant::Scene::ActorComponent>();

        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        Ant::Scene::Actor* stagingActor = staging.ResolveActor(
            staging.SpawnActor("Staging"));
        REQUIRE(stagingActor != nullptr);
        stagingActor->AddComponent<Ant::Scene::ActorComponent>();

        Access::SetActorComponentCount(
            *destinationActor,
            std::numeric_limits<std::size_t>::max());
        Access::SetActorComponentCount(
            *stagingActor,
            std::numeric_limits<std::size_t>::max());
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Access::CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Access::CaptureWorldInternalFingerprint(staging);
        const std::uint64_t destinationRevision =
            destination.GetMutationRevision();
        const std::uint64_t stagingRevision = staging.GetMutationRevision();

        auto preparation = destination.PrepareReplacement(std::move(staging));

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError() == Error::CapacityOverflow);
        CHECK(Access::CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Access::CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
        Access::SetActorComponentCount(*destinationActor, 1);
        Access::SetActorComponentCount(*stagingActor, 1);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(destination.GetMutationRevision() == destinationRevision);
        CHECK(staging.GetMutationRevision() == stagingRevision);
        CHECK(staging.SpawnActor("Still Mutable").IsValid());
    }

    SECTION("allocation failure")
    {
        Ant::Scene::World destination;
        REQUIRE(destination.SpawnActor("Destination").IsValid());
        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle candidate =
            staging.SpawnActor("Candidate");
        REQUIRE(candidate.IsValid());
        const WorldFingerprint destinationBefore =
            CaptureWorldFingerprint(destination);
        const WorldFingerprint stagingBefore = CaptureWorldFingerprint(staging);
        const auto destinationInternalBefore =
            Access::CaptureWorldInternalFingerprint(destination);
        const auto stagingInternalBefore =
            Access::CaptureWorldInternalFingerprint(staging);
        const std::uint64_t destinationRevision =
            destination.GetMutationRevision();
        const std::uint64_t stagingRevision = staging.GetMutationRevision();

        g_bFailNextSceneAuthoringGlobalAllocation = true;
        auto preparation = destination.PrepareReplacement(std::move(staging));
        g_bFailNextSceneAuthoringGlobalAllocation = false;

        REQUIRE_FALSE(preparation.HasValue());
        CHECK(preparation.GetError() == Error::AllocationFailed);
        CHECK(CaptureWorldFingerprint(destination) == destinationBefore);
        CHECK(CaptureWorldFingerprint(staging) == stagingBefore);
        CHECK(Access::CaptureWorldInternalFingerprint(destination)
            == destinationInternalBefore);
        CHECK(Access::CaptureWorldInternalFingerprint(staging)
            == stagingInternalBefore);
        CHECK(destination.GetMutationRevision() == destinationRevision);
        CHECK(staging.GetMutationRevision() == stagingRevision);
        CHECK(static_cast<const Ant::Scene::World&>(staging)
            .ResolveActor(candidate) != nullptr);
        CHECK(staging.SpawnActor("Still Mutable").IsValid());
    }
}

TEST_CASE(
    "Successfully prepared source sentinels reject every later preparation role",
    "[Scene][Authoring][PreparedReplacement]")
{
    using Error = Ant::Scene::WorldReplacementPrepareError;

    Ant::Scene::World firstDestination;
    Ant::Scene::World consumedSource(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(consumedSource.SpawnActor("Candidate").IsValid());
    auto firstPreparation = firstDestination.PrepareReplacement(
        std::move(consumedSource));
    REQUIRE(firstPreparation.HasValue());
    Ant::Scene::PreparedWorldReplacement retained(
        std::move(firstPreparation.GetValue()));

    Ant::Scene::World secondDestination;
    const auto secondDestinationBefore =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(secondDestination);
    const auto consumedBeforeSourceAttempt =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(consumedSource);
    auto asSource = secondDestination.PrepareReplacement(
        std::move(consumedSource));
    REQUIRE_FALSE(asSource.HasValue());
    CHECK(asSource.GetError() == Error::SourceFrozenOrConsumed);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(secondDestination)
        == secondDestinationBefore);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(consumedSource)
        == consumedBeforeSourceAttempt);

    Ant::Scene::World anotherSource(
        Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(anotherSource.SpawnActor("Other Candidate").IsValid());
    const auto consumedBeforeDestinationAttempt =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(consumedSource);
    const auto anotherSourceBefore =
        Ant::Scene::PreparedWorldReplacementTestAccess::
            CaptureWorldInternalFingerprint(anotherSource);
    auto asDestination = consumedSource.PrepareReplacement(
        std::move(anotherSource));
    REQUIRE_FALSE(asDestination.HasValue());
    CHECK(asDestination.GetError() == Error::DestinationFrozenOrConsumed);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(consumedSource)
        == consumedBeforeDestinationAttempt);
    CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
        CaptureWorldInternalFingerprint(anotherSource)
        == anotherSourceBefore);
    CHECK(retained.IsPrepared());
    CHECK(consumedSource.GetActorCount() == 0);
    CHECK(anotherSource.GetActorCount() == 1);
}

TEST_CASE(
    "Actor type catalog freezes and creates exact registered actor types",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    CHECK(catalog.GetTypeCount() == 1);

    REQUIRE(catalog.RegisterType<CatalogTestActor>(
        "CatalogTestActor",
        &MakeCatalogTestActor).m_bSuccess);

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    Ant::Reflection::TypeInfo derivedType(
        Ant::Reflection::TypeId::For<CatalogTestActor>(),
        "CatalogTestActor",
        "Test",
        sizeof(CatalogTestActor));
    derivedType.SetBaseType(
        Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
        "Actor");
    derivedType.SetConstructible(true);
    REQUIRE(registry.RegisterType(std::move(derivedType)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor");
    REQUIRE(actorType != nullptr);
    CHECK(actorType->IsConstructible());

    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    CHECK(catalog.IsFrozen());
    CHECK(catalog.Freeze(registry).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::Actor> base =
        catalog.CreateActor("Actor", "Authored Base");
    REQUIRE(base != nullptr);
    CHECK(typeid(*base) == typeid(Ant::Scene::Actor));
    CHECK(base->GetName() == "Authored Base");

    Ant::UniquePtr<Ant::Scene::Actor> derived =
        catalog.CreateActor("CatalogTestActor", "Authored Derived");
    REQUIRE(derived != nullptr);
    CHECK(typeid(*derived) == typeid(CatalogTestActor));
    CHECK(derived->GetName() == "Authored Derived");
}

TEST_CASE(
    "Actor type catalog accepts a reflected transitive Actor base chain",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransitiveCatalogActor>(
        "TransitiveCatalogActor",
        &MakeTransitiveCatalogActor).m_bSuccess);

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);

    Ant::Reflection::TypeInfo intermediateType(
        Ant::Reflection::TypeId::For<IntermediateCatalogActor>(),
        "IntermediateCatalogActor",
        "Test",
        sizeof(IntermediateCatalogActor));
    intermediateType.SetBaseType(
        Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
        "Actor");
    REQUIRE(registry.RegisterType(std::move(intermediateType)).m_bSuccess);

    Ant::Reflection::TypeInfo transitiveType(
        Ant::Reflection::TypeId::For<TransitiveCatalogActor>(),
        "TransitiveCatalogActor",
        "Test",
        sizeof(TransitiveCatalogActor));
    transitiveType.SetBaseType(
        Ant::Reflection::TypeId::For<IntermediateCatalogActor>(),
        "IntermediateCatalogActor");
    transitiveType.SetConstructible(true);
    REQUIRE(registry.RegisterType(std::move(transitiveType)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::Actor> actor =
        catalog.CreateActor("TransitiveCatalogActor", "Transitive");
    REQUIRE(actor != nullptr);
    CHECK(typeid(*actor) == typeid(TransitiveCatalogActor));
    CHECK(actor->GetName() == "Transitive");
}

TEST_CASE(
    "Actor type catalog rejects invalid registration inputs without mutating its indexes",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.GetTypeCount() == 1);

    SECTION("empty reflected name")
    {
        const auto result = RegisterCatalogTestActor(catalog, "");
        CHECK_FALSE(result.m_bSuccess);
        CHECK(result.m_Message.find("empty") != std::string::npos);
    }

    SECTION("null factory")
    {
        const auto result = RegisterCatalogTestActor(catalog, "CatalogTestActor", nullptr);
        CHECK_FALSE(result.m_bSuccess);
        CHECK(result.m_Message.find("factory") != std::string::npos);
    }

    CHECK(catalog.GetTypeCount() == 1);
    CHECK(catalog.FindType("CatalogTestActor") == nullptr);
    CHECK(catalog.FindType("Actor") != nullptr);
    CHECK(RegisterCatalogTestActor(catalog).m_bSuccess);
    CHECK(catalog.GetTypeCount() == 2);
}

TEST_CASE(
    "Actor type catalog rejects duplicate names and typed identities atomically",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.GetTypeCount() == 2);

    const auto duplicateName = catalog.RegisterType<SecondCatalogActor>(
        "CatalogTestActor",
        &MakeSecondCatalogActor);
    CHECK_FALSE(duplicateName.m_bSuccess);
    CHECK(duplicateName.m_Message.find("name") != std::string::npos);
    CHECK(catalog.GetTypeCount() == 2);

    const auto duplicateIdentity = catalog.RegisterType<CatalogTestActor>(
        "AliasForCatalogTestActor",
        &MakeCatalogTestActor);
    CHECK_FALSE(duplicateIdentity.m_bSuccess);
    CHECK(duplicateIdentity.m_Message.find("TypeId") != std::string::npos);
    CHECK(catalog.GetTypeCount() == 2);
    CHECK(catalog.FindType("AliasForCatalogTestActor") == nullptr);

    const Ant::Scene::ActorTypeDescriptor* original =
        catalog.FindType("CatalogTestActor");
    REQUIRE(original != nullptr);
    CHECK(original->GetTypeId()
        == Ant::Reflection::TypeId::For<CatalogTestActor>());
    CHECK(original->GetRuntimeType()
        == std::type_index(typeid(CatalogTestActor)));

    CHECK(catalog.RegisterType<SecondCatalogActor>(
        "SecondCatalogActor",
        &MakeSecondCatalogActor).m_bSuccess);
    CHECK(catalog.GetTypeCount() == 3);
}

TEST_CASE(
    "Actor type catalogs own independent registration state",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog first;
    Ant::Scene::ActorTypeCatalog second;

    REQUIRE(RegisterCatalogTestActor(first).m_bSuccess);
    CHECK(first.GetTypeCount() == 2);
    CHECK(second.GetTypeCount() == 1);
    CHECK(first.FindType("CatalogTestActor") != nullptr);
    CHECK(second.FindType("CatalogTestActor") == nullptr);
}

TEST_CASE(
    "Actor type catalog requires a frozen reflection registry and remains retryable",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeReflectedActorType<CatalogTestActor>("CatalogTestActor")).m_bSuccess);

    const auto prematureFreeze = catalog.Freeze(registry);
    CHECK_FALSE(prematureFreeze.m_bSuccess);
    CHECK(prematureFreeze.m_Message.find("frozen") != std::string::npos);
    CHECK_FALSE(catalog.IsFrozen());

    REQUIRE(registry.Freeze().m_bSuccess);
    CHECK(catalog.Freeze(registry).m_bSuccess);
    CHECK(catalog.IsFrozen());
}

TEST_CASE(
    "Frozen actor type catalog permanently pins its exact reflection registry",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    Ant::Reflection::TypeRegistry boundRegistry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(boundRegistry).m_bSuccess);

    Ant::Reflection::TypeRegistry unfrozenRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(unfrozenRegistry).m_bSuccess);
    CHECK_FALSE(catalog.Freeze(unfrozenRegistry).m_bSuccess);
    CHECK(catalog.IsFrozen());

    Ant::Reflection::TypeRegistry incompatibleRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(incompatibleRegistry).m_bSuccess);
    REQUIRE(incompatibleRegistry.Freeze().m_bSuccess);
    CHECK_FALSE(catalog.Freeze(incompatibleRegistry).m_bSuccess);
    CHECK(catalog.IsFrozen());

    Ant::Reflection::TypeRegistry otherCompatibleRegistry =
        MakeFrozenRegistryWithCatalogTestActor();
    CHECK(catalog.IsCompatibleWith(otherCompatibleRegistry));
    CHECK_FALSE(catalog.Freeze(otherCompatibleRegistry).m_bSuccess);
    CHECK(catalog.IsFrozenAgainst(boundRegistry));
    CHECK_FALSE(catalog.IsFrozenAgainst(otherCompatibleRegistry));
    CHECK(catalog.Freeze(boundRegistry).m_bSuccess);
    CHECK(catalog.CreateActor("CatalogTestActor", "Still Bound") != nullptr);
}

TEST_CASE(
    "Actor type catalog freeze validation is atomic and can use a corrected registry",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);

    SECTION("missing reflected type")
    {
        Ant::Reflection::TypeRegistry missingRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(missingRegistry).m_bSuccess);
        REQUIRE(missingRegistry.Freeze().m_bSuccess);

        const auto failed = catalog.Freeze(missingRegistry);
        CHECK_FALSE(failed.m_bSuccess);
        CHECK(failed.m_Message.find("missing") != std::string::npos);
    }

    SECTION("mismatched reflected TypeId")
    {
        Ant::Reflection::TypeRegistry mismatchedRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(mismatchedRegistry).m_bSuccess);
        Ant::Reflection::TypeInfo mismatchedType(
            Ant::Reflection::TypeId::For<SecondCatalogActor>(),
            "CatalogTestActor",
            "Test",
            sizeof(CatalogTestActor));
        mismatchedType.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        mismatchedType.SetConstructible(true);
        REQUIRE(mismatchedRegistry.RegisterType(std::move(mismatchedType)).m_bSuccess);
        REQUIRE(mismatchedRegistry.Freeze().m_bSuccess);

        const auto failed = catalog.Freeze(mismatchedRegistry);
        CHECK_FALSE(failed.m_bSuccess);
        CHECK(failed.m_Message.find("TypeId") != std::string::npos);
    }

    SECTION("non-constructible reflected type")
    {
        Ant::Reflection::TypeRegistry nonConstructibleRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(nonConstructibleRegistry).m_bSuccess);
        REQUIRE(nonConstructibleRegistry.RegisterType(
            MakeReflectedActorType<CatalogTestActor>(
                "CatalogTestActor",
                false)).m_bSuccess);
        REQUIRE(nonConstructibleRegistry.Freeze().m_bSuccess);

        const auto failed = catalog.Freeze(nonConstructibleRegistry);
        CHECK_FALSE(failed.m_bSuccess);
        CHECK(failed.m_Message.find("constructible") != std::string::npos);
    }

    SECTION("unrelated reflected type")
    {
        Ant::Reflection::TypeRegistry unrelatedRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(unrelatedRegistry).m_bSuccess);
        Ant::Reflection::TypeInfo unrelatedType(
            Ant::Reflection::TypeId::For<CatalogTestActor>(),
            "CatalogTestActor",
            "Test",
            sizeof(CatalogTestActor));
        unrelatedType.SetConstructible(true);
        REQUIRE(unrelatedRegistry.RegisterType(std::move(unrelatedType)).m_bSuccess);
        REQUIRE(unrelatedRegistry.Freeze().m_bSuccess);

        const auto failed = catalog.Freeze(unrelatedRegistry);
        CHECK_FALSE(failed.m_bSuccess);
        CHECK(failed.m_Message.find("inherit") != std::string::npos);
    }

    CHECK_FALSE(catalog.IsFrozen());
    CHECK(catalog.GetTypeCount() == 2);

    Ant::Reflection::TypeRegistry correctedRegistry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(correctedRegistry).m_bSuccess);
    CHECK(catalog.IsFrozen());
    REQUIRE(catalog.CreateActor("CatalogTestActor", "Recovered") != nullptr);
}

TEST_CASE(
    "Actor type catalog rejects registries whose inheritance validation did not freeze",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);

    Ant::Reflection::TypeRegistry cyclicRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(cyclicRegistry).m_bSuccess);

    Ant::Reflection::TypeInfo first(
        Ant::Reflection::TypeId::For<CatalogTestActor>(),
        "CatalogTestActor",
        "Test",
        sizeof(CatalogTestActor));
    first.SetBaseType(
        Ant::Reflection::TypeId::For<SecondCatalogActor>(),
        "SecondCatalogActor");
    first.SetConstructible(true);
    REQUIRE(cyclicRegistry.RegisterType(std::move(first)).m_bSuccess);

    Ant::Reflection::TypeInfo second(
        Ant::Reflection::TypeId::For<SecondCatalogActor>(),
        "SecondCatalogActor",
        "Test",
        sizeof(SecondCatalogActor));
    second.SetBaseType(
        Ant::Reflection::TypeId::For<CatalogTestActor>(),
        "CatalogTestActor");
    second.SetConstructible(true);
    REQUIRE(cyclicRegistry.RegisterType(std::move(second)).m_bSuccess);

    CHECK_FALSE(cyclicRegistry.Freeze().m_bSuccess);
    CHECK_FALSE(cyclicRegistry.IsFrozen());
    CHECK_FALSE(catalog.Freeze(cyclicRegistry).m_bSuccess);
    CHECK_FALSE(catalog.IsFrozen());
}

TEST_CASE(
    "Actor type catalog rejects creation before freeze and registration after freeze",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    CHECK(catalog.CreateActor("Actor", "Too Early") == nullptr);

    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    const std::size_t frozenTypeCount = catalog.GetTypeCount();
    const auto lateRegistration = catalog.RegisterType<SecondCatalogActor>(
        "SecondCatalogActor",
        &MakeSecondCatalogActor);
    CHECK_FALSE(lateRegistration.m_bSuccess);
    CHECK(lateRegistration.m_Message.find("frozen") != std::string::npos);
    CHECK(catalog.GetTypeCount() == frozenTypeCount);
    CHECK(catalog.FindType("SecondCatalogActor") == nullptr);
    CHECK(catalog.CreateActor("CatalogTestActor", "Still Usable") != nullptr);
}

TEST_CASE(
    "Actor type catalog creation rejects unknown and invalid factory products",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    SECTION("unknown reflected type")
    {
        Ant::Scene::ActorTypeCatalog catalog;
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        CHECK(catalog.CreateActor("UnknownActor", "Unknown") == nullptr);
        CHECK(catalog.GetTypeCount() == 1);
    }

    SECTION("null product")
    {
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            &MakeNullCatalogActor).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        CHECK(catalog.CreateActor("CatalogTestActor", "Null") == nullptr);
        CHECK(catalog.GetTypeCount() == 2);
        CHECK(catalog.IsFrozen());
    }

    SECTION("wrong exact dynamic type is destroyed")
    {
        WrongFactoryActor::s_DestructionCount = 0;
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            &MakeWrongFactoryActor).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        CHECK(catalog.CreateActor("CatalogTestActor", "Wrong Type") == nullptr);
        CHECK(WrongFactoryActor::s_DestructionCount == 1);
        CHECK(catalog.GetTypeCount() == 2);
        CHECK(catalog.IsFrozen());
    }

    SECTION("wrong authored name is rejected")
    {
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            &MakeWrongNameCatalogActor).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        CHECK(catalog.CreateActor("CatalogTestActor", "Requested Name") == nullptr);
        CHECK(catalog.GetTypeCount() == 2);
        CHECK(catalog.IsFrozen());
    }

    SECTION("factory exception propagates without catalog mutation")
    {
        CatalogTestActor::s_DestructionCount = 0;
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(
            catalog,
            "CatalogTestActor",
            &MakeThrowingCatalogActor).m_bSuccess);
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        REQUIRE(catalog.Freeze(registry).m_bSuccess);

        CHECK_THROWS_AS(
            catalog.CreateActor("CatalogTestActor", "Throws"),
            std::runtime_error);
        CHECK(CatalogTestActor::s_DestructionCount == 1);
        CHECK(catalog.GetTypeCount() == 2);
        CHECK(catalog.IsFrozen());
    }
}

TEST_CASE(
    "Actor type catalog reverse lookup uses exact dynamic runtime identity",
    "[Scene][Authoring][ActorTypeCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::Actor base("Base");
    CatalogTestActor registered("Registered");
    UnregisteredCatalogActor unregistered("Unregistered");

    CHECK(catalog.GetReflectedTypeName(base) == "Actor");
    CHECK(catalog.GetReflectedTypeName(registered) == "CatalogTestActor");
    CHECK(catalog.GetReflectedTypeName(unregistered).empty());
}

TEST_CASE(
    "World exposes the catalog-backed actor creation and mutation revision boundary",
    "[Scene][Authoring][WorldCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    CHECK(world.GetMutationRevision() != 0);
    CHECK(world.GetActorTypeCatalog() == nullptr);
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    CHECK(world.GetActorTypeCatalog() == &catalog);

    const Ant::Scene::ActorHandle created = world.SpawnActorByType(
        "CatalogTestActor",
        "Created");
    REQUIRE(created.IsValid());

    const Ant::Scene::SceneObjectId loadedId = Ant::Scene::SceneObjectId::Create(
        Ant::Guid::NewGuid()).GetValue();
    const Ant::Scene::ActorHandle loaded = world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Loaded",
        loadedId);
    REQUIRE(loaded.IsValid());

    REQUIRE(world.ReserveSceneObjectId(loadedId));
    REQUIRE(world.DestroyActor(loaded));
    world.ProcessPendingDestroy();
    const Ant::Scene::ActorHandle restored = world.RestoreActorByType(
        "CatalogTestActor",
        "Restored",
        loadedId);
    CHECK(restored.IsValid());
}

TEST_CASE(
    "Actor type catalog compatibility is schema based and requires both sides frozen",
    "[Scene][Authoring][WorldCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);

    Ant::Reflection::TypeRegistry compatible =
        MakeFrozenRegistryWithCatalogTestActor();
    CHECK_FALSE(catalog.IsCompatibleWith(compatible));
    REQUIRE(catalog.Freeze(compatible).m_bSuccess);
    CHECK(catalog.IsCompatibleWith(compatible));

    Ant::Reflection::TypeRegistry equivalent =
        MakeFrozenRegistryWithCatalogTestActor();
    CHECK(catalog.IsCompatibleWith(equivalent));

    Ant::Reflection::TypeRegistry moved(std::move(equivalent));
    CHECK(catalog.IsCompatibleWith(moved));

    Ant::Reflection::TypeRegistry unfrozen;
    REQUIRE(Ant::Scene::RegisterSceneReflection(unfrozen).m_bSuccess);
    REQUIRE(unfrozen.RegisterType(
        MakeReflectedActorType<CatalogTestActor>(
            "CatalogTestActor")).m_bSuccess);
    CHECK_FALSE(catalog.IsCompatibleWith(unfrozen));

    Ant::Reflection::TypeRegistry missing;
    REQUIRE(Ant::Scene::RegisterSceneReflection(missing).m_bSuccess);
    REQUIRE(missing.Freeze().m_bSuccess);
    CHECK_FALSE(catalog.IsCompatibleWith(missing));

    Ant::Reflection::TypeRegistry nonConstructible =
        MakeFrozenRegistryWithCatalogTestActor(false);
    CHECK_FALSE(catalog.IsCompatibleWith(nonConstructible));

    Ant::Reflection::TypeRegistry unrelated;
    REQUIRE(Ant::Scene::RegisterSceneReflection(unrelated).m_bSuccess);
    Ant::Reflection::TypeInfo unrelatedType(
        Ant::Reflection::TypeId::For<CatalogTestActor>(),
        "CatalogTestActor",
        "Test",
        sizeof(CatalogTestActor));
    unrelatedType.SetConstructible(true);
    REQUIRE(unrelated.RegisterType(std::move(unrelatedType)).m_bSuccess);
    REQUIRE(unrelated.Freeze().m_bSuccess);
    CHECK_FALSE(catalog.IsCompatibleWith(unrelated));
}

TEST_CASE(
    "World catalog binding is atomic and never retains an incompatible pair",
    "[Scene][Authoring][WorldCatalog][MutationRevision]")
{
    Ant::Scene::ActorTypeCatalog compatibleCatalog;
    REQUIRE(RegisterCatalogTestActor(compatibleCatalog).m_bSuccess);
    Ant::Reflection::TypeRegistry compatibleRegistry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(compatibleCatalog.Freeze(compatibleRegistry).m_bSuccess);

    Ant::Scene::ActorTypeCatalog incompatibleCatalog;
    REQUIRE(incompatibleCatalog.RegisterType<SecondCatalogActor>(
        "SecondCatalogActor",
        &MakeSecondCatalogActor).m_bSuccess);
    Ant::Reflection::TypeRegistry secondRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(secondRegistry).m_bSuccess);
    REQUIRE(secondRegistry.RegisterType(
        MakeReflectedActorType<SecondCatalogActor>(
            "SecondCatalogActor")).m_bSuccess);
    REQUIRE(secondRegistry.Freeze().m_bSuccess);
    REQUIRE(incompatibleCatalog.Freeze(secondRegistry).m_bSuccess);

    Ant::Scene::World world;
    const std::uint64_t initialRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SetActorTypeCatalog(&compatibleCatalog));
    CHECK(world.GetActorTypeCatalog() == nullptr);
    CHECK(world.GetMutationRevision() == initialRevision);

    Ant::Reflection::TypeRegistry unfrozenRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(unfrozenRegistry).m_bSuccess);
    world.SetTypeRegistry(&unfrozenRegistry);
    const std::uint64_t unfrozenRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SetActorTypeCatalog(&compatibleCatalog));
    CHECK(world.GetActorTypeCatalog() == nullptr);
    CHECK(world.GetMutationRevision() == unfrozenRevision);

    world.SetTypeRegistry(&compatibleRegistry);
    const std::uint64_t registryRevision = world.GetMutationRevision();
    REQUIRE(world.SetActorTypeCatalog(&compatibleCatalog));
    CHECK(world.GetActorTypeCatalog() == &compatibleCatalog);
    CHECK(world.GetMutationRevision() != registryRevision);

    const std::uint64_t boundRevision = world.GetMutationRevision();
    CHECK(world.SetActorTypeCatalog(&compatibleCatalog));
    CHECK(world.GetMutationRevision() == boundRevision);

    CHECK_FALSE(world.SetActorTypeCatalog(&incompatibleCatalog));
    CHECK(world.GetActorTypeCatalog() == &compatibleCatalog);
    CHECK(world.GetMutationRevision() == boundRevision);

    Ant::Reflection::TypeRegistry equivalentRegistry =
        MakeFrozenRegistryWithCatalogTestActor();
    world.SetTypeRegistry(&equivalentRegistry);
    CHECK(world.GetActorTypeCatalog() == nullptr);
    CHECK(world.GetMutationRevision() != boundRevision);

    const std::uint64_t equivalentRevision = world.GetMutationRevision();
    world.SetTypeRegistry(&equivalentRegistry);
    CHECK(world.GetMutationRevision() == equivalentRevision);

    world.SetTypeRegistry(&secondRegistry);
    CHECK(world.GetTypeRegistry() == &secondRegistry);
    CHECK(world.GetActorTypeCatalog() == nullptr);
    CHECK(world.GetMutationRevision() != equivalentRevision);

    const std::uint64_t clearedByRegistryRevision = world.GetMutationRevision();
    REQUIRE(world.SetActorTypeCatalog(nullptr));
    CHECK(world.GetMutationRevision() == clearedByRegistryRevision);

    world.SetTypeRegistry(nullptr);
    CHECK(world.GetTypeRegistry() == nullptr);
    CHECK(world.GetActorTypeCatalog() == nullptr);
    CHECK(world.GetMutationRevision() != clearedByRegistryRevision);
}

TEST_CASE(
    "World catalog creates base and derived actors through create load and restore paths",
    "[Scene][Authoring][WorldCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.RegisterType<SecondCatalogActor>(
        "SecondCatalogActor",
        &MakeSecondCatalogActor).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogActors();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    const Ant::Scene::ActorHandle baseHandle = world.SpawnActorByType(
        "Actor",
        "Base");
    const Ant::Scene::ActorHandle derivedHandle = world.SpawnActorByType(
        "CatalogTestActor",
        "Derived");
    const Ant::Scene::SceneObjectId loadedId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle loadedHandle = world.SpawnActorByTypeWithId(
        "SecondCatalogActor",
        "Loaded",
        loadedId);

    REQUIRE(baseHandle.IsValid());
    REQUIRE(derivedHandle.IsValid());
    REQUIRE(loadedHandle.IsValid());
    REQUIRE(world.ResolveActor(baseHandle) != nullptr);
    REQUIRE(world.ResolveActor(derivedHandle) != nullptr);
    REQUIRE(world.ResolveActor(loadedHandle) != nullptr);
    CHECK(typeid(*world.ResolveActor(baseHandle)) == typeid(Ant::Scene::Actor));
    CHECK(typeid(*world.ResolveActor(derivedHandle)) == typeid(CatalogTestActor));
    CHECK(typeid(*world.ResolveActor(loadedHandle)) == typeid(SecondCatalogActor));
    CHECK(world.ResolveActor(derivedHandle)->GetName() == "Derived");
    CHECK(world.ResolveActor(loadedHandle)->GetName() == "Loaded");
    CHECK(world.ResolveActor(loadedHandle)->GetSceneObjectId() == loadedId);

    const Ant::Scene::SceneObjectId derivedId =
        world.ResolveActor(derivedHandle)->GetSceneObjectId();
    const Ant::Scene::SceneObjectResolveResult exactDerived =
        world.GetSceneObjectRegistry().ResolveActor(
            derivedId,
            Ant::Reflection::TypeId::For<CatalogTestActor>());
    REQUIRE(exactDerived.IsResolved());
    CHECK(exactDerived.m_ReflectedType
        == Ant::Reflection::TypeId::For<CatalogTestActor>());

    const Ant::Scene::SceneObjectResolveResult derivedAsBase =
        world.GetSceneObjectRegistry().ResolveActor(
            derivedId,
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
    CHECK(derivedAsBase.IsResolved());
    CHECK(derivedAsBase.m_TypeValidation
        == Ant::Scene::SceneObjectTypeValidation::Matched);

    const Ant::Scene::SceneObjectResolveResult wrongExpectedType =
        world.GetSceneObjectRegistry().ResolveActor(
            derivedId,
            Ant::Reflection::TypeId::For<SecondCatalogActor>());
    CHECK(wrongExpectedType.m_Status
        == Ant::Scene::SceneObjectResolveStatus::ReflectedTypeMismatch);
    CHECK(wrongExpectedType.m_TypeValidation
        == Ant::Scene::SceneObjectTypeValidation::Mismatched);

    REQUIRE(world.ReserveSceneObjectId(loadedId));
    REQUIRE(world.DestroyActor(loadedHandle));
    world.ProcessPendingDestroy();
    REQUIRE(world.IsSceneObjectIdReserved(loadedId));

    const Ant::Scene::ActorHandle restoredHandle = world.RestoreActorByType(
        "SecondCatalogActor",
        "Restored",
        loadedId);
    REQUIRE(restoredHandle.IsValid());
    REQUIRE(world.ResolveActor(restoredHandle) != nullptr);
    CHECK(typeid(*world.ResolveActor(restoredHandle))
        == typeid(SecondCatalogActor));
    CHECK(world.ResolveActor(restoredHandle)->GetName() == "Restored");
    CHECK(world.ResolveActor(restoredHandle)->GetSceneObjectId() == loadedId);
    CHECK(restoredHandle != loadedHandle);
    CHECK_FALSE(world.IsSceneObjectIdReserved(loadedId));
}

TEST_CASE(
    "Registry actor type validation never guesses an unregistered derived runtime type",
    "[Scene][Authoring][WorldCatalog]")
{
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World catalogWorld;
    catalogWorld.SetTypeRegistry(&registry);
    REQUIRE(catalogWorld.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle unregisteredHandle =
        catalogWorld.SpawnActor<UnregisteredCatalogActor>("Unregistered");
    REQUIRE(unregisteredHandle.IsValid());
    const Ant::Scene::Actor* unregistered =
        catalogWorld.ResolveActor(unregisteredHandle);
    REQUIRE(unregistered != nullptr);

    const Ant::Scene::SceneObjectResolveResult unavailable =
        catalogWorld.GetSceneObjectRegistry().ResolveActor(
            unregistered->GetSceneObjectId(),
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
    CHECK(unavailable.m_Status
        == Ant::Scene::SceneObjectResolveStatus::ReflectedTypeUnavailable);
    CHECK(unavailable.m_TypeValidation
        == Ant::Scene::SceneObjectTypeValidation::Unavailable);

    Ant::Scene::World legacyWorld;
    legacyWorld.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle baseHandle = legacyWorld.SpawnActor("Base");
    REQUIRE(baseHandle.IsValid());
    const Ant::Scene::Actor* base = legacyWorld.ResolveActor(baseHandle);
    REQUIRE(base != nullptr);
    CHECK(legacyWorld.GetSceneObjectRegistry().ResolveActor(
        base->GetSceneObjectId(),
        Ant::Reflection::TypeId::For<Ant::Scene::Actor>()).IsResolved());

    const Ant::Scene::ActorHandle legacyDerivedHandle =
        legacyWorld.SpawnActor<UnregisteredCatalogActor>("Legacy Derived");
    REQUIRE(legacyDerivedHandle.IsValid());
    const Ant::Scene::Actor* legacyDerived =
        legacyWorld.ResolveActor(legacyDerivedHandle);
    REQUIRE(legacyDerived != nullptr);
    CHECK(legacyWorld.GetSceneObjectRegistry().ResolveActor(
        legacyDerived->GetSceneObjectId(),
        Ant::Reflection::TypeId::For<Ant::Scene::Actor>()).m_Status
        == Ant::Scene::SceneObjectResolveStatus::ReflectedTypeUnavailable);
}

TEST_CASE(
    "Typed actor factory failures leave the live World bit-for-bit observable unchanged",
    "[Scene][Authoring][WorldCatalog]")
{
    SECTION("unknown reflected type")
    {
        CheckFailedTypedCreateAndLoadAreAtomic(
            &MakeCatalogTestActor,
            "UnknownActor",
            false);
    }
    SECTION("null factory product")
    {
        CheckFailedTypedCreateAndLoadAreAtomic(
            &MakeNullCatalogActor,
            "CatalogTestActor",
            false);
    }
    SECTION("wrong dynamic type")
    {
        FactoryLifecycleProbeComponent::s_RegisterCount = 0;
        CheckFailedTypedCreateAndLoadAreAtomic(
            &MakeWrongFactoryActor,
            "CatalogTestActor",
            false);
        CHECK(FactoryLifecycleProbeComponent::s_RegisterCount == 0);
    }
    SECTION("changed authored name")
    {
        CheckFailedTypedCreateAndLoadAreAtomic(
            &MakeWrongNameCatalogActor,
            "CatalogTestActor",
            false);
    }
    SECTION("throwing factory")
    {
        CheckFailedTypedCreateAndLoadAreAtomic(
            &MakeThrowingCatalogActor,
            "CatalogTestActor",
            true);
    }
}

TEST_CASE(
    "Typed actor load rejects invalid duplicate and reserved IDs atomically",
    "[Scene][Authoring][WorldCatalog]")
{
    g_CatalogFactoryInvocationCount = 0;
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(
        catalog,
        "CatalogTestActor",
        &MakeCountingCatalogTestActor).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle existing = world.SpawnActorByType(
        "CatalogTestActor",
        "Existing");
    REQUIRE(existing.IsValid());
    REQUIRE(g_CatalogFactoryInvocationCount == 1);
    const Ant::Scene::SceneObjectId existingId =
        world.ResolveActor(existing)->GetSceneObjectId();

    const WorldFingerprint invalidBefore = CaptureWorldFingerprint(world);
    const std::uint64_t invalidRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Invalid",
        {}).IsValid());
    CHECK(g_CatalogFactoryInvocationCount == 1);
    CHECK(CaptureWorldFingerprint(world) == invalidBefore);
    CHECK(world.GetMutationRevision() == invalidRevision);

    const WorldFingerprint duplicateBefore = CaptureWorldFingerprint(world);
    const std::uint64_t duplicateRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Duplicate",
        existingId).IsValid());
    CHECK(g_CatalogFactoryInvocationCount == 2);
    CHECK(CaptureWorldFingerprint(world) == duplicateBefore);
    CHECK(world.GetMutationRevision() == duplicateRevision);

    REQUIRE(world.ReserveSceneObjectId(existingId));
    const WorldFingerprint reservedBefore = CaptureWorldFingerprint(world);
    const std::uint64_t reservedRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Reserved",
        existingId).IsValid());
    CHECK(g_CatalogFactoryInvocationCount == 3);
    CHECK(CaptureWorldFingerprint(world) == reservedBefore);
    CHECK(world.GetMutationRevision() == reservedRevision);
    CHECK(world.IsSceneObjectIdReserved(existingId));
}

TEST_CASE(
    "Typed actor restore retains its tombstone after every factory failure",
    "[Scene][Authoring][WorldCatalog]")
{
    SECTION("unknown reflected type")
    {
        CheckFailedTypedRestoreIsAtomic(
            &MakeCatalogTestActor,
            "UnknownActor",
            false);
    }
    SECTION("null factory product")
    {
        CheckFailedTypedRestoreIsAtomic(
            &MakeNullCatalogActor,
            "CatalogTestActor",
            false);
    }
    SECTION("wrong dynamic type")
    {
        CheckFailedTypedRestoreIsAtomic(
            &MakeWrongFactoryActor,
            "CatalogTestActor",
            false);
    }
    SECTION("changed authored name")
    {
        CheckFailedTypedRestoreIsAtomic(
            &MakeWrongNameCatalogActor,
            "CatalogTestActor",
            false);
    }
    SECTION("throwing factory")
    {
        CheckFailedTypedRestoreIsAtomic(
            &MakeThrowingCatalogActor,
            "CatalogTestActor",
            true);
    }
}

TEST_CASE(
    "Typed actor restore protects the reservation before invoking its factory",
    "[Scene][Authoring][WorldCatalog]")
{
    g_CatalogFactoryInvocationCount = 0;
    g_RestoreFactoryReleaseResult = true;
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(
        catalog,
        "CatalogTestActor",
        &MakeReservationProbingActor).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId id = MakeSceneObjectId();
    const Ant::Scene::ActorHandle original = world.SpawnActorWithId(
        "Original",
        id);
    REQUIRE(original.IsValid());
    REQUIRE(world.ReserveSceneObjectId(id));
    REQUIRE(world.DestroyActor(original));
    world.ProcessPendingDestroy();

    g_RestoreFactoryWorld = &world;
    g_RestoreFactoryId = id;
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    CHECK_THROWS_AS(
        world.RestoreActorByType(
            "CatalogTestActor",
            "Restored",
            id),
        std::runtime_error);
    g_RestoreFactoryWorld = nullptr;

    CHECK(g_CatalogFactoryInvocationCount == 1);
    CHECK_FALSE(g_RestoreFactoryReleaseResult);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(world.IsSceneObjectIdReserved(id));
}

TEST_CASE(
    "Typed actor restore rejects a component reservation before factory invocation",
    "[Scene][Authoring][WorldCatalog]")
{
    g_CatalogFactoryInvocationCount = 0;
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(
        catalog,
        "CatalogTestActor",
        &MakeCountingCatalogTestActor).m_bSuccess);
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor* owner = world.ResolveActor(ownerHandle);
    REQUIRE(owner != nullptr);
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId();
    Ant::Scene::ActorComponent* component = owner->AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(component != nullptr);
    const Ant::Scene::ComponentHandle componentHandle = component->GetHandle();
    REQUIRE(world.ReserveSceneObjectId(componentId));
    REQUIRE(owner->RemoveComponent(componentHandle));

    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    CHECK_FALSE(world.RestoreActorByType(
        "CatalogTestActor",
        "Wrong Kind",
        componentId).IsValid());
    CHECK(g_CatalogFactoryInvocationCount == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(world.IsSceneObjectIdReserved(componentId));
}

TEST_CASE(
    "World mutation revision tracks actor identity and reservation changes only on success",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World world;
    REQUIRE(world.GetMutationRevision() != 0);

    const std::uint64_t initialRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SpawnActorWithId("Invalid", {}).IsValid());
    CHECK(world.GetMutationRevision() == initialRevision);

    const Ant::Scene::ActorHandle created = world.SpawnActor("Created");
    REQUIRE(created.IsValid());
    CHECK(world.GetMutationRevision() != initialRevision);
    const Ant::Scene::SceneObjectId createdId =
        world.ResolveActor(created)->GetSceneObjectId();

    const std::uint64_t duplicateRevision = world.GetMutationRevision();
    CHECK_FALSE(world.SpawnActorWithId("Duplicate", createdId).IsValid());
    CHECK(world.GetMutationRevision() == duplicateRevision);

    const std::uint64_t invalidDestroyRevision = world.GetMutationRevision();
    CHECK_FALSE(world.DestroyActor({}));
    CHECK(world.GetMutationRevision() == invalidDestroyRevision);
    REQUIRE(world.DestroyActor(created));
    const std::uint64_t destroyRevision = world.GetMutationRevision();
    CHECK(destroyRevision != invalidDestroyRevision);
    CHECK_FALSE(world.DestroyActor(created));
    CHECK(world.GetMutationRevision() == destroyRevision);
    world.ProcessPendingDestroy();
    CHECK(world.GetMutationRevision() == destroyRevision);

    const Ant::Scene::SceneObjectId loadedId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle loaded = world.SpawnActorWithId(
        "Loaded",
        loadedId);
    REQUIRE(loaded.IsValid());
    const std::uint64_t loadedRevision = world.GetMutationRevision();
    CHECK(loadedRevision != destroyRevision);

    REQUIRE(world.ReserveSceneObjectId(loadedId));
    const std::uint64_t reservedRevision = world.GetMutationRevision();
    CHECK(reservedRevision != loadedRevision);
    CHECK_FALSE(world.ReserveSceneObjectId(loadedId));
    CHECK(world.GetMutationRevision() == reservedRevision);
    REQUIRE(world.ReleaseSceneObjectIdReservation(loadedId));
    const std::uint64_t releasedRevision = world.GetMutationRevision();
    CHECK(releasedRevision != reservedRevision);
    CHECK_FALSE(world.ReleaseSceneObjectIdReservation(loadedId));
    CHECK(world.GetMutationRevision() == releasedRevision);

    REQUIRE(world.ReserveSceneObjectId(loadedId));
    REQUIRE(world.DestroyActor(loaded));
    world.ProcessPendingDestroy();
    const std::uint64_t beforeRestore = world.GetMutationRevision();
    const Ant::Scene::ActorHandle restored = world.RestoreActor(
        "Restored",
        loadedId);
    REQUIRE(restored.IsValid());
    CHECK(world.GetMutationRevision() != beforeRestore);
    CHECK_FALSE(world.IsSceneObjectIdReserved(loadedId));
}

TEST_CASE(
    "World mutation revision tracks component create load restore and physical removal",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);

    const std::uint64_t beforeCreate = world.GetMutationRevision();
    Ant::Scene::ActorComponent& created =
        actor->AddComponent<Ant::Scene::ActorComponent>();
    CHECK(world.GetMutationRevision() != beforeCreate);

    const std::uint64_t beforeNull = world.GetMutationRevision();
    CHECK(actor->AddComponent(Ant::UniquePtr<Ant::Scene::ActorComponent>{}) == nullptr);
    CHECK(world.GetMutationRevision() == beforeNull);

    const std::uint64_t beforeInvalidLoad = world.GetMutationRevision();
    CHECK(actor->AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        {}) == nullptr);
    CHECK(world.GetMutationRevision() == beforeInvalidLoad);

    const Ant::Scene::SceneObjectId createdId = created.GetSceneObjectId();
    const std::uint64_t beforeDuplicate = world.GetMutationRevision();
    CHECK(actor->AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        createdId) == nullptr);
    CHECK(world.GetMutationRevision() == beforeDuplicate);

    const Ant::Scene::SceneObjectId loadedId = MakeSceneObjectId();
    const std::uint64_t beforeLoad = world.GetMutationRevision();
    Ant::Scene::ActorComponent* loaded = actor->AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        loadedId);
    REQUIRE(loaded != nullptr);
    CHECK(world.GetMutationRevision() != beforeLoad);
    const Ant::Scene::ComponentHandle loadedHandle = loaded->GetHandle();

    REQUIRE(world.ReserveSceneObjectId(loadedId));
    const std::uint64_t beforeRemove = world.GetMutationRevision();
    REQUIRE(actor->RemoveComponent(loadedHandle));
    CHECK(world.GetMutationRevision() != beforeRemove);

    const std::uint64_t beforeRestore = world.GetMutationRevision();
    Ant::Scene::ActorComponent* restored = actor->RestoreComponent(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        loadedId);
    REQUIRE(restored != nullptr);
    CHECK(world.GetMutationRevision() != beforeRestore);
    CHECK_FALSE(world.IsSceneObjectIdReserved(loadedId));

    const Ant::Scene::ComponentHandle restoredHandle = restored->GetHandle();
    const std::uint64_t beforeInvalidRemove = world.GetMutationRevision();
    CHECK_FALSE(actor->RemoveComponent({}));
    CHECK(world.GetMutationRevision() == beforeInvalidRemove);
    REQUIRE(actor->RemoveComponent(restoredHandle));
    const std::uint64_t removedRevision = world.GetMutationRevision();
    CHECK(removedRevision != beforeInvalidRemove);
    CHECK_FALSE(actor->RemoveComponent(restoredHandle));
    CHECK(world.GetMutationRevision() == removedRevision);
}

TEST_CASE(
    "Rejected identity publication restores Actor and Component handle allocation state",
    "[Scene][Authoring][MutationRevision]")
{
    SECTION("Actor duplicate ID")
    {
        Ant::Scene::World control;
        Ant::Scene::World exercised;
        const Ant::Scene::SceneObjectId existingId = MakeSceneObjectId();
        REQUIRE(control.SpawnActorWithId("Existing", existingId).IsValid());
        REQUIRE(exercised.SpawnActorWithId("Existing", existingId).IsValid());
        REQUIRE(control.GetMutationRevision() == exercised.GetMutationRevision());

        const std::uint64_t beforeRejected = exercised.GetMutationRevision();
        CHECK_FALSE(exercised.SpawnActorWithId(
            "Rejected Duplicate",
            existingId).IsValid());
        CHECK(exercised.GetMutationRevision() == beforeRejected);

        const Ant::Scene::SceneObjectId nextId = MakeSceneObjectId();
        const Ant::Scene::ActorHandle controlNext =
            control.SpawnActorWithId("Next", nextId);
        const Ant::Scene::ActorHandle exercisedNext =
            exercised.SpawnActorWithId("Next", nextId);
        REQUIRE(controlNext.IsValid());
        REQUIRE(exercisedNext.IsValid());
        CHECK(exercisedNext == controlNext);
        CHECK(exercised.GetMutationRevision() == control.GetMutationRevision());
    }

    SECTION("Component duplicate ID")
    {
        Ant::Scene::World control;
        Ant::Scene::World exercised;
        Ant::Scene::Actor* controlOwner = control.ResolveActor(
            control.SpawnActor("Owner"));
        Ant::Scene::Actor* exercisedOwner = exercised.ResolveActor(
            exercised.SpawnActor("Owner"));
        REQUIRE(controlOwner != nullptr);
        REQUIRE(exercisedOwner != nullptr);

        const Ant::Scene::SceneObjectId existingId = MakeSceneObjectId();
        Ant::Scene::ActorComponent* controlExisting =
            controlOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                existingId);
        Ant::Scene::ActorComponent* exercisedExisting =
            exercisedOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                existingId);
        REQUIRE(controlExisting != nullptr);
        REQUIRE(exercisedExisting != nullptr);
        REQUIRE(controlExisting->GetHandle() == exercisedExisting->GetHandle());
        REQUIRE(control.GetMutationRevision() == exercised.GetMutationRevision());

        const std::uint64_t beforeRejected = exercised.GetMutationRevision();
        CHECK(exercisedOwner->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::ActorComponent>(),
            existingId) == nullptr);
        CHECK(exercised.GetMutationRevision() == beforeRejected);

        const Ant::Scene::SceneObjectId nextId = MakeSceneObjectId();
        Ant::Scene::ActorComponent* controlNext =
            controlOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                nextId);
        Ant::Scene::ActorComponent* exercisedNext =
            exercisedOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                nextId);
        REQUIRE(controlNext != nullptr);
        REQUIRE(exercisedNext != nullptr);
        CHECK(exercisedNext->GetHandle() == controlNext->GetHandle());
        CHECK(exercised.GetMutationRevision() == control.GetMutationRevision());
    }
}

TEST_CASE(
    "Rejected identity publication preserves recycled Actor and Component handles",
    "[Scene][Authoring][MutationRevision]")
{
    SECTION("recycled Actor slot")
    {
        Ant::Scene::World control;
        Ant::Scene::World exercised;
        const Ant::Scene::SceneObjectId existingId = MakeSceneObjectId();
        REQUIRE(control.SpawnActorWithId("Existing", existingId).IsValid());
        REQUIRE(exercised.SpawnActorWithId("Existing", existingId).IsValid());

        const Ant::Scene::SceneObjectId retiredId = MakeSceneObjectId();
        const Ant::Scene::ActorHandle controlRetired =
            control.SpawnActorWithId("Retired", retiredId);
        const Ant::Scene::ActorHandle exercisedRetired =
            exercised.SpawnActorWithId("Retired", retiredId);
        REQUIRE(control.DestroyActor(controlRetired));
        REQUIRE(exercised.DestroyActor(exercisedRetired));
        control.ProcessPendingDestroy();
        exercised.ProcessPendingDestroy();

        const std::uint64_t beforeRejected = exercised.GetMutationRevision();
        CHECK_FALSE(exercised.SpawnActorWithId(
            "Rejected Duplicate",
            existingId).IsValid());
        CHECK(exercised.GetMutationRevision() == beforeRejected);

        const Ant::Scene::SceneObjectId nextId = MakeSceneObjectId();
        const Ant::Scene::ActorHandle controlNext =
            control.SpawnActorWithId("Next", nextId);
        const Ant::Scene::ActorHandle exercisedNext =
            exercised.SpawnActorWithId("Next", nextId);
        CHECK(exercisedNext == controlNext);
        CHECK(exercised.GetMutationRevision() == control.GetMutationRevision());
    }

    SECTION("recycled Component slot")
    {
        Ant::Scene::World control;
        Ant::Scene::World exercised;
        Ant::Scene::Actor* controlOwner = control.ResolveActor(
            control.SpawnActor("Owner"));
        Ant::Scene::Actor* exercisedOwner = exercised.ResolveActor(
            exercised.SpawnActor("Owner"));
        REQUIRE(controlOwner != nullptr);
        REQUIRE(exercisedOwner != nullptr);

        const Ant::Scene::SceneObjectId existingId = MakeSceneObjectId();
        REQUIRE(controlOwner->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::ActorComponent>(),
            existingId) != nullptr);
        REQUIRE(exercisedOwner->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::ActorComponent>(),
            existingId) != nullptr);

        const Ant::Scene::SceneObjectId retiredId = MakeSceneObjectId();
        Ant::Scene::ActorComponent* controlRetired =
            controlOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                retiredId);
        Ant::Scene::ActorComponent* exercisedRetired =
            exercisedOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                retiredId);
        REQUIRE(controlRetired != nullptr);
        REQUIRE(exercisedRetired != nullptr);
        REQUIRE(controlOwner->RemoveComponent(controlRetired->GetHandle()));
        REQUIRE(exercisedOwner->RemoveComponent(exercisedRetired->GetHandle()));

        const std::uint64_t beforeRejected = exercised.GetMutationRevision();
        CHECK(exercisedOwner->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::ActorComponent>(),
            existingId) == nullptr);
        CHECK(exercised.GetMutationRevision() == beforeRejected);

        const Ant::Scene::SceneObjectId nextId = MakeSceneObjectId();
        Ant::Scene::ActorComponent* controlNext =
            controlOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                nextId);
        Ant::Scene::ActorComponent* exercisedNext =
            exercisedOwner->AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                nextId);
        REQUIRE(controlNext != nullptr);
        REQUIRE(exercisedNext != nullptr);
        CHECK(exercisedNext->GetHandle() == controlNext->GetHandle());
        CHECK(exercised.GetMutationRevision() == control.GetMutationRevision());
    }
}

TEST_CASE(
    "World mutation revision tracks root and attachment topology but ignores semantic no-ops",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);
    Ant::Scene::SceneComponent& first =
        actor->AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& second =
        actor->AddComponent<Ant::Scene::SceneComponent>();
    REQUIRE(actor->GetRootComponent() == &first);

    const std::uint64_t sameRootRevision = world.GetMutationRevision();
    actor->SetRootComponent(&first);
    CHECK(world.GetMutationRevision() == sameRootRevision);
    actor->SetRootComponent(&second);
    const std::uint64_t changedRootRevision = world.GetMutationRevision();
    CHECK(changedRootRevision != sameRootRevision);
    actor->SetRootComponent(&second);
    CHECK(world.GetMutationRevision() == changedRootRevision);

    first.AttachTo(second);
    const std::uint64_t attachedRevision = world.GetMutationRevision();
    CHECK(attachedRevision != changedRootRevision);
    first.AttachTo(second);
    CHECK(world.GetMutationRevision() == attachedRevision);
    first.DetachFromParent();
    const std::uint64_t detachedRevision = world.GetMutationRevision();
    CHECK(detachedRevision != attachedRevision);
    first.DetachFromParent();
    CHECK(world.GetMutationRevision() == detachedRevision);

    first.SetRelativeLocation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f));
    const std::uint64_t authoredRevision = world.GetMutationRevision();
    CHECK(authoredRevision != detachedRevision);
    first.SetRelativeLocation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f));
    CHECK(world.GetMutationRevision() == authoredRevision);
}

TEST_CASE(
    "World mutation revision advances when legacy component lifecycle failures retain a mutation",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle ownerHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor* owner = world.ResolveActor(ownerHandle);
    REQUIRE(owner != nullptr);

    const std::uint64_t beforeRegisterFailure = world.GetMutationRevision();
    CHECK_THROWS_AS(
        owner->AddComponent<ThrowOnRegisterComponent>(),
        std::runtime_error);
    CHECK(owner->GetComponent<ThrowOnRegisterComponent>() != nullptr);
    CHECK(world.GetMutationRevision() != beforeRegisterFailure);

    ThrowOnUnregisterComponent& unregistering =
        owner->AddComponent<ThrowOnUnregisterComponent>();
    const Ant::Scene::ComponentHandle unregisteringHandle =
        unregistering.GetHandle();
    const std::uint64_t beforeUnregisterFailure = world.GetMutationRevision();
    CHECK_THROWS_AS(
        owner->RemoveComponent(unregisteringHandle),
        std::runtime_error);
    CHECK(owner->ResolveComponent(unregisteringHandle) == nullptr);
    CHECK(world.GetMutationRevision() != beforeUnregisterFailure);

    const Ant::Scene::SceneObjectId restoreId = MakeSceneObjectId();
    Ant::Scene::ActorComponent* original = owner->AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        restoreId);
    REQUIRE(original != nullptr);
    const Ant::Scene::ComponentHandle originalHandle = original->GetHandle();
    REQUIRE(world.ReserveSceneObjectId(restoreId));
    REQUIRE(owner->RemoveComponent(originalHandle));
    const std::uint64_t beforeRestoreFailure = world.GetMutationRevision();
    CHECK_THROWS_AS(
        owner->RestoreComponent(
            Ant::MakeUnique<ThrowOnRegisterComponent>(),
            restoreId),
        std::runtime_error);
    CHECK(owner->GetComponent<ThrowOnRegisterComponent>() != nullptr);
    CHECK(world.GetMutationRevision() != beforeRestoreFailure);
    CHECK_FALSE(world.IsSceneObjectIdReserved(restoreId));
}

TEST_CASE(
    "World mutation revision advances when actor lifecycle rollback retires an exposed handle",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World world;
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    CHECK_THROWS_AS(
        world.SpawnActor<ActorWithThrowingRegisterComponent>("Rejected"),
        std::runtime_error);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() != revisionBefore);
}

TEST_CASE(
    "World mutation revision advances only for published whole-World replacement",
    "[Scene][Authoring][MutationRevision]")
{
    Ant::Scene::World destination;
    REQUIRE(destination.SpawnActor("Old").IsValid());
    Ant::Scene::World replacement(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(replacement.SpawnActor("New").IsValid());

    const std::uint64_t beforePublish = destination.GetMutationRevision();
    const Ant::Scene::WorldReplacementResult published =
        destination.ReplaceContents(std::move(replacement));
    REQUIRE(published.m_bPublished);
    CHECK(destination.GetMutationRevision() != beforePublish);

    Ant::Scene::World invalidReplacement;
    REQUIRE(invalidReplacement.SpawnActor("Invalid").IsValid());
    const WorldFingerprint beforeReject = CaptureWorldFingerprint(destination);
    const std::uint64_t rejectedRevision = destination.GetMutationRevision();
    const Ant::Scene::WorldReplacementResult rejected =
        destination.ReplaceContents(std::move(invalidReplacement));
    CHECK_FALSE(rejected.m_bPublished);
    CHECK(CaptureWorldFingerprint(destination) == beforeReject);
    CHECK(destination.GetMutationRevision() == rejectedRevision);

    const Ant::Scene::WorldReplacementResult selfRejected =
        destination.ReplaceContents(std::move(destination));
    CHECK_FALSE(selfRejected.m_bPublished);
    CHECK(destination.GetMutationRevision() == rejectedRevision);
}

TEST_CASE(
    "World mutation batch owns a non-zero gate and keeps ordinary reads on the committed graph",
    "[Scene][Authoring][MutationBatch][Gate]")
{
    using Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry;
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Committed");
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);
    Ant::Scene::SceneComponent& component =
        actor->AddComponent<Ant::Scene::SceneComponent>();
    const Ant::Scene::ComponentHandle componentHandle = component.GetHandle();
    const std::string originalLabel = actor->GetDebugLabel();
    const Ant::Math::Transform originalTransform =
        component.GetRelativeTransform();
    const std::uint64_t originalRevision = world.GetMutationRevision();
    const std::uint64_t previousGeneration =
        WorldMutationBatchTestAccess::GetNextGeneration(world);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.IsRecording());
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(world) != 0);
    CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world)
        != previousGeneration);

    auto nested = world.BeginMutationBatch();
    REQUIRE_FALSE(nested.HasValue());
    CHECK(nested.GetError() == Ant::Scene::WorldMutationError::WorldBusy);
    CHECK_FALSE(world.DestroyActor(actorHandle));
    CHECK_FALSE(world.ReserveSceneObjectId(MakeSceneObjectId()));
    CHECK(world.ResolveActor(actorHandle) == nullptr);
    CHECK(world.ResolveComponent(actorHandle, componentHandle) == nullptr);
    CHECK(static_cast<const Ant::Scene::World&>(world).ResolveActor(actorHandle)
        == actor);
    CHECK(static_cast<const Ant::Scene::World&>(world).ResolveComponent(
        actorHandle,
        componentHandle) == &component);

    std::size_t visitedActors = 0;
    static_cast<const Ant::Scene::World&>(world).ForEachActor(
        [&](const Ant::Scene::Actor& visited)
        {
            CHECK(&visited == actor);
            ++visitedActors;
        });
    CHECK(visitedActors == 1);

    actor->SetDebugLabel("blocked");
    component.SetRelativeLocation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f));
    world.SetTypeRegistry(nullptr);
    world.BeginPlay();
    world.Tick(1.0 / 60.0);
    world.EndPlay();
    world.ProcessPendingDestroy();
    world.EndFrame();

    CHECK(actor->GetDebugLabel() == originalLabel);
    CHECK(component.GetRelativeTransform().IsNearlyEqual(originalTransform));
    CHECK(world.GetTypeRegistry() == &registry);
    CHECK_FALSE(WorldMutationBatchTestAccess::HasBegunPlay(world));
    CHECK(world.GetMutationRevision() == originalRevision);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    auto replacement = world.PrepareReplacement(std::move(staging));
    CHECK_FALSE(replacement.HasValue());

    batch.Abort();
    CHECK_FALSE(batch.IsRecording());
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(world) == 0);
    CHECK(world.ResolveActor(actorHandle) == actor);
    CHECK(world.DestroyActor(actorHandle));
    batch.Abort();
}

TEST_CASE(
    "World mutation batch Begin classifies pre-gate rejection without advancing generation",
    "[Scene][Authoring][MutationBatch][Gate]")
{
    using Ant::Scene::WorldMutationBatchTestAccess;

    SECTION("deferred lifecycle")
    {
        Ant::Scene::World world(Ant::Scene::WorldLifecycleMode::Deferred);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError()
            == Ant::Scene::WorldMutationError::LifecycleNotImmediate);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
    }

    SECTION("frozen or consumed")
    {
        Ant::Scene::World world;
        WorldMutationBatchTestAccess::SetContentsConsumed(world, true);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError()
            == Ant::Scene::WorldMutationError::WorldFrozenOrConsumed);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
    }

    SECTION("lifecycle callback")
    {
        Ant::Scene::World world;
        WorldMutationBatchTestAccess::SetLifecycleCallbackDepth(world, 1);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError()
            == Ant::Scene::WorldMutationError::LifecycleCallbackActive);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
        WorldMutationBatchTestAccess::SetLifecycleCallbackDepth(world, 0);
    }

    SECTION("pending destroy processing")
    {
        Ant::Scene::World world;
        WorldMutationBatchTestAccess::SetProcessingPendingDestroy(world, true);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError() == Ant::Scene::WorldMutationError::PendingDestroy);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
        WorldMutationBatchTestAccess::SetProcessingPendingDestroy(world, false);
    }

    SECTION("outer public operation")
    {
        Ant::Scene::World world;
        WorldMutationBatchTestAccess::SetPublicOperationDepth(world, 1);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError() == Ant::Scene::WorldMutationError::WorldBusy);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
        WorldMutationBatchTestAccess::SetPublicOperationDepth(world, 0);
    }

    SECTION("candidate discard")
    {
        Ant::Scene::World world;
        WorldMutationBatchTestAccess::SetCandidateDiscardDepth(world, 1);
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError() == Ant::Scene::WorldMutationError::WorldBusy);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
        WorldMutationBatchTestAccess::SetCandidateDiscardDepth(world, 0);
    }

    SECTION("replacement permit")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        auto prepared = destination.PrepareReplacement(std::move(staging));
        REQUIRE(prepared.HasValue());
        auto permit = destination.PreflightPreparedReplacement(
            std::move(prepared.GetValue()));
        REQUIRE(permit.HasValue());
        auto result = destination.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError() == Ant::Scene::WorldMutationError::WorldBusy);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(destination) == 0);
        permit.GetValue().Abort();
    }

    SECTION("State allocation failure")
    {
        Ant::Scene::World world;
        Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        auto result = world.BeginMutationBatch();
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError()
            == Ant::Scene::WorldMutationError::AllocationFailed);
        CHECK(WorldMutationBatchTestAccess::GetNextGeneration(world) == 0);
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(world) == 0);
    }
}

TEST_CASE(
    "World mutation batch moves and releases only its matching generation",
    "[Scene][Authoring][MutationBatch][Gate]")
{
    using Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Scene::World firstWorld;
    Ant::Scene::World secondWorld;
    auto firstBegin = firstWorld.BeginMutationBatch();
    auto secondBegin = secondWorld.BeginMutationBatch();
    REQUIRE(firstBegin.HasValue());
    REQUIRE(secondBegin.HasValue());
    Ant::Scene::WorldMutationBatch first(std::move(firstBegin.GetValue()));
    Ant::Scene::WorldMutationBatch second(std::move(secondBegin.GetValue()));
    const std::uint64_t secondGeneration =
        WorldMutationBatchTestAccess::GetActiveGeneration(secondWorld);

    CHECK_FALSE(WorldMutationBatchTestAccess::TryReleaseGate(
        secondWorld,
        secondGeneration + 1));
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(secondWorld)
        == secondGeneration);

    first = std::move(second);
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(firstWorld) == 0);
    CHECK_FALSE(second.IsRecording());
    CHECK(first.IsRecording());
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(secondWorld)
        == secondGeneration);
    first.Abort();
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(secondWorld) == 0);

    Ant::Scene::World wrapWorld;
    WorldMutationBatchTestAccess::SetNextGeneration(
        wrapWorld,
        std::numeric_limits<std::uint64_t>::max());
    auto wrapBegin = wrapWorld.BeginMutationBatch();
    REQUIRE(wrapBegin.HasValue());
    CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(wrapWorld) == 1);
    wrapBegin.GetValue().Abort();
}

TEST_CASE(
    "Mutation batch publication stales a prepared replacement while Abort preserves it",
    "[Scene][Authoring][MutationBatch][Gate][PreparedReplacement]")
{
    SECTION("published batch advances the destination revision")
    {
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle oldHandle =
            destination.SpawnActor("Old");
        const Ant::Scene::Actor* const oldActor =
            destination.ResolveActor(oldHandle);
        REQUIRE(oldActor != nullptr);
        const Ant::Scene::SceneObjectId oldId = oldActor->GetSceneObjectId();

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        REQUIRE(staging.SpawnActor("Candidate").IsValid());
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE(replacement.HasValue());
        const std::uint64_t preparedRevision =
            destination.GetMutationRevision();

        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(oldId).HasValue());
        auto preparedMutation = std::move(batch).PrepareCommit();
        REQUIRE(preparedMutation.HasValue());
        const Ant::Scene::WorldMutationCommitResult mutationResult =
            destination.CommitPreparedMutation(
                std::move(preparedMutation.GetValue()));
        REQUIRE(mutationResult.m_Status
            == Ant::Scene::WorldMutationCommitStatus::Published);
        CHECK(destination.GetMutationRevision() != preparedRevision);

        const Ant::Scene::WorldReplacementResult replacementResult =
            destination.CommitPreparedReplacement(
                std::move(replacement.GetValue()));
        CHECK(replacementResult.m_Status
            == Ant::Scene::WorldReplacementCommitStatus::StaleDestination);
        CHECK_FALSE(replacementResult.m_bPublished);
        CHECK(destination.GetActorCount() == 0);
    }

    SECTION("aborted batch leaves the prepared replacement valid")
    {
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle oldHandle =
            destination.SpawnActor("Old");
        const Ant::Scene::Actor* const oldActor =
            destination.ResolveActor(oldHandle);
        REQUIRE(oldActor != nullptr);
        const Ant::Scene::SceneObjectId oldId = oldActor->GetSceneObjectId();

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle candidateHandle =
            staging.SpawnActor("Candidate");
        REQUIRE(candidateHandle.IsValid());
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE(replacement.HasValue());
        const std::uint64_t preparedRevision =
            destination.GetMutationRevision();

        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(oldId).HasValue());
        batch.Abort();
        CHECK(destination.GetMutationRevision() == preparedRevision);

        const Ant::Scene::WorldReplacementResult replacementResult =
            destination.CommitPreparedReplacement(
                std::move(replacement.GetValue()));
        REQUIRE(replacementResult.m_Status
            == Ant::Scene::WorldReplacementCommitStatus::Published);
        REQUIRE(replacementResult.m_HandleRemaps.size() == 1);
        CHECK(replacementResult.m_HandleRemaps.front().m_StagingHandle
            == candidateHandle);
        CHECK(destination.GetActorCount() == 1);
    }
}

TEST_CASE(
    "An active mutation batch blocks replacement Prepare Preflight and direct Commit",
    "[Scene][Authoring][MutationBatch][Gate][PreparedReplacement]")
{
    using Ant::Scene::WorldMutationBatchTestAccess;

    SECTION("Prepare")
    {
        Ant::Scene::World destination;
        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const std::uint64_t generation =
            WorldMutationBatchTestAccess::GetActiveGeneration(destination);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE_FALSE(replacement.HasValue());
        CHECK(replacement.GetError()
            == Ant::Scene::WorldReplacementPrepareError::
                DestinationReplacementInProgress);
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(destination)
            == generation);
        batch.Abort();
    }

    SECTION("Preflight")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE(replacement.HasValue());
        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const std::uint64_t generation =
            WorldMutationBatchTestAccess::GetActiveGeneration(destination);

        auto preflight = destination.PreflightPreparedReplacement(
            std::move(replacement.GetValue()));
        REQUIRE_FALSE(preflight.HasValue());
        CHECK(preflight.GetError()
            == Ant::Scene::WorldReplacementCommitStatus::DestinationBusy);
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(destination)
            == generation);
        batch.Abort();
    }

    SECTION("direct Commit")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE(replacement.HasValue());
        const std::uint64_t revision = destination.GetMutationRevision();
        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const std::uint64_t generation =
            WorldMutationBatchTestAccess::GetActiveGeneration(destination);

        const Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(
                std::move(replacement.GetValue()));
        CHECK(result.m_Status
            == Ant::Scene::WorldReplacementCommitStatus::DestinationBusy);
        CHECK_FALSE(result.m_bPublished);
        CHECK(destination.GetMutationRevision() == revision);
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(destination)
            == generation);
        batch.Abort();
    }
}

TEST_CASE(
    "Replacement permits and mutation batches cannot release each other's generation domain",
    "[Scene][Authoring][MutationBatch][Gate][PreparedReplacement]")
{
    using Ant::Scene::PreparedWorldReplacementTestAccess;
    using Ant::Scene::WorldMutationBatchTestAccess;

    SECTION("batch release cannot disarm a replacement permit")
    {
        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        auto replacement = destination.PrepareReplacement(std::move(staging));
        REQUIRE(replacement.HasValue());
        auto preflight = destination.PreflightPreparedReplacement(
            std::move(replacement.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        const std::uint64_t permitId =
            PreparedWorldReplacementTestAccess::
                GetActiveReplacementPermitId(destination);
        REQUIRE(permitId != 0);

        CHECK_FALSE(WorldMutationBatchTestAccess::TryReleaseGate(
            destination,
            permitId));
        CHECK(PreparedWorldReplacementTestAccess::
            GetActiveReplacementPermitId(destination) == permitId);
        CHECK(permit.IsArmed());
        auto begin = destination.BeginMutationBatch();
        REQUIRE_FALSE(begin.HasValue());
        CHECK(begin.GetError() == Ant::Scene::WorldMutationError::WorldBusy);
        CHECK(PreparedWorldReplacementTestAccess::
            GetActiveReplacementPermitId(destination) == permitId);
        permit.Abort();
        CHECK(PreparedWorldReplacementTestAccess::
            GetActiveReplacementPermitId(destination) == 0);
    }

    SECTION("replacement release cannot disarm a mutation batch")
    {
        Ant::Scene::World destination;
        auto begin = destination.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const std::uint64_t generation =
            WorldMutationBatchTestAccess::GetActiveGeneration(destination);
        REQUIRE(generation != 0);

        CHECK_FALSE(PreparedWorldReplacementTestAccess::
            TryReleaseReplacementPermitGate(destination, generation));
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(destination)
            == generation);
        CHECK(PreparedWorldReplacementTestAccess::
            GetActiveReplacementPermitId(destination) == 0);
        batch.Abort();
        CHECK(WorldMutationBatchTestAccess::GetActiveGeneration(destination)
            == 0);
    }
}

TEST_CASE(
    "World mutation batch stages Actor and Component candidates in an independent overlay",
    "[Scene][Authoring][MutationBatch][Overlay]")
{
    using Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogActors();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.RegisterType<SecondCatalogActor>(
        "SecondCatalogActor",
        &MakeSecondCatalogActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle committedHandle = world.SpawnActorByType(
        "CatalogTestActor",
        "Committed");
    REQUIRE(committedHandle.IsValid());
    const WorldFingerprint committedFingerprint = CaptureWorldFingerprint(world);
    const std::uint64_t committedRevision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));

    auto generatedActor = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Generated",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        .m_ActorAuthoredIndex = 0,
    });
    REQUIRE(generatedActor.HasValue());
    REQUIRE(generatedActor.GetValue().IsValid());

    const Ant::Scene::SceneObjectId explicitActorId = MakeSceneObjectId();
    auto explicitActor = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "SecondCatalogActor",
        .m_AuthoredName = "Explicit",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(explicitActorId),
    });
    REQUIRE(explicitActor.HasValue());
    CHECK(explicitActor.GetValue() == explicitActorId);

    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId();
    auto component = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = generatedActor.GetValue(),
            .m_ReflectedTypeName = "SceneComponent",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(componentId),
            .m_OwnerAuthoredIndex = 0,
            .m_GlobalAuthoredIndex = 0,
        });
    REQUIRE(component.HasValue());
    CHECK(component.GetValue() == componentId);

    const Ant::Scene::Actor* generated =
        batch.ResolveActor(generatedActor.GetValue());
    REQUIRE(generated != nullptr);
    CHECK(dynamic_cast<const CatalogTestActor*>(generated) != nullptr);
    CHECK(generated->GetName() == "Generated");
    CHECK(generated->GetSceneObjectId() == generatedActor.GetValue());
    CHECK(generated->GetWorld() == nullptr);
    CHECK_FALSE(generated->GetHandle().IsValid());
    CHECK(generated->GetComponentCount() == 0);

    const Ant::Scene::Actor* explicitCandidate =
        batch.ResolveActor(explicitActorId);
    REQUIRE(explicitCandidate != nullptr);
    CHECK(dynamic_cast<const SecondCatalogActor*>(explicitCandidate) != nullptr);
    const Ant::Scene::ActorComponent* componentCandidate =
        batch.ResolveComponent(componentId);
    REQUIRE(componentCandidate != nullptr);
    CHECK(dynamic_cast<const Ant::Scene::SceneComponent*>(componentCandidate)
        != nullptr);
    CHECK(componentCandidate->GetSceneObjectId() == componentId);
    CHECK(componentCandidate->GetOwner() == nullptr);
    CHECK_FALSE(componentCandidate->GetHandle().IsValid());

    CHECK(world.GetSceneObjectRegistry().ResolveActor(
        generatedActor.GetValue()).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(explicitActorId).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(world.GetSceneObjectRegistry().ResolveComponent(componentId).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(CaptureWorldFingerprint(world) == committedFingerprint);
    CHECK(world.GetMutationRevision() == committedRevision);

    const std::span<const Ant::Scene::SceneObjectId> actorOrder =
        WorldMutationBatchTestAccess::GetProjectedActorOrder(batch);
    REQUIRE(actorOrder.size() == 3);
    CHECK(actorOrder[0] == generatedActor.GetValue());
    CHECK(actorOrder[1]
        == static_cast<const Ant::Scene::World&>(world)
               .ResolveActor(committedHandle)->GetSceneObjectId());
    CHECK(actorOrder[2] == explicitActorId);
    const std::span<const Ant::Scene::SceneObjectId> ownerOrder =
        WorldMutationBatchTestAccess::GetProjectedOwnerComponentOrder(
            batch,
            generatedActor.GetValue());
    REQUIRE(ownerOrder.size() == 1);
    CHECK(ownerOrder.front() == componentId);
    const std::span<const Ant::Scene::SceneObjectId> globalOrder =
        WorldMutationBatchTestAccess::GetProjectedComponentOrder(batch);
    REQUIRE(globalOrder.size() == 1);
    CHECK(globalOrder.front() == componentId);

    Ant::Scene::Actor* mutableActor =
        WorldMutationBatchTestAccess::ResolveMutableActor(
            batch,
            generatedActor.GetValue());
    auto* mutableComponent = dynamic_cast<Ant::Scene::SceneComponent*>(
        WorldMutationBatchTestAccess::ResolveMutableComponent(
            batch,
            componentId));
    REQUIRE(mutableActor != nullptr);
    REQUIRE(mutableComponent != nullptr);
    const std::string sealedLabel = mutableActor->GetDebugLabel();
    const Ant::Math::Transform sealedTransform =
        mutableComponent->GetRelativeTransform();
    CHECK_THROWS_AS(
        mutableActor->AddComponent<Ant::Scene::SceneComponent>(),
        std::logic_error);
    CHECK_THROWS_AS(mutableActor->SetRootComponent(nullptr), std::logic_error);
    mutableActor->SetDebugLabel("Seal bypass");
    mutableComponent->SetActive(false);
    mutableComponent->SetRelativeLocation(
        Ant::Math::Vector3(9.0f, 8.0f, 7.0f));
    mutableComponent->DetachFromParent();
    CHECK(mutableActor->GetDebugLabel() == sealedLabel);
    CHECK(mutableComponent->IsActive());
    CHECK(mutableComponent->GetRelativeTransform().IsNearlyEqual(
        sealedTransform));
    CHECK(batch.ResolveActor(generatedActor.GetValue()) == generated);
    CHECK(batch.ResolveComponent(componentId) == componentCandidate);

    batch.Abort();
    CHECK(CaptureWorldFingerprint(world) == committedFingerprint);
    CHECK(world.GetMutationRevision() == committedRevision);
}

TEST_CASE(
    "World mutation batch ID and factory failures preserve the prior overlay and live allocators",
    "[Scene][Authoring][MutationBatch][Overlay]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(
        catalog,
        "CatalogTestActor",
        &MakeCountingCatalogTestActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId liveId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Live",
        liveId).IsValid());
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    const std::size_t actorOrderSize =
        Ant::Scene::WorldMutationBatchTestAccess::GetProjectedActorOrder(batch)
            .size();
    const std::size_t claimCount =
        Ant::Scene::WorldMutationBatchTestAccess::GetClaimCount(batch);

    g_CatalogFactoryInvocationCount = 0;
    auto invalidIndex = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Invalid index",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            MakeSceneObjectId()),
        .m_ActorAuthoredIndex = actorOrderSize + 1,
    });
    REQUIRE_FALSE(invalidIndex.HasValue());
    CHECK(invalidIndex.GetError()
        == Ant::Scene::WorldMutationError::InvalidAuthoredOrder);
    CHECK(g_CatalogFactoryInvocationCount == 0);

    auto zero = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Zero",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit({}),
    });
    REQUIRE_FALSE(zero.HasValue());
    CHECK(zero.GetError() == Ant::Scene::WorldMutationError::InvalidArgument);
    CHECK(g_CatalogFactoryInvocationCount == 0);

    auto collision = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Collision",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(liveId),
    });
    REQUIRE_FALSE(collision.HasValue());
    CHECK(collision.GetError()
        == Ant::Scene::WorldMutationError::IdentityConflict);
    CHECK(g_CatalogFactoryInvocationCount == 0);

    auto unknown = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "MissingActor",
        .m_AuthoredName = "Unknown",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            MakeSceneObjectId()),
    });
    REQUIRE_FALSE(unknown.HasValue());
    CHECK(unknown.GetError()
        == Ant::Scene::WorldMutationError::UnknownActorType);
    CHECK(g_CatalogFactoryInvocationCount == 0);

    const Ant::Scene::SceneObjectId acceptedId = MakeSceneObjectId();
    auto accepted = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Accepted",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(acceptedId),
    });
    REQUIRE(accepted.HasValue());
    CHECK(g_CatalogFactoryInvocationCount == 1);

    auto duplicate = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Duplicate",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(acceptedId),
    });
    REQUIRE_FALSE(duplicate.HasValue());
    CHECK(duplicate.GetError()
        == Ant::Scene::WorldMutationError::IdentityConflict);
    CHECK(g_CatalogFactoryInvocationCount == 1);

    auto missingReservation = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "CatalogTestActor",
            .m_AuthoredName = "Missing reservation",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::ConsumeReservation(
                    MakeSceneObjectId()),
        });
    REQUIRE_FALSE(missingReservation.HasValue());
    CHECK(missingReservation.GetError()
        == Ant::Scene::WorldMutationError::ReservationMissing);
    CHECK(g_CatalogFactoryInvocationCount == 1);

    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetClaimCount(batch)
        == claimCount + 1);
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetProjectedActorOrder(
        batch).size() == actorOrderSize + 1);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);

    batch.Abort();

    Ant::Scene::World twin;
    twin.SetTypeRegistry(&registry);
    REQUIRE(twin.SetActorTypeCatalog(&catalog));
    REQUIRE(twin.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Live",
        liveId).IsValid());
    const Ant::Scene::ActorHandle nextAfterFailures =
        world.SpawnActorByType("CatalogTestActor", "Next");
    const Ant::Scene::ActorHandle twinNext =
        twin.SpawnActorByType("CatalogTestActor", "Next");
    CHECK(nextAfterFailures == twinNext);
}

TEST_CASE(
    "World mutation batch consumes matching committed reservations without publishing them early",
    "[Scene][Authoring][MutationBatch][Overlay]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId restoredId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle original = world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Original",
        restoredId);
    REQUIRE(original.IsValid());
    REQUIRE(world.ReserveSceneObjectId(restoredId));
    REQUIRE(world.DestroyActor(original));
    world.ProcessPendingDestroy();
    REQUIRE(world.IsSceneObjectIdReserved(restoredId));
    const WorldFingerprint before = CaptureWorldFingerprint(world);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    auto restored = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Restored",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::ConsumeReservation(restoredId),
    });
    REQUIRE(restored.HasValue());
    CHECK(restored.GetValue() == restoredId);
    CHECK(batch.ResolveActor(restoredId) != nullptr);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(restoredId).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(world.IsSceneObjectIdReserved(restoredId));
    CHECK(CaptureWorldFingerprint(world) == before);
    batch.Abort();
    CHECK(world.IsSceneObjectIdReserved(restoredId));
    CHECK(CaptureWorldFingerprint(world) == before);
}

TEST_CASE(
    "World mutation batch keeps its gate armed through factory and candidate destruction reentry",
    "[Scene][Authoring][MutationBatch][Gate][Overlay]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeReflectedActorType<CatalogTestActor>(
            "MutationBatchFactoryReentryActor")).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeReflectedActorType<MutationBatchDiscardReentryActor>(
            "MutationBatchDiscardReentryActor")).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<CatalogTestActor>(
        "MutationBatchFactoryReentryActor",
        &MakeMutationBatchReentryActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<MutationBatchDiscardReentryActor>(
        "MutationBatchDiscardReentryActor",
        &MakeMutationBatchDiscardReentryActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    MutationBatchFactoryReentryState factoryState{ .m_World = &world };
    MutationBatchDiscardReentryState discardState{ .m_World = &world };
    g_MutationBatchFactoryReentry = &factoryState;
    g_MutationBatchDiscardReentry = &discardState;

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    auto factoryCandidate = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "MutationBatchFactoryReentryActor",
            .m_AuthoredName = "Factory",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(factoryCandidate.HasValue());
    CHECK(factoryState.m_FactoryCalls == 1);
    CHECK(factoryState.m_BeginError
        == Ant::Scene::WorldMutationError::WorldBusy);
    CHECK_FALSE(factoryState.m_bSpawnAccepted);

    auto discardCandidate = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "MutationBatchDiscardReentryActor",
            .m_AuthoredName = "Discard",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(discardCandidate.HasValue());
    const std::uint64_t generation =
        Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(world);
    batch.Abort();
    CHECK(discardState.m_DestructionCount == 1);
    CHECK(discardState.m_ActiveGenerationSeen == generation);
    CHECK(discardState.m_BeginError
        == Ant::Scene::WorldMutationError::WorldBusy);
    CHECK_FALSE(discardState.m_bSpawnAccepted);
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(world)
        == 0);

    g_MutationBatchFactoryReentry = nullptr;
    g_MutationBatchDiscardReentry = nullptr;
}

TEST_CASE(
    "World mutation batch projects delete root reparent and sibling order without touching live topology",
    "[Scene][Authoring][MutationBatch][Graph]")
{
    Ant::Scene::World world;
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActorWithId<CatalogTestActor>("Graph", actorId);
    REQUIRE(actorHandle.IsValid());
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);

    const Ant::Scene::SceneObjectId rootId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId firstId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId secondId = MakeSceneObjectId();
    auto* const root = dynamic_cast<Ant::Scene::SceneComponent*>(
        actor->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(),
            rootId));
    auto* const first = dynamic_cast<Ant::Scene::SceneComponent*>(
        actor->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(),
            firstId));
    auto* const second = dynamic_cast<Ant::Scene::SceneComponent*>(
        actor->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(),
            secondId));
    REQUIRE(root != nullptr);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    actor->SetRootComponent(root);
    first->AttachTo(*root);
    second->AttachTo(*root);
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));

    REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = secondId,
        .m_NewParentId = rootId,
        .m_NewSiblingIndex = 0,
    }).HasValue());
    auto children = batch.GetProjectedChildren(rootId);
    REQUIRE(children.size() == 2);
    CHECK(children[0] == secondId);
    CHECK(children[1] == firstId);

    REQUIRE(batch.StageDelete(rootId).HasValue());
    CHECK_FALSE(batch.GetProjectedRoot(actorId).IsValid());
    CHECK(batch.GetProjectedParent(firstId) == rootId);
    CHECK(batch.GetProjectedParent(secondId) == rootId);
    CHECK(batch.GetProjectedChildren(rootId).empty());
    CHECK(batch.ResolveComponent(rootId) == nullptr);
    CHECK(world.GetSceneObjectRegistry().ResolveComponent(rootId).IsResolved());

    REQUIRE(batch.SetRoot(actorId, firstId).HasValue());
    REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = firstId,
    }).HasValue());
    REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = secondId,
        .m_NewParentId = firstId,
    }).HasValue());
    CHECK(batch.GetProjectedRoot(actorId) == firstId);
    CHECK(batch.GetProjectedParent(secondId) == firstId);
    children = batch.GetProjectedChildren(firstId);
    REQUIRE(children.size() == 1);
    CHECK(children.front() == secondId);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);

    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(prepared.GetValue().IsPrepared());
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);
}

TEST_CASE(
    "World mutation batch keeps a surviving child dangling until an explicit reparent repairs component deletion",
    "[Scene][Authoring][MutationBatch][Graph][DanglingDelete]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActor<CatalogTestActor>("Dangling delete");
    REQUIRE(actorHandle.IsValid());
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);

    auto& root = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& deletedParent = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& survivingChild = actor->AddComponent<Ant::Scene::SceneComponent>();
    actor->SetRootComponent(&root);
    deletedParent.AttachTo(root);
    survivingChild.AttachTo(deletedParent);
    const Ant::Scene::SceneObjectId deletedParentId =
        deletedParent.GetSceneObjectId();
    const Ant::Scene::SceneObjectId survivingChildId =
        survivingChild.GetSceneObjectId();
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(deletedParentId).HasValue());
    CHECK(batch.ResolveComponent(deletedParentId) == nullptr);
    CHECK(batch.ResolveComponent(survivingChildId) != nullptr);
    CHECK(batch.GetProjectedParent(survivingChildId) == deletedParentId);
    CHECK(batch.GetProjectedChildren(deletedParentId).empty());

    auto rejected = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(rejected.HasValue());
    CHECK(rejected.GetError()
        == Ant::Scene::WorldMutationError::InvalidHierarchy);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(world)
        == 0);

    auto repairBegin = world.BeginMutationBatch();
    REQUIRE(repairBegin.HasValue());
    Ant::Scene::WorldMutationBatch repair(std::move(repairBegin.GetValue()));
    REQUIRE(repair.StageDelete(deletedParentId).HasValue());
    REQUIRE(repair.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = survivingChildId,
        .m_NewParentId = root.GetSceneObjectId(),
    }).HasValue());
    auto prepared = std::move(repair).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);
}

TEST_CASE(
    "World mutation batch reservation intent is order independent and only valid for the final delete closure",
    "[Scene][Authoring][MutationBatch][Graph]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorByTypeWithId(
        "CatalogTestActor",
        "Original",
        actorId).IsValid());
    const WorldFingerprint before = CaptureWorldFingerprint(world);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.Reserve(actorId).HasValue());
    REQUIRE(batch.StageDelete(actorId).HasValue());
    auto restored = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Restored",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::ConsumeReservation(actorId),
    });
    REQUIRE(restored.HasValue());
    CHECK(batch.ResolveActor(actorId) != nullptr);
    CHECK_FALSE(world.IsSceneObjectIdReserved(actorId));
    CHECK(CaptureWorldFingerprint(world) == before);
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(CaptureWorldFingerprint(world) == before);

    Ant::Scene::World survivingWorld;
    const Ant::Scene::SceneObjectId survivorId = MakeSceneObjectId();
    REQUIRE(survivingWorld.SpawnActorWithId<CatalogTestActor>(
        "Survivor",
        survivorId).IsValid());
    auto survivingBegin = survivingWorld.BeginMutationBatch();
    REQUIRE(survivingBegin.HasValue());
    Ant::Scene::WorldMutationBatch surviving(
        std::move(survivingBegin.GetValue()));
    REQUIRE(surviving.Reserve(survivorId).HasValue());
    auto invalidPrepare = std::move(surviving).PrepareCommit();
    REQUIRE_FALSE(invalidPrepare.HasValue());
    CHECK_FALSE(survivingWorld.IsSceneObjectIdReserved(survivorId));
    CHECK(survivingWorld.GetSceneObjectRegistry().ResolveActor(survivorId)
        .IsResolved());
}

TEST_CASE(
    "World mutation batch requires an explicit surviving root and validates hierarchy requests strongly",
    "[Scene][Authoring][MutationBatch][Graph]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActor<CatalogTestActor>("Root validation");
    const Ant::Scene::ActorHandle foreignHandle =
        world.SpawnActor<CatalogTestActor>("Foreign");
    REQUIRE(actorHandle.IsValid());
    REQUIRE(foreignHandle.IsValid());
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    Ant::Scene::Actor* const foreign = world.ResolveActor(foreignHandle);
    REQUIRE(actor != nullptr);
    REQUIRE(foreign != nullptr);
    const Ant::Scene::SceneObjectId actorId = actor->GetSceneObjectId();
    const Ant::Scene::SceneObjectId rootId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId childId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId foreignId = MakeSceneObjectId();
    auto* const root = dynamic_cast<Ant::Scene::SceneComponent*>(
        actor->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(), rootId));
    auto* const child = dynamic_cast<Ant::Scene::SceneComponent*>(
        actor->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(), childId));
    auto* const foreignRoot = dynamic_cast<Ant::Scene::SceneComponent*>(
        foreign->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(), foreignId));
    REQUIRE(root != nullptr);
    REQUIRE(child != nullptr);
    REQUIRE(foreignRoot != nullptr);
    actor->SetRootComponent(root);
    foreign->SetRootComponent(foreignRoot);
    child->AttachTo(*root);
    const WorldFingerprint before = CaptureWorldFingerprint(world);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE_FALSE(batch.SetRoot(actorId, foreignId).HasValue());
    REQUIRE_FALSE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = childId,
        .m_NewParentId = foreignId,
    }).HasValue());
    REQUIRE_FALSE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = rootId,
        .m_NewParentId = rootId,
    }).HasValue());
    CHECK(batch.GetProjectedRoot(actorId) == rootId);
    CHECK(batch.GetProjectedParent(childId) == rootId);
    REQUIRE(batch.StageDelete(rootId).HasValue());
    CHECK_FALSE(batch.GetProjectedRoot(actorId).IsValid());
    auto missingRoot = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(missingRoot.HasValue());
    CHECK(CaptureWorldFingerprint(world) == before);
}

TEST_CASE(
    "World mutation batch accepts a designated root plus ordered unattached scene-component subtrees",
    "[Scene][Authoring][MutationBatch][Graph][Forest]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActor<CatalogTestActor>("Forest");
    const Ant::Scene::ActorHandle deletedHandle =
        world.SpawnActor<CatalogTestActor>("Deleted change");
    REQUIRE(actorHandle.IsValid());
    REQUIRE(deletedHandle.IsValid());
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    const Ant::Scene::Actor* const deleted = world.ResolveActor(deletedHandle);
    REQUIRE(actor != nullptr);
    REQUIRE(deleted != nullptr);
    auto& root = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& unattachedLeaf = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& unattachedParent = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& unattachedChild = actor->AddComponent<Ant::Scene::SceneComponent>();
    unattachedChild.AttachTo(unattachedParent);
    const Ant::Scene::SceneObjectId actorId = actor->GetSceneObjectId();
    const Ant::Scene::SceneObjectId deletedId = deleted->GetSceneObjectId();
    const std::array<Ant::Scene::SceneObjectId, 4> expectedOrder{
        root.GetSceneObjectId(),
        unattachedLeaf.GetSceneObjectId(),
        unattachedParent.GetSceneObjectId(),
        unattachedChild.GetSceneObjectId(),
    };
    const WorldFingerprint before = CaptureWorldFingerprint(world);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(deletedId).HasValue());
    CHECK(batch.GetProjectedRoot(actorId) == expectedOrder[0]);
    CHECK_FALSE(batch.GetProjectedParent(expectedOrder[1]).IsValid());
    CHECK_FALSE(batch.GetProjectedParent(expectedOrder[2]).IsValid());
    CHECK(batch.GetProjectedParent(expectedOrder[3]) == expectedOrder[2]);
    const auto children = batch.GetProjectedChildren(expectedOrder[2]);
    REQUIRE(children.size() == 1);
    CHECK(children.front() == expectedOrder[3]);
    const auto ownerOrder =
        Ant::Scene::WorldMutationBatchTestAccess::
            GetProjectedOwnerComponentOrder(batch, actorId);
    REQUIRE(ownerOrder.size() == expectedOrder.size());
    CHECK(std::equal(
        ownerOrder.begin(),
        ownerOrder.end(),
        expectedOrder.begin(),
        expectedOrder.end()));

    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(CaptureWorldFingerprint(world) == before);
}

TEST_CASE(
    "World mutation batch consumes semantic round trips as NoChanges",
    "[Scene][Authoring][MutationBatch][NoChanges]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    const auto requireNoChanges = [](
                                      Ant::Scene::World& world,
                                      Ant::Scene::WorldMutationBatch&& batch,
                                      const WorldFingerprint& before,
                                      std::uint64_t revision)
    {
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::NoChanges);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revision);
        CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(
            world) == 0);
    };

    SECTION("provisional Actor create then delete")
    {
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();
        const Ant::Scene::SceneObjectId candidateId = MakeSceneObjectId();

        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "CatalogTestActor",
            .m_AuthoredName = "Round trip",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(candidateId),
        }).HasValue());
        REQUIRE(batch.StageDelete(candidateId).HasValue());
        CHECK(batch.ResolveActor(candidateId) == nullptr);
        requireNoChanges(world, std::move(batch), before, revision);
    }

    SECTION("provisional Component create then delete")
    {
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId();
        REQUIRE(world.SpawnActorByTypeWithId(
            "CatalogTestActor", "Owner", actorId).IsValid());
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();
        const Ant::Scene::SceneObjectId candidateId = MakeSceneObjectId();

        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = actorId,
            .m_ReflectedTypeName = "SceneComponent",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(candidateId),
        }).HasValue());
        REQUIRE(batch.StageDelete(candidateId).HasValue());
        CHECK(batch.ResolveComponent(candidateId) == nullptr);
        requireNoChanges(world, std::move(batch), before, revision);
    }

    SECTION("root selection round trip")
    {
        Ant::Scene::World world;
        const Ant::Scene::ActorHandle handle =
            world.SpawnActor<CatalogTestActor>("Root round trip");
        Ant::Scene::Actor* const actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        auto& first = actor->AddComponent<Ant::Scene::SceneComponent>();
        auto& second = actor->AddComponent<Ant::Scene::SceneComponent>();
        actor->SetRootComponent(&first);
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();

        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.SetRoot(
            actor->GetSceneObjectId(), second.GetSceneObjectId()).HasValue());
        REQUIRE(batch.SetRoot(
            actor->GetSceneObjectId(), first.GetSceneObjectId()).HasValue());
        requireNoChanges(world, std::move(batch), before, revision);
    }

    SECTION("parent and sibling order round trip")
    {
        Ant::Scene::World world;
        const Ant::Scene::ActorHandle handle =
            world.SpawnActor<CatalogTestActor>("Hierarchy round trip");
        Ant::Scene::Actor* const actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        auto& root = actor->AddComponent<Ant::Scene::SceneComponent>();
        auto& first = actor->AddComponent<Ant::Scene::SceneComponent>();
        auto& second = actor->AddComponent<Ant::Scene::SceneComponent>();
        actor->SetRootComponent(&root);
        first.AttachTo(root);
        second.AttachTo(root);
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();

        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
            .m_ChildId = second.GetSceneObjectId(),
            .m_NewParentId = first.GetSceneObjectId(),
        }).HasValue());
        REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
            .m_ChildId = second.GetSceneObjectId(),
            .m_NewParentId = root.GetSceneObjectId(),
            .m_NewSiblingIndex = 0,
        }).HasValue());
        REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
            .m_ChildId = second.GetSceneObjectId(),
            .m_NewParentId = root.GetSceneObjectId(),
        }).HasValue());
        requireNoChanges(world, std::move(batch), before, revision);
    }
}

TEST_CASE(
    "World mutation batch captures required references from the final projected view",
    "[Scene][Authoring][MutationBatch][References]")
{
    Ant::Scene::World world;
    const Ant::Scene::SceneObjectId ownerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId targetId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Owner",
        ownerId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Target",
        targetId).IsValid());
    const WorldFingerprint before = CaptureWorldFingerprint(world);

    MutationReferenceCell cell{
        .m_OwnerId = ownerId,
        .m_TargetId = targetId,
    };
    FakeWorldMutationReferenceSource source;
    source.m_World = &world;
    source.m_ProbeRemovedId = targetId;
    source.m_ExpectedActorCount = 1;
    source.m_Facts.push_back(MakeMutationReferenceFact(
        cell,
        Ant::Scene::WorldMutationReferencePolicy::Required));

    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(targetId).HasValue());
    auto rejected = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(rejected.HasValue());
    CHECK(rejected.GetError()
        == Ant::Scene::WorldMutationError::RequiredExternalReference);
    CHECK(source.m_CaptureCount == 1);
    CHECK(source.m_bSawProjectedActorOrder);
    CHECK(source.m_bSawRemovedOnlyAtBegin);
    CHECK(source.m_ReentryError == Ant::Scene::WorldMutationError::WorldBusy);
    CHECK(CaptureWorldFingerprint(world) == before);

    source.m_CaptureCount = 0;
    source.m_ExpectedActorCount = 0;
    auto closureBegin = world.BeginMutationBatch(&source);
    REQUIRE(closureBegin.HasValue());
    Ant::Scene::WorldMutationBatch closure(
        std::move(closureBegin.GetValue()));
    REQUIRE(closure.StageDelete(targetId).HasValue());
    REQUIRE(closure.StageDelete(ownerId).HasValue());
    auto accepted = std::move(closure).PrepareCommit();
    REQUIRE(accepted.HasValue());
    CHECK(source.m_CaptureCount == 1);
    CHECK(CaptureWorldFingerprint(world) == before);
}

TEST_CASE(
    "World mutation batch validates provisional references and leaves optional patches unapplied on discard",
    "[Scene][Authoring][MutationBatch][References]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    FakeWorldMutationReferenceSource source;
    source.m_World = &world;
    source.m_ExpectedActorCount = 2;
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    auto owner = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Provisional owner",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    auto target = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Provisional target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(owner.HasValue());
    REQUIRE(target.HasValue());
    source.m_ProbeProjectedId = target.GetValue();
    MutationReferenceCell provisionalCell{
        .m_OwnerId = owner.GetValue(),
        .m_TargetId = target.GetValue(),
    };
    source.m_Facts.push_back(MakeMutationReferenceFact(
        provisionalCell,
        Ant::Scene::WorldMutationReferencePolicy::Required));
    CHECK(world.GetSceneObjectRegistry().ResolveActor(target.GetValue()).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(source.m_bSawProjectedProbe);
    CHECK(provisionalCell.m_ValidateCount == 1);
    std::optional<Ant::Scene::PreparedWorldMutation> provisionalDiscard(
        std::move(prepared.GetValue()));
    provisionalDiscard.reset();

    const Ant::Scene::SceneObjectId liveOwnerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId liveTargetId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Live owner",
        liveOwnerId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Live target",
        liveTargetId).IsValid());
    MutationReferenceCell optionalCell{
        .m_OwnerId = liveOwnerId,
        .m_TargetId = liveTargetId,
    };
    FakeWorldMutationReferenceSource optionalSource;
    optionalSource.m_Facts.push_back(MakeMutationReferenceFact(
        optionalCell,
        Ant::Scene::WorldMutationReferencePolicy::Optional,
        true));
    optionalSource.m_ExpectedActorCount = 1;
    auto optionalBegin = world.BeginMutationBatch(&optionalSource);
    REQUIRE(optionalBegin.HasValue());
    Ant::Scene::WorldMutationBatch optionalBatch(
        std::move(optionalBegin.GetValue()));
    REQUIRE(optionalBatch.StageDelete(liveTargetId).HasValue());
    auto optionalPrepared = std::move(optionalBatch).PrepareCommit();
    REQUIRE(optionalPrepared.HasValue());
    CHECK(optionalCell.m_ValidateCount == 1);
    CHECK(optionalCell.m_ApplyNullCount == 0);
    CHECK(optionalCell.m_RestoreCount == 0);
    std::optional<Ant::Scene::PreparedWorldMutation> optionalDiscard(
        std::move(optionalPrepared.GetValue()));
    optionalDiscard.reset();
    CHECK(optionalCell.m_ApplyNullCount == 0);
    CHECK(optionalCell.m_RestoreCount == 0);
    CHECK(optionalCell.m_TargetId == liveTargetId);
}

TEST_CASE(
    "World mutation batch rejects malformed null duplicate stale and throwing reference captures",
    "[Scene][Authoring][MutationBatch][References]")
{
    Ant::Scene::World world;
    const Ant::Scene::SceneObjectId ownerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId targetId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId changeId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Owner",
        ownerId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Target",
        targetId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Unrelated change",
        changeId).IsValid());

    SECTION("required null")
    {
        MutationReferenceCell cell{ .m_OwnerId = ownerId };
        FakeWorldMutationReferenceSource source;
        source.m_Facts.push_back(MakeMutationReferenceFact(
            cell,
            Ant::Scene::WorldMutationReferencePolicy::Required));
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(changeId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::RequiredExternalReference);
    }

    SECTION("optional deleted target without patch")
    {
        MutationReferenceCell cell{
            .m_OwnerId = ownerId,
            .m_TargetId = targetId,
        };
        FakeWorldMutationReferenceSource source;
        source.m_Facts.push_back(MakeMutationReferenceFact(
            cell,
            Ant::Scene::WorldMutationReferencePolicy::Optional));
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(targetId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::OptionalReferencePatchMissing);
    }

    SECTION("duplicate property fact")
    {
        MutationReferenceCell cell{
            .m_OwnerId = ownerId,
            .m_TargetId = targetId,
        };
        FakeWorldMutationReferenceSource source;
        const auto fact = MakeMutationReferenceFact(
            cell,
            Ant::Scene::WorldMutationReferencePolicy::Required);
        source.m_Facts = { fact, fact };
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(targetId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    }

    SECTION("stale captured value")
    {
        MutationReferenceCell cell{
            .m_OwnerId = ownerId,
            .m_TargetId = targetId,
            .m_bExpectedMatches = false,
        };
        FakeWorldMutationReferenceSource source;
        source.m_Facts.push_back(MakeMutationReferenceFact(
            cell,
            Ant::Scene::WorldMutationReferencePolicy::Required));
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(changeId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::ReferenceStateDiverged);
    }

    SECTION("provider exception")
    {
        FakeWorldMutationReferenceSource source;
        source.m_bThrow = true;
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageDelete(targetId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    }
}

TEST_CASE(
    "Prepared world mutation reports prebuilt commit-entry reference divergence",
    "[Scene][Authoring][MutationBatch][References][Commit]")
{
    Ant::Scene::World world;
    const Ant::Scene::SceneObjectId ownerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId targetId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId deletedId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId("Owner", ownerId).IsValid());
    REQUIRE(world.SpawnActorWithId("Target", targetId).IsValid());
    REQUIRE(world.SpawnActorWithId("Deleted", deletedId).IsValid());
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    MutationReferenceCell cell{
        .m_OwnerId = ownerId,
        .m_TargetId = targetId,
    };
    FakeWorldMutationReferenceSource source;
    source.m_ExpectedActorCount = 2;
    source.m_Facts.push_back(MakeMutationReferenceFact(
        cell,
        Ant::Scene::WorldMutationReferencePolicy::Required));
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(deletedId).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    REQUIRE(cell.m_ValidateCount == 1);
    cell.m_bExpectedMatches = false;

    const auto result = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));

    CHECK(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::StateDiverged);
    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision == 0);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(cell.m_ValidateCount == 2);
    REQUIRE(result.m_PublicationDiagnostics.GetDroppedCount() == 0);
    REQUIRE(result.m_PublicationDiagnostics.GetRecords().size() == 1);
    const auto* diagnostic = std::get_if<
        Ant::Scene::WorldMutationReferenceDiagnostic>(
            &result.m_PublicationDiagnostics.GetRecords().front());
    REQUIRE(diagnostic != nullptr);
    CHECK(diagnostic->m_Owner.m_Id == ownerId);
    CHECK(diagnostic->m_Owner.m_Kind
        == Ant::Scene::SceneObjectKind::Actor);
    CHECK(diagnostic->m_DeclaringTypeName == "ReferenceOwner");
    CHECK(diagnostic->m_PropertyPath == "Target");
    CHECK(diagnostic->m_ExpectedTargetId == targetId);
    CHECK(diagnostic->m_DetectionPhase
        == Ant::Scene::WorldMutationReferenceDetectionPhase::CommitEntry);
}

TEST_CASE(
    "Prepared world mutation compensates post-retirement reference divergence",
    "[Scene][Authoring][MutationBatch][References][Commit][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId ownerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId targetId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId retiredId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId("Owner", ownerId).IsValid());
    REQUIRE(world.SpawnActorWithId("Target", targetId).IsValid());
    MutationReferenceCell cell{
        .m_OwnerId = ownerId,
        .m_TargetId = targetId,
    };
    MutationLifecycleState lifecycle{
        .m_World = &world,
        .m_ReferenceToInvalidateOnEnd = &cell,
    };
    g_MutationLifecycleState = &lifecycle;
    REQUIRE(world.SpawnActorByTypeWithId(
        "TransactionalMutationActor",
        "Retired",
        retiredId).IsValid());
    world.BeginPlay();
    REQUIRE(lifecycle.m_Counter == 1);
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    FakeWorldMutationReferenceSource source;
    source.m_ExpectedActorCount = 2;
    source.m_Facts.push_back(MakeMutationReferenceFact(
        cell,
        Ant::Scene::WorldMutationReferencePolicy::Required));
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(retiredId).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    REQUIRE(cell.m_ValidateCount == 1);

    const auto result = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));

    CHECK(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::
            PublicationFailedRolledBack);
    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision == 0);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(cell.m_ValidateCount == 3);
    CHECK(cell.m_bExpectedMatches);
    CHECK(lifecycle.m_Counter == 1);
    CHECK(lifecycle.m_CompensateCount == 1);
    CHECK(lifecycle.m_ValidateCount == 1);
    CHECK(lifecycle.m_CompensatorDestructionCount == 1);
    REQUIRE(result.m_PublicationDiagnostics.GetDroppedCount() == 0);
    REQUIRE(result.m_PublicationDiagnostics.GetRecords().size() >= 3);
    const auto* diagnostic = std::get_if<
        Ant::Scene::WorldMutationReferenceDiagnostic>(
            &result.m_PublicationDiagnostics.GetRecords().front());
    REQUIRE(diagnostic != nullptr);
    CHECK(diagnostic->m_Owner.m_Id == ownerId);
    CHECK(diagnostic->m_DetectionPhase
        == Ant::Scene::WorldMutationReferenceDetectionPhase::
            PostRetirement);
}

TEST_CASE(
    "Prepared world mutation publishes mixed create delete restore order and topology with deterministic handles",
    "[Scene][Authoring][MutationBatch][Prepare][Commit]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId retainedActorId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId deletedActorId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle retainedHandle =
        world.SpawnActorByTypeWithId(
            "CatalogTestActor",
            "Retained",
            retainedActorId);
    const Ant::Scene::ActorHandle deletedHandle =
        world.SpawnActorByTypeWithId(
            "CatalogTestActor",
            "Deleted",
            deletedActorId);
    REQUIRE(retainedHandle.IsValid());
    REQUIRE(deletedHandle.IsValid());
    Ant::Scene::Actor* const retained = world.ResolveActor(retainedHandle);
    REQUIRE(retained != nullptr);
    const Ant::Scene::SceneObjectId rootId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId restoredComponentId = MakeSceneObjectId();
    auto* const root = dynamic_cast<Ant::Scene::SceneComponent*>(
        retained->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(),
            rootId));
    auto* const removed = dynamic_cast<Ant::Scene::SceneComponent*>(
        retained->AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::SceneComponent>(),
            restoredComponentId));
    REQUIRE(root != nullptr);
    REQUIRE(removed != nullptr);
    retained->SetRootComponent(root);
    removed->AttachTo(*root);
    const Ant::Scene::ComponentHandle removedHandle = removed->GetHandle();
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.Reserve(restoredComponentId).HasValue());
    REQUIRE(batch.StageDelete(restoredComponentId).HasValue());
    auto restored = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = retainedActorId,
            .m_ReflectedTypeName = "SceneComponent",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::ConsumeReservation(
                    restoredComponentId),
        });
    REQUIRE(restored.HasValue());
    REQUIRE(batch.Reparent(Ant::Scene::WorldMutationReparent{
        .m_ChildId = restoredComponentId,
        .m_NewParentId = rootId,
    }).HasValue());
    REQUIRE(batch.StageDelete(deletedActorId).HasValue());

    const Ant::Scene::SceneObjectId createdActorId = MakeSceneObjectId();
    auto createdActor = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Created",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(createdActorId),
    });
    REQUIRE(createdActor.HasValue());
    const Ant::Scene::SceneObjectId createdRootId = MakeSceneObjectId();
    auto createdRoot = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = createdActorId,
            .m_ReflectedTypeName = "SceneComponent",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(createdRootId),
        });
    REQUIRE(createdRoot.HasValue());
    REQUIRE(batch.SetRoot(createdActorId, createdRootId).HasValue());

    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);
    const Ant::Scene::WorldMutationCommitResult result =
        world.CommitPreparedMutation(std::move(prepared.GetValue()));
    REQUIRE(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    REQUIRE(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision == revision + 1);
    const auto bindings = result.m_Bindings.GetBindings();
    REQUIRE(bindings.size() == 3);
    CHECK(bindings[0].m_Id == restoredComponentId);
    CHECK(bindings[1].m_Id == createdActorId);
    CHECK(bindings[2].m_Id == createdRootId);

    const auto createdActorResolved =
        world.GetSceneObjectRegistry().ResolveActor(createdActorId);
    const auto restoredResolved =
        world.GetSceneObjectRegistry().ResolveComponent(restoredComponentId);
    const auto createdRootResolved =
        world.GetSceneObjectRegistry().ResolveComponent(createdRootId);
    REQUIRE(createdActorResolved.IsResolved());
    REQUIRE(restoredResolved.IsResolved());
    REQUIRE(createdRootResolved.IsResolved());
    CHECK(world.GetSceneObjectRegistry().ResolveActor(deletedActorId).m_Status
        == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(createdActorResolved.m_Actor->GetHandle().m_Index
        == deletedHandle.m_Index);
    CHECK(createdActorResolved.m_Actor->GetHandle().m_Generation
        != deletedHandle.m_Generation);
    CHECK(restoredResolved.m_Component->GetHandle().m_Index
        == removedHandle.m_Index);
    CHECK(restoredResolved.m_Component->GetHandle().m_Generation
        != removedHandle.m_Generation);
    CHECK(restoredResolved.m_Component->GetOwner() == retained);
    const auto* const restoredScene =
        dynamic_cast<const Ant::Scene::SceneComponent*>(
            restoredResolved.m_Component);
    REQUIRE(restoredScene != nullptr);
    CHECK(restoredScene->GetAttachParent() == root);
    CHECK(createdActorResolved.m_Actor->GetRootComponent()
        == createdRootResolved.m_Component);
    CHECK_FALSE(world.IsSceneObjectIdReserved(restoredComponentId));
}

TEST_CASE(
    "Prepared world mutation tokens are one shot world bound and release gates on discard",
    "[Scene][Authoring][MutationBatch][Prepare]")
{
    Ant::Scene::World source;
    Ant::Scene::World wrong;
    const Ant::Scene::SceneObjectId deletedId = MakeSceneObjectId();
    REQUIRE(source.SpawnActorWithId<CatalogTestActor>(
        "Deleted",
        deletedId).IsValid());
    const WorldFingerprint before = CaptureWorldFingerprint(source);
    auto begin = source.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(deletedId).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto wrongResult =
        wrong.CommitPreparedMutation(std::move(prepared.GetValue()));
    CHECK(wrongResult.m_Status
        == Ant::Scene::WorldMutationCommitStatus::WrongWorld);
    CHECK_FALSE(wrongResult.m_bPublished);
    CHECK(CaptureWorldFingerprint(source) == before);
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(source)
        == 0);

    auto discardBegin = source.BeginMutationBatch();
    REQUIRE(discardBegin.HasValue());
    Ant::Scene::WorldMutationBatch discardBatch(
        std::move(discardBegin.GetValue()));
    REQUIRE(discardBatch.StageDelete(deletedId).HasValue());
    auto discarded = std::move(discardBatch).PrepareCommit();
    REQUIRE(discarded.HasValue());
    std::optional<Ant::Scene::PreparedWorldMutation> token(
        std::move(discarded.GetValue()));
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(source)
        != 0);
    token.reset();
    CHECK(Ant::Scene::WorldMutationBatchTestAccess::GetActiveGeneration(source)
        == 0);
    CHECK(CaptureWorldFingerprint(source) == before);
}

TEST_CASE(
    "World mutation commit publishes external state before transactional activation",
    "[Scene][Authoring][MutationBatch][Commit][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    world.BeginPlay();
    MutationLifecycleState lifecycle{
        .m_World = &world,
    };
    MutationExternalState external{
        .m_World = &world,
        .m_NewActorId = MakeSceneObjectId(),
    };
    lifecycle.m_ExternalPublished = &external.m_bPublished;
    g_MutationLifecycleState = &lifecycle;
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "TransactionalMutationActor",
        .m_AuthoredName = "Transactional",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            external.m_NewActorId),
    }).HasValue());
    const Ant::Scene::WorldMutationExternalPublicationHook hook{
        .m_Context = &external,
        .m_ValidateExpected = &ValidateMutationExternal,
        .m_Publish = &PublishMutationExternal,
        .m_Rollback = &RollbackMutationExternal,
    };
    REQUIRE(batch.SetExternalPublicationHook(hook).HasValue());
    CHECK_FALSE(batch.SetExternalPublicationHook(hook).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(external.m_PublishCount == 0);
    CHECK(external.m_RollbackCount == 0);

    const Ant::Scene::WorldMutationCommitResult result =
        world.CommitPreparedMutation(std::move(prepared.GetValue()));
    REQUIRE(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision == revision + 1);
    CHECK(external.m_ValidateCount == 2);
    CHECK(external.m_PublishCount == 1);
    CHECK(external.m_RollbackCount == 0);
    CHECK(external.m_bPublishSawNewGraph);
    CHECK(external.m_bPublished);
    CHECK_FALSE(external.m_bMutationReentryAccepted);
    CHECK(lifecycle.m_bActivationSawExternal);
    CHECK(lifecycle.m_Counter == 1);
    CHECK(lifecycle.m_PrepareCount == 1);
    CHECK(lifecycle.m_ArmCount == 1);
    CHECK(lifecycle.m_CompensatorDestructionCount == 1);
    CHECK_FALSE(lifecycle.m_bMutationReentryAccepted);
    const auto resolved = world.GetSceneObjectRegistry().ResolveActor(
        external.m_NewActorId);
    REQUIRE(resolved.IsResolved());
    CHECK(resolved.m_Actor->GetDebugLabel() == "Transactional");
}

TEST_CASE(
    "World mutation external publication authorization is exact scoped and ABA safe",
    "[Scene][Authoring][MutationBatch][Commit][ExternalAuthorization]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    Ant::Scene::World wrongWorld;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    world.BeginPlay();
    MutationLifecycleState lifecycle{
        .m_World = &world,
        .m_bThrowOnBegin = true,
    };
    g_MutationLifecycleState = &lifecycle;
    MutationExternalAuthorizationProbe probe{
        .m_World = &world,
        .m_WrongWorld = &wrongWorld,
    };
    int directDeniedTarget = 0;
    CHECK_FALSE(Access::TryExternalPublicationAction(
        world,
        1,
        1,
        Access::ExternalPublicationOperation::Publish,
        &directDeniedTarget));
    CHECK(directDeniedTarget == 0);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    probe.m_Generation = Access::GetActiveGeneration(world);
    probe.m_AuthorizationIdentity =
        Access::GetExternalAuthorizationIdentity(batch);
    probe.m_Token.emplace(
        Access::CaptureExternalPublicationAuthorization(batch));
    REQUIRE(probe.m_Generation != 0);
    REQUIRE(probe.m_AuthorizationIdentity != 0);
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "TransactionalMutationActor",
        .m_AuthoredName = "Authorization rollback",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            MakeSceneObjectId()),
    }).HasValue());
    REQUIRE(batch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &probe,
            .m_ValidateExpected =
                &ValidateMutationExternalAuthorization,
            .m_Publish = &PublishMutationExternalAuthorization,
            .m_Rollback = &RollbackMutationExternalAuthorization,
        }).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto rolledBack = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));
    CHECK(rolledBack.m_Status
        == Ant::Scene::WorldMutationCommitStatus::
            PublicationFailedRolledBack);
    CHECK(probe.m_bPublishAuthorized);
    CHECK(probe.m_bRollbackAuthorized);
    CHECK(probe.m_PublishTarget == 1);
    CHECK(probe.m_RollbackTarget == 1);
    CHECK(probe.m_bWrongWorldDenied);
    CHECK(probe.m_bWrongGenerationDenied);
    CHECK(probe.m_bWrongOperationDenied);
    CHECK(probe.m_bWrongPhaseDenied);
    CHECK(probe.m_bWrongDepthDenied);
    CHECK(probe.m_bNestedDenied);
    CHECK(probe.m_DeniedTarget == 0);
    int staleDeniedTarget = 0;
    CHECK_FALSE(Access::TryExternalPublicationAction(
        world,
        *probe.m_Token,
        Access::ExternalPublicationOperation::Publish,
        &staleDeniedTarget));
    CHECK(staleDeniedTarget == 0);

    const std::uint64_t staleIdentity = probe.m_AuthorizationIdentity;
    auto staleToken = std::move(*probe.m_Token);
    Access::SetNextGeneration(world, probe.m_Generation - 1);
    lifecycle.m_bThrowOnBegin = false;
    probe = MutationExternalAuthorizationProbe{
        .m_World = &world,
        .m_WrongWorld = &wrongWorld,
    };
    probe.m_StaleToken.emplace(std::move(staleToken));
    auto abaBegin = world.BeginMutationBatch();
    REQUIRE(abaBegin.HasValue());
    Ant::Scene::WorldMutationBatch abaBatch(
        std::move(abaBegin.GetValue()));
    probe.m_Generation = Access::GetActiveGeneration(world);
    probe.m_AuthorizationIdentity =
        Access::GetExternalAuthorizationIdentity(abaBatch);
    probe.m_Token.emplace(
        Access::CaptureExternalPublicationAuthorization(abaBatch));
    CHECK(probe.m_Generation == 1);
    CHECK(probe.m_AuthorizationIdentity != staleIdentity);
    REQUIRE(abaBatch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "TransactionalMutationActor",
        .m_AuthoredName = "Authorization ABA",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            MakeSceneObjectId()),
    }).HasValue());
    REQUIRE(abaBatch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &probe,
            .m_ValidateExpected =
                &ValidateMutationExternalAuthorization,
            .m_Publish = &PublishMutationExternalAuthorization,
            .m_Rollback = &RollbackMutationExternalAuthorization,
        }).HasValue());
    auto abaPrepared = std::move(abaBatch).PrepareCommit();
    REQUIRE(abaPrepared.HasValue());
    const auto published = world.CommitPreparedMutation(
        std::move(abaPrepared.GetValue()));
    CHECK(published.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(probe.m_bPublishAuthorized);
    CHECK(probe.m_PublishTarget == 1);
    CHECK(probe.m_bStaleIdentityDenied);
    CHECK(probe.m_DeniedTarget == 0);
}

TEST_CASE(
    "World mutation external publication tokens are bound to the exact World",
    "[Scene][Authoring][MutationBatch][Commit][ExternalAuthorization][CrossWorld]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Scene::World firstWorld;
    Ant::Scene::World secondWorld;
    const Ant::Scene::ActorHandle firstHandle =
        firstWorld.SpawnActor("First World target");
    const Ant::Scene::ActorHandle secondHandle =
        secondWorld.SpawnActor("Second World target");
    REQUIRE(firstHandle.IsValid());
    REQUIRE(secondHandle.IsValid());
    const Ant::Scene::Actor* const firstActor =
        firstWorld.ResolveActor(firstHandle);
    const Ant::Scene::Actor* const secondActor =
        secondWorld.ResolveActor(secondHandle);
    REQUIRE(firstActor != nullptr);
    REQUIRE(secondActor != nullptr);

    auto firstBegin = firstWorld.BeginMutationBatch();
    auto secondBegin = secondWorld.BeginMutationBatch();
    REQUIRE(firstBegin.HasValue());
    REQUIRE(secondBegin.HasValue());
    Ant::Scene::WorldMutationBatch firstBatch(
        std::move(firstBegin.GetValue()));
    Ant::Scene::WorldMutationBatch secondBatch(
        std::move(secondBegin.GetValue()));
    CrossWorldAuthorizationProbe probe{
        .m_LiveWorld = &secondWorld,
    };
    probe.m_RejectedToken.emplace(
        Access::CaptureExternalPublicationAuthorization(firstBatch));
    probe.m_ExpectedToken.emplace(
        Access::CaptureExternalPublicationAuthorization(secondBatch));
    REQUIRE(firstBatch.StageDelete(
        firstActor->GetSceneObjectId()).HasValue());
    REQUIRE(secondBatch.StageDelete(
        secondActor->GetSceneObjectId()).HasValue());
    REQUIRE(secondBatch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &probe,
            .m_ValidateExpected = &ValidateMutationExternalAuthorization,
            .m_Publish = &PublishCrossWorldAuthorization,
            .m_Rollback = &RollbackCrossWorldAuthorization,
        }).HasValue());
    auto prepared = std::move(secondBatch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto result = secondWorld.CommitPreparedMutation(
        std::move(prepared.GetValue()));
    REQUIRE(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(probe.m_bRejected);
    CHECK(probe.m_RejectedTarget == 0);
    CHECK(probe.m_bExpectedAuthorized);
    CHECK(probe.m_ExpectedTarget == 1);
    firstBatch.Abort();
}

TEST_CASE(
    "World mutation external publication tokens are stale after Abort",
    "[Scene][Authoring][MutationBatch][ExternalAuthorization][Stale]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Scene::World world;
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    auto token = Access::CaptureExternalPublicationAuthorization(batch);
    batch.Abort();

    int target = 0;
    CHECK_FALSE(Access::TryExternalPublicationAction(
        world,
        token,
        Access::ExternalPublicationOperation::Publish,
        &target));
    CHECK(target == 0);
    auto reusable = world.BeginMutationBatch();
    REQUIRE(reusable.HasValue());
    reusable.GetValue().Abort();
}

TEST_CASE(
    "World mutation Begin fails closed when external authorization identity is exhausted",
    "[Scene][Authoring][MutationBatch][Gate][ExternalAuthorization][Capacity]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    const std::uint64_t savedIdentity =
        Access::GetLastExternalAuthorizationIdentityForTest();
    struct IdentityRestore final
    {
        std::uint64_t m_Value = 0;

        ~IdentityRestore()
        {
            Access::SetLastExternalAuthorizationIdentityForTest(m_Value);
        }
    } restore{savedIdentity};

    Ant::Scene::World world;
    const std::uint64_t nextGeneration = Access::GetNextGeneration(world);
    const std::uint8_t phase = Access::GetPhase(world);
    Access::SetLastExternalAuthorizationIdentityForTest(
        std::numeric_limits<std::uint64_t>::max());
    auto begin = world.BeginMutationBatch();
    REQUIRE_FALSE(begin.HasValue());
    CHECK(begin.GetError()
        == Ant::Scene::WorldMutationError::CapacityOverflow);
    CHECK(Access::GetNextGeneration(world) == nextGeneration);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(Access::GetPhase(world) == phase);
}

TEST_CASE(
    "World mutation external publication tokens reject a same-address World successor",
    "[Scene][Authoring][MutationBatch][Commit][ExternalAuthorization][SuccessorABA]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    PlacementWorldSlot slot;
    Ant::Scene::World& firstWorld = slot.Construct();
    const Ant::Scene::World* const oldIdentity = &firstWorld;
    auto firstBegin = firstWorld.BeginMutationBatch();
    REQUIRE(firstBegin.HasValue());
    Ant::Scene::WorldMutationBatch firstBatch(
        std::move(firstBegin.GetValue()));
    auto staleToken =
        Access::CaptureExternalPublicationAuthorization(firstBatch);
    firstBatch.Abort();
    slot.Destroy();

    Ant::Scene::World& successor = slot.Construct();
    REQUIRE(&successor == oldIdentity);
    const Ant::Scene::ActorHandle handle =
        successor.SpawnActor("Successor target");
    const Ant::Scene::Actor* const actor = successor.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    auto successorBegin = successor.BeginMutationBatch();
    REQUIRE(successorBegin.HasValue());
    Ant::Scene::WorldMutationBatch successorBatch(
        std::move(successorBegin.GetValue()));
    CrossWorldAuthorizationProbe probe{
        .m_LiveWorld = &successor,
    };
    probe.m_RejectedToken.emplace(std::move(staleToken));
    probe.m_ExpectedToken.emplace(
        Access::CaptureExternalPublicationAuthorization(successorBatch));
    REQUIRE(successorBatch.StageDelete(
        actor->GetSceneObjectId()).HasValue());
    REQUIRE(successorBatch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &probe,
            .m_ValidateExpected = &ValidateMutationExternalAuthorization,
            .m_Publish = &PublishCrossWorldAuthorization,
            .m_Rollback = &RollbackCrossWorldAuthorization,
        }).HasValue());
    auto prepared = std::move(successorBatch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto result = successor.CommitPreparedMutation(
        std::move(prepared.GetValue()));
    REQUIRE(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(probe.m_bRejected);
    CHECK(probe.m_RejectedTarget == 0);
    CHECK(probe.m_bExpectedAuthorized);
    CHECK(probe.m_ExpectedTarget == 1);
}

TEST_CASE(
    "World mutation lifecycle compensator preparation failures consume the batch strongly",
    "[Scene][Authoring][MutationBatch][Prepare][LifecycleMatrix]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    const std::array<MutationLifecyclePrepareOutcome, 3> outcomes{
        MutationLifecyclePrepareOutcome::ReturnedError,
        MutationLifecyclePrepareOutcome::NullToken,
        MutationLifecyclePrepareOutcome::Throw,
    };
    for (MutationLifecyclePrepareOutcome outcome : outcomes)
    {
        DYNAMIC_SECTION("prepare outcome " << static_cast<int>(outcome))
        {
            Ant::Reflection::TypeRegistry registry =
                MakeFrozenRegistryWithTransactionalMutationActor();
            Ant::Scene::ActorTypeCatalog catalog;
            REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
                "TransactionalMutationActor",
                &MakeTransactionalMutationActor).m_bSuccess);
            REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
                "LegacyThrowMutationActor",
                &MakeLegacyThrowMutationActor).m_bSuccess);
            REQUIRE(catalog.Freeze(registry).m_bSuccess);
            Ant::Scene::World world;
            world.SetTypeRegistry(&registry);
            REQUIRE(world.SetActorTypeCatalog(&catalog));
            world.BeginPlay();
            MutationLifecycleState lifecycle{
                .m_World = &world,
                .m_PrepareOutcome = outcome,
            };
            g_MutationLifecycleState = &lifecycle;
            const WorldFingerprint before = CaptureWorldFingerprint(world);
            const std::uint64_t revision = world.GetMutationRevision();
            const Ant::Scene::SceneObjectId id = MakeSceneObjectId();

            auto begin = world.BeginMutationBatch();
            REQUIRE(begin.HasValue());
            Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
            REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "TransactionalMutationActor",
                .m_AuthoredName = "Prepare failure",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(id),
            }).HasValue());
            auto prepared = std::move(batch).PrepareCommit();
            REQUIRE_FALSE(prepared.HasValue());
            CHECK(prepared.GetError()
                == Ant::Scene::WorldMutationError::
                    LifecycleCompensationPrepareFailed);
            CHECK(lifecycle.m_PrepareCount == 1);
            CHECK(lifecycle.m_TargetDestructionCount == 1);
            CHECK(CaptureWorldFingerprint(world) == before);
            CHECK(world.GetMutationRevision() == revision);
            CHECK_FALSE(world.GetSceneObjectRegistry().ResolveActor(id)
                .IsResolved());
            CHECK(Access::GetActiveGeneration(world) == 0);
            auto usability = world.BeginMutationBatch();
            REQUIRE(usability.HasValue());
            usability.GetValue().Abort();
        }
    }
}

TEST_CASE(
    "World mutation lifecycle arm and restored validation failures classify exactly",
    "[Scene][Authoring][MutationBatch][Commit][LifecycleMatrix]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    SECTION("arm fails before callback entry")
    {
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        world.BeginPlay();
        MutationLifecycleState lifecycle{
            .m_World = &world,
            .m_bThrowOnBegin = true,
            .m_bArmFails = true,
        };
        g_MutationLifecycleState = &lifecycle;
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revision = world.GetMutationRevision();
        const Ant::Scene::SceneObjectId id = MakeSceneObjectId();
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "TransactionalMutationActor",
            .m_AuthoredName = "Arm failure",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(id),
        }).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE(prepared.HasValue());
        const auto result = world.CommitPreparedMutation(
            std::move(prepared.GetValue()));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::
                PublicationFailedRolledBack);
        CHECK(lifecycle.m_ArmCount == 1);
        CHECK(lifecycle.m_Counter == 0);
        CHECK(lifecycle.m_CompensateCount == 0);
        CHECK(lifecycle.m_ValidateCount == 0);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revision);
        CHECK(Access::GetActiveGeneration(world) == 0);
    }

    SECTION("ValidateRestored failure requires recovery")
    {
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        world.BeginPlay();
        MutationLifecycleState lifecycle{
            .m_World = &world,
            .m_bThrowOnBegin = true,
            .m_bValidateFails = true,
        };
        g_MutationLifecycleState = &lifecycle;
        const std::uint64_t revision = world.GetMutationRevision();
        const Ant::Scene::SceneObjectId id = MakeSceneObjectId();
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "TransactionalMutationActor",
            .m_AuthoredName = "Validation failure",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(id),
        }).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE(prepared.HasValue());
        const auto result = world.CommitPreparedMutation(
            std::move(prepared.GetValue()));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::RecoveryRequired);
        CHECK(lifecycle.m_ArmCount == 1);
        CHECK(lifecycle.m_Counter == 0);
        CHECK(lifecycle.m_CompensateCount == 1);
        CHECK(lifecycle.m_ValidateCount == 1);
        CHECK(world.GetMutationRevision() == revision + 1);
        CHECK_FALSE(world.GetSceneObjectRegistry().ResolveActor(id)
            .IsResolved());
        CHECK(Access::GetActiveGeneration(world) == 0);
    }
}

TEST_CASE(
    "Transactional Component consecutive actions arm after prior callbacks and unwind two one zero",
    "[Scene][Authoring][MutationBatch][Commit][LifecycleMatrix][Component]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor* const owner = world.ResolveActor(ownerHandle);
    REQUIRE(owner != nullptr);
    world.BeginPlay();
    MutationLifecycleState lifecycle{
        .m_World = &world,
        .m_bThrowOnComponentBegin = true,
    };
    g_MutationLifecycleState = &lifecycle;
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();
    const Ant::Scene::SceneObjectId id = MakeSceneObjectId();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationComponentCreate{
        .m_OwnerId = owner->GetSceneObjectId(),
        .m_ReflectedTypeName = "TransactionalMutationComponent",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(id),
    }).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto result = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));
    CHECK(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::
            PublicationFailedRolledBack);
    CHECK(lifecycle.m_PrepareCount == 2);
    CHECK(lifecycle.m_ArmCount == 2);
    CHECK(lifecycle.m_ForwardValueCount == 2);
    CHECK(lifecycle.m_ForwardValues[0] == 1);
    CHECK(lifecycle.m_ForwardValues[1] == 2);
    CHECK(lifecycle.m_CompensateCount == 2);
    CHECK(lifecycle.m_CompensatedValues[0] == 1);
    CHECK(lifecycle.m_CompensatedValues[1] == 0);
    CHECK(lifecycle.m_ValidateCount == 2);
    CHECK(lifecycle.m_Counter == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revision);
    CHECK_FALSE(world.GetSceneObjectRegistry().ResolveComponent(id)
        .IsResolved());
}

TEST_CASE(
    "World mutation Prepare rejects allocator and capacity corruption table strongly",
    "[Scene][Authoring][MutationBatch][Prepare][CorruptionMatrix]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    using Corruption = Access::PrepareCorruption;
    struct Case final
    {
        Corruption m_Corruption;
        Ant::Scene::WorldMutationError m_Expected;
    };
    const std::array<Case, 10> cases{
        Case{ Corruption::ActorFreeSlotIndex,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ActorSlotGenerationZero,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ActorNextGenerationZero,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ActorSlotCapacity,
            Ant::Scene::WorldMutationError::CapacityOverflow },
        Case{ Corruption::ComponentFreeSlotIndex,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ComponentSlotGenerationZero,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ComponentNextGenerationZero,
            Ant::Scene::WorldMutationError::StateDiverged },
        Case{ Corruption::ComponentSlotCapacity,
            Ant::Scene::WorldMutationError::CapacityOverflow },
        Case{ Corruption::LifecycleActionCapacity,
            Ant::Scene::WorldMutationError::CapacityOverflow },
        Case{ Corruption::DiagnosticCapacity,
            Ant::Scene::WorldMutationError::CapacityOverflow },
    };

    for (const Case& test : cases)
    {
        DYNAMIC_SECTION("corruption "
            << static_cast<int>(test.m_Corruption))
        {
            Ant::Reflection::TypeRegistry registry =
                MakeFrozenRegistryWithTransactionalMutationActor();
            Ant::Scene::ActorTypeCatalog catalog;
            REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
                "TransactionalMutationActor",
                &MakeTransactionalMutationActor).m_bSuccess);
            REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
                "LegacyThrowMutationActor",
                &MakeLegacyThrowMutationActor).m_bSuccess);
            REQUIRE(catalog.Freeze(registry).m_bSuccess);
            Ant::Scene::World world;
            world.SetTypeRegistry(&registry);
            REQUIRE(world.SetActorTypeCatalog(&catalog));
            const Ant::Scene::ActorHandle ownerHandle =
                world.SpawnActor("Corruption owner");
            Ant::Scene::Actor* const owner =
                world.ResolveActor(ownerHandle);
            REQUIRE(owner != nullptr);
            owner->AddComponent<Ant::Scene::ActorComponent>();
            world.BeginPlay();
            MutationLifecycleState lifecycle{ .m_World = &world };
            g_MutationLifecycleState = &lifecycle;
            const WorldFingerprint before = CaptureWorldFingerprint(world);
            const auto internalBefore =
                Ant::Scene::PreparedWorldReplacementTestAccess::
                    CaptureWorldInternalFingerprint(world);
            const std::uint64_t revision = world.GetMutationRevision();
            const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId();
            const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId();

            auto begin = world.BeginMutationBatch();
            REQUIRE(begin.HasValue());
            Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
            REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "TransactionalMutationActor",
                .m_AuthoredName = "Corruption actor",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(actorId),
            }).HasValue());
            REQUIRE(batch.StageCreate(
                Ant::Scene::WorldMutationComponentCreate{
                    .m_OwnerId = owner->GetSceneObjectId(),
                    .m_ReflectedTypeName =
                        "TransactionalMutationComponent",
                    .m_IdClaim =
                        Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                            componentId),
                }).HasValue());
            Access::SetPrepareCorruption(batch, test.m_Corruption);
            auto prepared = std::move(batch).PrepareCommit();
            REQUIRE_FALSE(prepared.HasValue());
            CHECK(prepared.GetError() == test.m_Expected);
            CHECK(CaptureWorldFingerprint(world) == before);
            CHECK(Ant::Scene::PreparedWorldReplacementTestAccess::
                CaptureWorldInternalFingerprint(world) == internalBefore);
            CHECK(world.GetMutationRevision() == revision);
            CHECK_FALSE(world.GetSceneObjectRegistry().ResolveActor(actorId)
                .IsResolved());
            CHECK_FALSE(world.GetSceneObjectRegistry()
                .ResolveComponent(componentId).IsResolved());
            CHECK(Access::GetActiveGeneration(world) == 0);
            auto usability = world.BeginMutationBatch();
            REQUIRE(usability.HasValue());
            usability.GetValue().Abort();
        }
    }
}

TEST_CASE(
    "World mutation virtual allocators skip zero when generations wrap",
    "[Scene][Authoring][MutationBatch][Prepare][CorruptionMatrix][Wrap]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    constexpr std::uint32_t wrappedFrom =
        std::numeric_limits<std::uint32_t>::max();
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    MutationLifecycleState lifecycle{ .m_World = &world };
    g_MutationLifecycleState = &lifecycle;

    Access::SetNextActorRuntimeGeneration(world, wrappedFrom);
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId();
    auto actorBegin = world.BeginMutationBatch();
    REQUIRE(actorBegin.HasValue());
    Ant::Scene::WorldMutationBatch actorBatch(
        std::move(actorBegin.GetValue()));
    REQUIRE(actorBatch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "TransactionalMutationActor",
        .m_AuthoredName = "Wrapped actor",
        .m_IdClaim =
            Ant::Scene::WorldMutationIdClaim::FreshExplicit(actorId),
    }).HasValue());
    auto actorPrepared = std::move(actorBatch).PrepareCommit();
    REQUIRE(actorPrepared.HasValue());
    const auto actorResult = world.CommitPreparedMutation(
        std::move(actorPrepared.GetValue()));
    REQUIRE(actorResult.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    REQUIRE(actorResult.m_Bindings.GetBindings().size() == 1);
    CHECK(actorResult.m_Bindings.GetBindings()[0]
        .m_ActorHandle.m_Generation == wrappedFrom);
    CHECK(Access::GetNextActorRuntimeGeneration(world) == 1);

    const auto actorResolved =
        world.GetSceneObjectRegistry().ResolveActor(actorId);
    REQUIRE(actorResolved.IsResolved());
    Access::SetNextComponentRuntimeGeneration(
        *const_cast<Ant::Scene::Actor*>(actorResolved.m_Actor),
        wrappedFrom);
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId();
    auto componentBegin = world.BeginMutationBatch();
    REQUIRE(componentBegin.HasValue());
    Ant::Scene::WorldMutationBatch componentBatch(
        std::move(componentBegin.GetValue()));
    REQUIRE(componentBatch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = actorId,
            .m_ReflectedTypeName = "TransactionalMutationComponent",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(componentId),
        }).HasValue());
    auto componentPrepared = std::move(componentBatch).PrepareCommit();
    REQUIRE(componentPrepared.HasValue());
    const auto componentResult = world.CommitPreparedMutation(
        std::move(componentPrepared.GetValue()));
    REQUIRE(componentResult.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    REQUIRE(componentResult.m_Bindings.GetBindings().size() == 1);
    CHECK(componentResult.m_Bindings.GetBindings()[0]
        .m_ComponentHandle.m_Generation == wrappedFrom);
    CHECK(Access::GetNextComponentRuntimeGeneration(
        *actorResolved.m_Actor) == 1);
}

TEST_CASE(
    "World mutation transactional activation failure restores scene external state and only applied optional references",
    "[Scene][Authoring][MutationBatch][Commit][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    MutationLifecycleState lifecycle{
        .m_World = &world,
    };
    g_MutationLifecycleState = &lifecycle;
    const Ant::Scene::SceneObjectId appliedOwnerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId untouchedOwnerId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId deletedTargetId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId survivingTargetId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Applied reference owner",
        appliedOwnerId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Untouched reference owner",
        untouchedOwnerId).IsValid());
    REQUIRE(world.SpawnActorByTypeWithId(
        "TransactionalMutationActor",
        "Deleted reference target",
        deletedTargetId).IsValid());
    REQUIRE(world.SpawnActorWithId<CatalogTestActor>(
        "Surviving reference target",
        survivingTargetId).IsValid());
    world.BeginPlay();
    REQUIRE(lifecycle.m_Counter == 1);
    lifecycle.m_bThrowOnBegin = true;
    MutationExternalState external{
        .m_World = &world,
        .m_NewActorId = MakeSceneObjectId(),
    };
    lifecycle.m_ExternalPublished = &external.m_bPublished;
    MutationReferenceCell appliedReference{
        .m_OwnerId = appliedOwnerId,
        .m_TargetId = deletedTargetId,
    };
    MutationReferenceCell untouchedReference{
        .m_OwnerId = untouchedOwnerId,
        .m_TargetId = survivingTargetId,
    };
    FakeWorldMutationReferenceSource references;
    references.m_ExpectedActorCount = 4;
    references.m_Facts.push_back(MakeMutationReferenceFact(
        appliedReference,
        Ant::Scene::WorldMutationReferencePolicy::Optional,
        true));
    references.m_Facts.push_back(MakeMutationReferenceFact(
        untouchedReference,
        Ant::Scene::WorldMutationReferencePolicy::Optional,
        true));
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch(&references);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageDelete(deletedTargetId).HasValue());
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "TransactionalMutationActor",
        .m_AuthoredName = "Failing transactional",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
            external.m_NewActorId),
    }).HasValue());
    REQUIRE(batch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &external,
            .m_ValidateExpected = &ValidateMutationExternal,
            .m_Publish = &PublishMutationExternal,
            .m_Rollback = &RollbackMutationExternal,
        }).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto result = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));

    CHECK(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::
            PublicationFailedRolledBack);
    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision == 0);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(external.m_NewActorId).IsResolved());
    CHECK(lifecycle.m_Counter == 1);
    CHECK(lifecycle.m_CompensateCount == 2);
    CHECK(lifecycle.m_ValidateCount == 2);
    CHECK(lifecycle.m_CompensatorDestructionCount == 2);
    CHECK(external.m_PublishCount == 1);
    CHECK(external.m_RollbackCount == 1);
    CHECK(external.m_bRollbackSawOldGraph);
    CHECK_FALSE(external.m_bPublished);
    CHECK(appliedReference.m_ApplyNullCount == 1);
    CHECK(appliedReference.m_RestoreCount == 1);
    CHECK(appliedReference.m_TargetId == deletedTargetId);
    CHECK(untouchedReference.m_ApplyNullCount == 0);
    CHECK(untouchedReference.m_RestoreCount == 0);
    CHECK(untouchedReference.m_TargetId == survivingTargetId);
    REQUIRE_FALSE(result.m_PublicationDiagnostics.GetRecords().empty());
    CHECK(std::holds_alternative<Ant::Scene::WorldMutationLifecycleDiagnostic>(
        result.m_PublicationDiagnostics.GetRecords().front()));
}

TEST_CASE(
    "World mutation legacy lifecycle failure requires recovery after mechanical restore",
    "[Scene][Authoring][MutationBatch][Commit][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    world.BeginPlay();
    MutationLifecycleState lifecycle{
        .m_World = &world,
    };
    g_MutationLifecycleState = &lifecycle;
    const Ant::Scene::SceneObjectId id = MakeSceneObjectId();
    const std::uint64_t revision = world.GetMutationRevision();

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "LegacyThrowMutationActor",
        .m_AuthoredName = "Legacy",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(id),
    }).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    const auto result = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));

    CHECK(result.m_Status
        == Ant::Scene::WorldMutationCommitStatus::RecoveryRequired);
    CHECK_FALSE(result.m_bPublished);
    CHECK(result.m_ResultMutationRevision != 0);
    CHECK(world.GetMutationRevision() == revision + 1);
    CHECK_FALSE(world.GetSceneObjectRegistry().ResolveActor(id).IsResolved());
    CHECK(lifecycle.m_Counter == 1);
    REQUIRE(result.m_PublicationDiagnostics.GetRecords().size() >= 2);
    const auto* missing = std::get_if<
        Ant::Scene::WorldMutationLifecycleDiagnostic>(
            &result.m_PublicationDiagnostics.GetRecords()[1]);
    REQUIRE(missing != nullptr);
    CHECK(missing->m_Outcome
        == Ant::Scene::WorldMutationLifecycleDiagnosticOutcome::
            CompensatorMissing);
}

TEST_CASE(
    "Task4B stages a frozen authored property only on its sealed provisional target",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Contract]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());

    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "Prepared property target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const std::optional<Ant::Reflection::FrozenPropertyIdentity> identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());

    auto staged = batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "Configured before publication"),
        });
    REQUIRE(staged.HasValue());
    const Ant::Scene::Actor* candidate = batch.ResolveActor(created.GetValue());
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetDebugLabel() == "Configured before publication");
    batch.Abort();
}

TEST_CASE(
    "Task4B StageAuthoredProperty derives baseline and token from one getter read",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][SingleGetter]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCountedPreparedActorProperty();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "counted-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "CatalogTestActor",
        "CountedLabel");
    REQUIRE(identity.has_value());
    g_CountedPreparedGetterCalls = 0;

    const auto staged = batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "single-read-value"),
        });

    REQUIRE(staged.HasValue());
    CHECK(g_CountedPreparedGetterCalls == 1);
    const Ant::Scene::Actor* const candidate =
        batch.ResolveActor(created.GetValue());
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetDebugLabel() == "single-read-value");
    batch.Abort();
}

TEST_CASE(
    "Task4B rejected staged property preserves exact candidate and overlay state",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][StrongFailure]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCountedPreparedActorProperty();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "strong-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "CatalogTestActor",
        "CountedLabel");
    REQUIRE(identity.has_value());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("baseline"),
        }).HasValue());
    const Access::RecordingSnapshot before =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(before.m_PropertyWrites.size() == 1);

    g_bThrowCountedPreparedValidation = true;
    const auto failed = batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("rejected"),
        });
    g_bThrowCountedPreparedValidation = false;

    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::AllocationFailed);
    const Access::RecordingSnapshot after =
        Access::CaptureRecordingSnapshot(batch);
    CHECK(after == before);
    const Ant::Scene::Actor* const candidate =
        batch.ResolveActor(created.GetValue());
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetDebugLabel() == "baseline");
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("recovered"),
        }).HasValue());
    CHECK(candidate->GetDebugLabel() == "recovered");
    batch.Abort();
}

TEST_CASE(
    "Task4B coalesces authored writes at a stable position and normalizes the baseline round trip",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Coalescing]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "Task4PropertyActor",
        .m_AuthoredName = "coalesce-baseline",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());
    const auto stage = [&batch, &created, &identity](std::string value)
    {
        return batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = created.GetValue(),
                .m_Property = *identity,
                .m_Value = Ant::Reflection::PropertyValue::FromString(value),
            });
    };

    REQUIRE(stage("first").HasValue());
    const Access::RecordingSnapshot first =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(first.m_PropertyWrites.size() == 1);
    CHECK(first.m_PropertyWrites[0].m_Baseline.AsString()
        == "coalesce-baseline");
    CHECK(first.m_PropertyWrites[0].m_Value.AsString() == "first");
    CHECK(first.m_PropertyWrites[0].m_bActive);

    REQUIRE(stage("second").HasValue());
    const Access::RecordingSnapshot second =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(second.m_PropertyWrites.size() == 1);
    CHECK(second.m_PropertyWrites[0].m_Baseline.AsString()
        == "coalesce-baseline");
    CHECK(second.m_PropertyWrites[0].m_Value.AsString() == "second");
    CHECK(second.m_PropertyWrites[0].m_bActive);

    REQUIRE(stage("coalesce-baseline").HasValue());
    const Access::RecordingSnapshot restored =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(restored.m_PropertyWrites.size() == 1);
    CHECK(restored.m_PropertyWrites[0].m_Baseline.AsString()
        == "coalesce-baseline");
    CHECK(restored.m_PropertyWrites[0].m_Value.AsString()
        == "coalesce-baseline");
    CHECK_FALSE(restored.m_PropertyWrites[0].m_bActive);
    const Ant::Scene::Actor* candidate = batch.ResolveActor(created.GetValue());
    REQUIRE(candidate != nullptr);
    CHECK(candidate->GetDebugLabel() == "coalesce-baseline");

    REQUIRE(stage("rediverged").HasValue());
    const Access::RecordingSnapshot rediverged =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(rediverged.m_PropertyWrites.size() == 1);
    CHECK(rediverged.m_PropertyWrites[0].m_Baseline.AsString()
        == "coalesce-baseline");
    CHECK(rediverged.m_PropertyWrites[0].m_Value.AsString()
        == "rediverged");
    CHECK(rediverged.m_PropertyWrites[0].m_bActive);
    CHECK(candidate->GetDebugLabel() == "rediverged");
    batch.Abort();
}

TEST_CASE(
    "Task4B actor delete closure removes its staged property overlay",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][DeleteClosure]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "delete-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("staged"),
        }).HasValue());
    CHECK(Access::CaptureRecordingSnapshot(batch).m_PropertyWrites.size()
        == 1);

    REQUIRE(batch.StageDelete(created.GetValue()).HasValue());
    CHECK(Access::CaptureRecordingSnapshot(batch).m_PropertyWrites.empty());
    CHECK(batch.ResolveActor(created.GetValue()) == nullptr);
    batch.Abort();
}

TEST_CASE(
    "Task4B stages every current Scene component authored value with exact semantics",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][ComponentKinds]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const std::uint64_t revision = world.GetMutationRevision();
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto actor = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "component-owner",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(actor.HasValue());
    const auto createComponent = [&] (std::string typeName)
    {
        return batch.StageCreate(Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = actor.GetValue(),
            .m_ReflectedTypeName = std::move(typeName),
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    };
    auto sceneId = createComponent("SceneComponent");
    auto meshId = createComponent("StaticMeshComponent");
    auto cameraId = createComponent("CameraComponent");
    auto lightId = createComponent("DirectionalLightComponent");
    REQUIRE(sceneId.HasValue());
    REQUIRE(meshId.HasValue());
    REQUIRE(cameraId.HasValue());
    REQUIRE(lightId.HasValue());
    const auto stage = [&] (
        Ant::Scene::SceneObjectId id,
        std::string_view declaringType,
        std::string_view propertyPath,
        Ant::Reflection::PropertyValue value)
    {
        const auto identity = registry.ResolveFrozenPropertyIdentity(
            declaringType,
            propertyPath);
        REQUIRE(identity.has_value());
        const auto result = batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = id,
                .m_Property = *identity,
                .m_Value = std::move(value),
            });
        CAPTURE(declaringType, propertyPath);
        REQUIRE(result.HasValue());
    };

    stage(
        sceneId.GetValue(),
        "ActorComponent",
        "Active",
        Ant::Reflection::PropertyValue::FromBool(false));
    Ant::Math::Transform exactTransform = Ant::Math::Transform::Identity();
    exactTransform.SetTranslation(Ant::Math::Vector3(
        Ant::Math::KindaSmallNumber * 0.25f,
        0.0f,
        0.0f));
    stage(
        sceneId.GetValue(),
        "SceneComponent",
        "RelativeTransform",
        Ant::Reflection::PropertyValue::FromTransform(exactTransform));
    stage(
        meshId.GetValue(),
        "StaticMeshComponent",
        "StaticMesh",
        Ant::Reflection::PropertyValue::FromAssetReference(
            "asset://Meshes/Prepared.antmesh"));
    stage(
        meshId.GetValue(),
        "StaticMeshComponent",
        "Material",
        Ant::Reflection::PropertyValue::FromAssetReference(
            "asset://Materials/Prepared.antmaterial"));
    const Ant::Math::LinearColor exactBaseColor(
        1.0f - Ant::Math::KindaSmallNumber * 0.25f,
        0.85f,
        0.25f,
        1.0f);
    stage(
        meshId.GetValue(),
        "StaticMeshComponent",
        "MaterialBaseColor",
        Ant::Reflection::PropertyValue::FromLinearColor(exactBaseColor));
    stage(cameraId.GetValue(), "CameraComponent", "FieldOfViewYDegrees",
        Ant::Reflection::PropertyValue::FromDouble(70.0));
    stage(cameraId.GetValue(), "CameraComponent", "AspectRatio",
        Ant::Reflection::PropertyValue::FromDouble(1.5));
    stage(cameraId.GetValue(), "CameraComponent", "NearClipPlane",
        Ant::Reflection::PropertyValue::FromDouble(0.25));
    stage(cameraId.GetValue(), "CameraComponent", "FarClipPlane",
        Ant::Reflection::PropertyValue::FromDouble(500.0));
    stage(lightId.GetValue(), "DirectionalLightComponent", "Enabled",
        Ant::Reflection::PropertyValue::FromBool(false));
    const Ant::Math::LinearColor lightColor(0.2f, 0.3f, 0.4f, 1.0f);
    stage(lightId.GetValue(), "DirectionalLightComponent", "Color",
        Ant::Reflection::PropertyValue::FromLinearColor(lightColor));
    stage(lightId.GetValue(), "DirectionalLightComponent", "Intensity",
        Ant::Reflection::PropertyValue::FromFloat(3.5f));

    const auto* scene = dynamic_cast<const Ant::Scene::SceneComponent*>(
        batch.ResolveComponent(sceneId.GetValue()));
    const auto* mesh = dynamic_cast<const Ant::Scene::StaticMeshComponent*>(
        batch.ResolveComponent(meshId.GetValue()));
    const auto* camera = dynamic_cast<const Ant::Scene::CameraComponent*>(
        batch.ResolveComponent(cameraId.GetValue()));
    const auto* light =
        dynamic_cast<const Ant::Scene::DirectionalLightComponent*>(
            batch.ResolveComponent(lightId.GetValue()));
    REQUIRE(scene != nullptr);
    REQUIRE(mesh != nullptr);
    REQUIRE(camera != nullptr);
    REQUIRE(light != nullptr);
    CHECK_FALSE(scene->IsActive());
    CHECK(Ant::Reflection::PropertyValue::FromTransform(
        scene->GetRelativeTransform()).IsSemanticallyEqual(
            Ant::Reflection::PropertyValue::FromTransform(exactTransform)));
    CHECK(mesh->GetStaticMeshReference().ToSerializedString()
        == "asset://Meshes/Prepared.antmesh");
    CHECK(mesh->GetMaterialReference().ToSerializedString()
        == "asset://Materials/Prepared.antmaterial");
    CHECK(Ant::Reflection::PropertyValue::FromLinearColor(
        mesh->GetMaterialBaseColor()).IsSemanticallyEqual(
            Ant::Reflection::PropertyValue::FromLinearColor(exactBaseColor)));
    CHECK(camera->GetFieldOfViewYDegrees() == 70.0);
    CHECK(camera->GetAspectRatio() == 1.5);
    CHECK(camera->GetNearClipPlane() == 0.25);
    CHECK(camera->GetFarClipPlane() == 500.0);
    CHECK_FALSE(light->IsLightEnabled());
    CHECK(Ant::Reflection::PropertyValue::FromLinearColor(
        light->GetLightColor()).IsSemanticallyEqual(
            Ant::Reflection::PropertyValue::FromLinearColor(lightColor)));
    CHECK(light->GetIntensity() == 3.5f);
    CHECK(world.GetMutationRevision() == revision);
    batch.Abort();
}

TEST_CASE(
    "Task4B stages every reflected PropertyValue payload without invoking the ordinary setter wrapper",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][AllValueKinds]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "Task4PropertyActor",
        .m_AuthoredName = "all-property-kinds",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());

    const auto stage = [&] (
        std::string_view name,
        Ant::Reflection::PropertyValue value)
    {
        const auto identity = registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            name);
        REQUIRE(identity.has_value());
        const auto result = batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = created.GetValue(),
                .m_Property = *identity,
                .m_Value = std::move(value),
            });
        CAPTURE(name);
        REQUIRE(result.HasValue());
    };
    Ant::Math::Transform transform = Ant::Math::Transform::Identity();
    transform.SetTranslation(Ant::Math::Vector3(7.0, 8.0, 9.0));
    const Ant::Math::Quaternion quaternion =
        Ant::Math::Quaternion::FromAxisAngleDegrees(
            Ant::Math::Vector3(0.0, 1.0, 0.0),
            15.0);

    Task4PropertyActor::s_OrdinarySetterCalls = 0;
    Task4PropertyActor::s_bThrowOrdinarySetter = true;
    stage("Bool", Ant::Reflection::PropertyValue::FromBool(false));
    stage("Int64", Ant::Reflection::PropertyValue::FromInt64(15));
    stage("UInt64", Ant::Reflection::PropertyValue::FromUInt64(30));
    stage("Float", Ant::Reflection::PropertyValue::FromFloat(4.5f));
    stage("Double", Ant::Reflection::PropertyValue::FromDouble(5.5));
    stage("String", Ant::Reflection::PropertyValue::FromString("prepared"));
    stage("Vector2", Ant::Reflection::PropertyValue::FromVector2(
        Ant::Math::Vector2(2.0, 3.0)));
    stage("Vector3", Ant::Reflection::PropertyValue::FromVector3(
        Ant::Math::Vector3(4.0, 5.0, 6.0)));
    stage("Quaternion", Ant::Reflection::PropertyValue::FromQuaternion(
        quaternion));
    stage("Transform", Ant::Reflection::PropertyValue::FromTransform(
        transform));
    stage("LinearColor", Ant::Reflection::PropertyValue::FromLinearColor(
        Ant::Math::LinearColor(0.8f, 0.7f, 0.6f, 1.0f)));
    stage("AssetReference", Ant::Reflection::PropertyValue::FromAssetReference(
        "asset://Prepared.asset"));
    stage("SceneObjectReference",
        Ant::Reflection::PropertyValue::FromSceneObjectReference(
            created.GetValue()));
    Task4PropertyActor::s_bThrowOrdinarySetter = false;

    const auto* candidate = dynamic_cast<const Task4PropertyActor*>(
        batch.ResolveActor(created.GetValue()));
    REQUIRE(candidate != nullptr);
    CHECK_FALSE(candidate->m_Bool);
    CHECK(candidate->m_Int64 == 15);
    CHECK(candidate->m_UInt64 == 30);
    CHECK(candidate->m_Float == 4.5f);
    CHECK(candidate->m_Double == 5.5);
    CHECK(candidate->m_String == "prepared");
    CHECK(Ant::Reflection::PropertyValue::FromVector2(candidate->m_Vector2)
        .IsSemanticallyEqual(Ant::Reflection::PropertyValue::FromVector2(
            Ant::Math::Vector2(2.0, 3.0))));
    CHECK(Ant::Reflection::PropertyValue::FromVector3(candidate->m_Vector3)
        .IsSemanticallyEqual(Ant::Reflection::PropertyValue::FromVector3(
            Ant::Math::Vector3(4.0, 5.0, 6.0))));
    CHECK(Ant::Reflection::PropertyValue::FromQuaternion(
        candidate->m_Quaternion).IsSemanticallyEqual(
            Ant::Reflection::PropertyValue::FromQuaternion(quaternion)));
    CHECK(Ant::Reflection::PropertyValue::FromTransform(candidate->m_Transform)
        .IsSemanticallyEqual(
            Ant::Reflection::PropertyValue::FromTransform(transform)));
    CHECK(candidate->m_AssetPath == "asset://Prepared.asset");
    CHECK(candidate->m_Reference == created.GetValue());
    CHECK(Task4PropertyActor::s_OrdinarySetterCalls == 0);
    CHECK(candidate->m_LocalRevision == 13);
    batch.Abort();
}

TEST_CASE(
    "Task4B property staging rejects invalid targets descriptors and validators with an exact strong guarantee",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][ValidationMatrix]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset staticReset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle liveHandle =
        world.SpawnActor<Task4PropertyActor>("retained-property-target");
    REQUIRE(liveHandle.IsValid());
    const Ant::Scene::Actor* const liveActor = world.ResolveActor(liveHandle);
    REQUIRE(liveActor != nullptr);
    const Ant::Scene::SceneObjectId liveId = liveActor->GetSceneObjectId();
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "Task4PropertyActor",
        .m_AuthoredName = "validation-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity = [&registry](std::string_view name)
    {
        const auto result = registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            name);
        REQUIRE(result.has_value());
        return *result;
    };
    const auto expectFailure = [&] (
        Ant::Scene::SceneObjectId targetId,
        Ant::Reflection::FrozenPropertyIdentity property,
        Ant::Reflection::PropertyValue value,
        Ant::Scene::WorldMutationError expected)
    {
        const Access::RecordingSnapshot before =
            Access::CaptureRecordingSnapshot(batch);
        const auto result = batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = targetId,
                .m_Property = std::move(property),
                .m_Value = std::move(value),
            });
        REQUIRE_FALSE(result.HasValue());
        CHECK(result.GetError() == expected);
        CHECK(Access::CaptureRecordingSnapshot(batch) == before);
    };

    SECTION("semantic no-op validates but neither applies nor publishes overlay")
    {
        Task4PropertyActor::s_DomainValidatorCalls = 0;
        Task4PropertyActor::s_ObjectValidatorCalls = 0;
        const Access::RecordingSnapshot before =
            Access::CaptureRecordingSnapshot(batch);
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = created.GetValue(),
                .m_Property = identity("Int64"),
                .m_Value = Ant::Reflection::PropertyValue::FromInt64(10),
            }).HasValue());
        CHECK(Access::CaptureRecordingSnapshot(batch) == before);
        CHECK(Task4PropertyActor::s_DomainValidatorCalls == 1);
        CHECK(Task4PropertyActor::s_ObjectValidatorCalls == 1);
    }

    SECTION("wrong value type pure-domain and object-aware rejection are distinct")
    {
        expectFailure(
            created.GetValue(),
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromString("wrong"),
            Ant::Scene::WorldMutationError::PropertyValidationFailed);

        Task4PropertyActor::s_DomainValidatorCalls = 0;
        Task4PropertyActor::s_ObjectValidatorCalls = 0;
        expectFailure(
            created.GetValue(),
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromInt64(-1),
            Ant::Scene::WorldMutationError::PropertyValidationFailed);
        CHECK(Task4PropertyActor::s_DomainValidatorCalls == 1);
        CHECK(Task4PropertyActor::s_ObjectValidatorCalls == 0);

        Task4PropertyActor::s_DomainValidatorCalls = 0;
        Task4PropertyActor::s_ObjectValidatorCalls = 0;
        expectFailure(
            created.GetValue(),
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromInt64(21),
            Ant::Scene::WorldMutationError::PropertyValidationFailed);
        CHECK(Task4PropertyActor::s_DomainValidatorCalls == 1);
        CHECK(Task4PropertyActor::s_ObjectValidatorCalls == 1);
    }

    SECTION("getter mismatch read-only and non-authored descriptors fail closed")
    {
        Task4PropertyActor::s_bGetterMismatchWrongType = true;
        expectFailure(
            created.GetValue(),
            identity("GetterMismatch"),
            Ant::Reflection::PropertyValue::FromInt64(2),
            Ant::Scene::WorldMutationError::PropertyValidationFailed);
        Task4PropertyActor::s_bGetterMismatchWrongType = false;
        expectFailure(
            created.GetValue(),
            identity("ReadOnlyAuthored"),
            Ant::Reflection::PropertyValue::FromInt64(2),
            Ant::Scene::WorldMutationError::PropertyNotStageable);
        expectFailure(
            created.GetValue(),
            identity("NonAuthored"),
            Ant::Reflection::PropertyValue::FromInt64(2),
            Ant::Scene::WorldMutationError::PropertyNotStageable);
    }

    SECTION("stale fingerprint retained foreign deleted and wrong-kind targets are rejected")
    {
        Ant::Reflection::TypeRegistry alternate =
            MakeFrozenRegistryWithTask4PropertyActor(true);
        const auto staleIdentity = alternate.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "Int64");
        REQUIRE(staleIdentity.has_value());
        expectFailure(
            created.GetValue(),
            *staleIdentity,
            Ant::Reflection::PropertyValue::FromInt64(11),
            Ant::Scene::WorldMutationError::PropertyIdentityMismatch);
        expectFailure(
            liveId,
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromInt64(11),
            Ant::Scene::WorldMutationError::TargetNotProvisional);

        Ant::Scene::World foreignWorld;
        const Ant::Scene::ActorHandle foreignHandle =
            foreignWorld.SpawnActor<Task4PropertyActor>("foreign");
        REQUIRE(foreignHandle.IsValid());
        const Ant::Scene::Actor* const foreignActor =
            foreignWorld.ResolveActor(foreignHandle);
        REQUIRE(foreignActor != nullptr);
        expectFailure(
            foreignActor->GetSceneObjectId(),
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromInt64(11),
            Ant::Scene::WorldMutationError::ObjectNotFound);

        auto component = batch.StageCreate(
            Ant::Scene::WorldMutationComponentCreate{
                .m_OwnerId = created.GetValue(),
                .m_ReflectedTypeName = "SceneComponent",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(component.HasValue());
        expectFailure(
            component.GetValue(),
            identity("Int64"),
            Ant::Reflection::PropertyValue::FromInt64(11),
            Ant::Scene::WorldMutationError::PropertyIdentityMismatch);

        REQUIRE(batch.StageDelete(component.GetValue()).HasValue());
        expectFailure(
            component.GetValue(),
            registry.ResolveFrozenPropertyIdentity(
                "ActorComponent",
                "Active").value(),
            Ant::Reflection::PropertyValue::FromBool(false),
            Ant::Scene::WorldMutationError::TargetNotProvisional);
    }

    SECTION("prepared conversion failure preserves an earlier staged value and ordinary throwing setter is bypassed")
    {
        Task4PropertyActor::s_bThrowOrdinarySetter = true;
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = created.GetValue(),
                .m_Property = identity("String"),
                .m_Value = Ant::Reflection::PropertyValue::FromString(
                    "prepared-bypasses-setter"),
            }).HasValue());
        CHECK(Task4PropertyActor::s_OrdinarySetterCalls == 0);
        const Access::RecordingSnapshot before =
            Access::CaptureRecordingSnapshot(batch);
        Task4PropertyActor::s_bThrowPreparedConverter = true;
        expectFailure(
            created.GetValue(),
            identity("ThrowingPrepare"),
            Ant::Reflection::PropertyValue::FromInt64(2),
            Ant::Scene::WorldMutationError::PropertyValidationFailed);
        CHECK(Access::CaptureRecordingSnapshot(batch) == before);
        const auto* candidate = dynamic_cast<const Task4PropertyActor*>(
            batch.ResolveActor(created.GetValue()));
        REQUIRE(candidate != nullptr);
        CHECK(candidate->m_String == "prepared-bypasses-setter");
        CHECK(Task4PropertyActor::s_OrdinarySetterCalls == 0);
        Task4PropertyActor::s_bThrowPreparedConverter = false;
        Task4PropertyActor::s_bThrowOrdinarySetter = false;
    }

    batch.Abort();
}

TEST_CASE(
    "Task4B final property validation rejects normalized getter and cross-field drift before reference capture",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][FinalValidation]")
{
    Task4PropertyStaticReset staticReset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revision = world.GetMutationRevision();
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "Task4PropertyActor",
        .m_AuthoredName = "final-validation-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto stage = [&] (
        std::string_view name,
        Ant::Reflection::PropertyValue value)
    {
        const auto identity = registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            name);
        REQUIRE(identity.has_value());
        const auto result = batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = created.GetValue(),
                .m_Property = *identity,
                .m_Value = std::move(value),
            });
        REQUIRE(result.HasValue());
    };

    SECTION("prepared branch normalization is detected")
    {
        stage("Normalized", Ant::Reflection::PropertyValue::FromInt64(5));
        const auto* candidate = dynamic_cast<const Task4PropertyActor*>(
            batch.ResolveActor(created.GetValue()));
        REQUIRE(candidate != nullptr);
        CHECK(candidate->m_Normalized == 6);
    }

    SECTION("getter type mismatch is rejected before the object validator")
    {
        stage("FinalGetter", Ant::Reflection::PropertyValue::FromInt64(2));
        Task4PropertyActor::s_FinalPassSequence = 0;
        Task4PropertyActor::s_FinalGetterOrder = 0;
        Task4PropertyActor::s_FinalValidatorOrder = 0;
        Task4PropertyActor::s_bFinalGetterWrongType = true;
    }

    SECTION("later writes invalidate an earlier cross-field constraint")
    {
        stage(
            "CrossFieldValue",
            Ant::Reflection::PropertyValue::FromInt64(90));
        stage(
            "CrossFieldLimit",
            Ant::Reflection::PropertyValue::FromInt64(50));
    }

    const auto prepared = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(prepared.HasValue());
    CHECK(prepared.GetError()
        == Ant::Scene::WorldMutationError::PropertyValidationFailed);
    CHECK(CaptureWorldFingerprint(world) == liveBefore);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(Task4PropertyActor::s_DestructionCount == 1);
    if (Task4PropertyActor::s_bFinalGetterWrongType)
    {
        CHECK(Task4PropertyActor::s_FinalGetterOrder == 1);
        CHECK(Task4PropertyActor::s_FinalValidatorOrder == 0);
    }
    auto retry = world.BeginMutationBatch();
    REQUIRE(retry.HasValue());
    retry.GetValue().Abort();
}

TEST_CASE(
    "Task4B blocks every current ordinary Scene authored setter while Recording but leaves derived handles transient",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][PhaseGate][Recording]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("phase-leaves");
    Ant::Scene::Actor* const actor = world.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);
    auto& scene = actor->AddComponent<Ant::Scene::SceneComponent>();
    auto& mesh = actor->AddComponent<Ant::Scene::StaticMeshComponent>();
    auto& camera = actor->AddComponent<Ant::Scene::CameraComponent>();
    auto& light = actor->AddComponent<
        Ant::Scene::DirectionalLightComponent>();
    actor->SetRootComponent(&scene);
    const std::string actorLabel = actor->GetDebugLabel();
    const Ant::Math::Transform sceneTransform = scene.GetRelativeTransform();
    const bool sceneActive = scene.IsActive();
    const Ant::Asset::AssetReference meshReference =
        mesh.GetStaticMeshReference();
    const Ant::Asset::AssetReference materialReference =
        mesh.GetMaterialReference();
    const Ant::Math::LinearColor materialColor = mesh.GetMaterialBaseColor();
    const double fieldOfView = camera.GetFieldOfViewYDegrees();
    const double aspect = camera.GetAspectRatio();
    const double nearClip = camera.GetNearClipPlane();
    const double farClip = camera.GetFarClipPlane();
    const bool lightEnabled = light.IsLightEnabled();
    const Ant::Math::LinearColor lightColor = light.GetLightColor();
    const float intensity = light.GetIntensity();
    const std::uint64_t worldRevision = world.GetMutationRevision();
    const std::uint64_t materialRevision = mesh.GetMaterialRevision();
    const auto newMesh = Ant::Asset::AssetReference::Parse(
        "asset://Meshes/Blocked.antmesh");
    const auto newMaterial = Ant::Asset::AssetReference::Parse(
        "asset://Materials/Blocked.antmaterial");
    REQUIRE(newMesh.HasValue());
    REQUIRE(newMaterial.HasValue());

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    actor->SetDebugLabel("blocked-label");
    scene.SetActive(!sceneActive);
    Ant::Math::Transform changedTransform = sceneTransform;
    changedTransform.SetTranslation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    scene.SetRelativeTransform(changedTransform);
    scene.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0));
    actor->SetActorTransform(changedTransform);
    actor->SetActorLocation(Ant::Math::Vector3(7.0, 8.0, 9.0));
    mesh.SetStaticMeshReference(newMesh.GetValue());
    mesh.SetMaterialReference(newMaterial.GetValue());
    mesh.SetMaterialBaseColor(Ant::Math::LinearColor(
        0.9f, 0.8f, 0.7f, 1.0f));
    camera.SetPerspective(75.0, 1.5, 0.25, 500.0);
    light.SetLightEnabled(!lightEnabled);
    light.SetLightColor(Ant::Math::LinearColor(0.4f, 0.5f, 0.6f, 1.0f));
    light.SetIntensity(intensity + 1.0f);
    const Ant::Reflection::TypeInfo* const actorType =
        registry.FindType("Actor");
    REQUIRE(actorType != nullptr);
    const Ant::Reflection::PropertyInfo* const labelProperty =
        actorType->FindProperty("DebugLabel");
    REQUIRE(labelProperty != nullptr);
    REQUIRE(labelProperty->SetValue(
        actor,
        Ant::Reflection::PropertyValue::FromString(
            "blocked-reflected-label")).m_bSuccess);

    CHECK(actor->GetDebugLabel() == actorLabel);
    CHECK(scene.IsActive() == sceneActive);
    CHECK(scene.GetRelativeTransform().IsNearlyEqual(sceneTransform));
    CHECK(mesh.GetStaticMeshReference() == meshReference);
    CHECK(mesh.GetMaterialReference() == materialReference);
    CHECK(mesh.GetMaterialBaseColor().IsNearlyEqual(materialColor));
    CHECK(camera.GetFieldOfViewYDegrees() == fieldOfView);
    CHECK(camera.GetAspectRatio() == aspect);
    CHECK(camera.GetNearClipPlane() == nearClip);
    CHECK(camera.GetFarClipPlane() == farClip);
    CHECK(light.IsLightEnabled() == lightEnabled);
    CHECK(light.GetLightColor().IsNearlyEqual(lightColor));
    CHECK(light.GetIntensity() == intensity);
    CHECK(world.GetMutationRevision() == worldRevision);

    mesh.SetLoadedMaterialHandle(Ant::Asset::AssetHandle(3, 7));
    CHECK(mesh.GetLoadedMaterialHandle() == Ant::Asset::AssetHandle(3, 7));
    CHECK(mesh.GetMaterialRevision() == materialRevision + 1);
    CHECK(world.GetMutationRevision() == worldRevision);
    batch.Abort();
}

TEST_CASE(
    "Task4B authored setters stay blocked through Preparing Prepared and Committing then recover after publication",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][PhaseGate][Publication]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle liveHandle = world.SpawnActor("phase-live");
    Ant::Scene::Actor* const live = world.ResolveActor(liveHandle);
    REQUIRE(live != nullptr);
    AuthoredSetterPhaseProbe probe{
        .m_Live = live,
        .m_LiveBaseline = live->GetDebugLabel(),
    };
    AuthoredSetterPhaseReferenceSource referenceSource(probe);
    auto begin = world.BeginMutationBatch(&referenceSource);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "phase-candidate",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    probe.m_Candidate = Ant::Scene::WorldMutationBatchTestAccess::
        ResolveMutableActor(batch, created.GetValue());
    REQUIRE(probe.m_Candidate != nullptr);
    probe.m_CandidateBaseline = probe.m_Candidate->GetDebugLabel();

    probe.Attempt();
    CHECK_FALSE(probe.m_bChanged);
    REQUIRE(batch.SetExternalPublicationHook(
        Ant::Scene::WorldMutationExternalPublicationHook{
            .m_Context = &probe,
            .m_ValidateExpected = &ValidateAuthoredSetterPhase,
            .m_Publish = &PublishAuthoredSetterPhase,
            .m_Rollback = &RollbackAuthoredSetterPhase,
        }).HasValue());
    auto prepared = std::move(batch).PrepareCommit();
    REQUIRE(prepared.HasValue());
    CHECK(probe.m_CaptureCount == 1);
    CHECK_FALSE(probe.m_bChanged);

    probe.Attempt();
    CHECK_FALSE(probe.m_bChanged);
    const auto committed = world.CommitPreparedMutation(
        std::move(prepared.GetValue()));
    REQUIRE(committed.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(probe.m_ValidateCount == 2);
    CHECK(probe.m_PublishCount == 1);
    CHECK(probe.m_RollbackCount == 0);
    CHECK_FALSE(probe.m_bChanged);
    CHECK(live->GetDebugLabel() == probe.m_LiveBaseline);
    CHECK(probe.m_Candidate->GetDebugLabel() == probe.m_CandidateBaseline);

    live->SetDebugLabel("live-recovered");
    probe.m_Candidate->SetDebugLabel("candidate-recovered");
    CHECK(live->GetDebugLabel() == "live-recovered");
    CHECK(probe.m_Candidate->GetDebugLabel() == "candidate-recovered");
}

TEST_CASE(
    "Task4B candidate destruction keeps ordinary live setters blocked until Abort releases the exact gate",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][PhaseGate][Abort]")
{
    Task4PropertyStaticReset staticReset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle liveHandle = world.SpawnActor("abort-live");
    Ant::Scene::Actor* const live = world.ResolveActor(liveHandle);
    REQUIRE(live != nullptr);
    const std::string baseline = live->GetDebugLabel();
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "Task4PropertyActor",
        .m_AuthoredName = "abort-candidate",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    }).HasValue());
    Task4PropertyActor::s_DestructionSetterProbe = live;
    Task4PropertyActor::s_DestructionSetterBaseline = baseline;

    batch.Abort();

    CHECK(Task4PropertyActor::s_DestructionSetterAttemptCount == 1);
    CHECK_FALSE(Task4PropertyActor::s_bDestructionSetterChanged);
    CHECK(live->GetDebugLabel() == baseline);
    Task4PropertyActor::s_DestructionSetterProbe = nullptr;
    live->SetDebugLabel("abort-recovered");
    CHECK(live->GetDebugLabel() == "abort-recovered");
}

TEST_CASE(
    "Task4B authored setters fail closed in lifecycle activation retirement and compensation callbacks",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][PhaseGate][Lifecycle]")
{
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTransactionalMutationActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<LegacyThrowMutationActor>(
        "LegacyThrowMutationActor",
        &MakeLegacyThrowMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    MutationLifecycleState lifecycle{
        .m_World = &world,
    };
    g_MutationLifecycleState = &lifecycle;

    SECTION("activation failure and transactional compensation")
    {
        world.BeginPlay();
        const Ant::Scene::ActorHandle probeHandle =
            world.SpawnActor("compensation-setter-probe");
        lifecycle.m_SetterProbe = world.ResolveActor(probeHandle);
        REQUIRE(lifecycle.m_SetterProbe != nullptr);
        lifecycle.m_SetterProbeBaseline =
            lifecycle.m_SetterProbe->GetDebugLabel();
        lifecycle.m_bThrowOnBegin = true;
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "TransactionalMutationActor",
            .m_AuthoredName = "failing-activation",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        }).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE(prepared.HasValue());
        CHECK(lifecycle.m_PrepareCount == 1);
        CHECK_FALSE(lifecycle.m_bSetterProbeChanged);

        const auto result = world.CommitPreparedMutation(
            std::move(prepared.GetValue()));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::
                PublicationFailedRolledBack);
        CHECK(lifecycle.m_ArmCount == 1);
        CHECK(lifecycle.m_CompensateCount == 1);
        CHECK(lifecycle.m_ValidateCount == 1);
        CHECK(lifecycle.m_SetterProbeAttemptCount >= 4);
        CHECK_FALSE(lifecycle.m_bSetterProbeChanged);
        CHECK(lifecycle.m_SetterProbe->GetDebugLabel()
            == lifecycle.m_SetterProbeBaseline);
        lifecycle.m_SetterProbe->SetDebugLabel("compensation-recovered");
        CHECK(lifecycle.m_SetterProbe->GetDebugLabel()
            == "compensation-recovered");
    }

    SECTION("retirement callback")
    {
        const Ant::Scene::SceneObjectId retiringId = MakeSceneObjectId();
        REQUIRE(world.SpawnActorByTypeWithId(
            "TransactionalMutationActor",
            "retiring-actor",
            retiringId).IsValid());
        world.BeginPlay();
        const Ant::Scene::ActorHandle probeHandle =
            world.SpawnActor("retirement-setter-probe");
        lifecycle.m_SetterProbe = world.ResolveActor(probeHandle);
        REQUIRE(lifecycle.m_SetterProbe != nullptr);
        lifecycle.m_SetterProbeBaseline =
            lifecycle.m_SetterProbe->GetDebugLabel();
        lifecycle.m_SetterProbeAttemptCount = 0;
        lifecycle.m_bSetterProbeChanged = false;
        lifecycle.m_PrepareCount = 0;
        lifecycle.m_ArmCount = 0;
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageDelete(retiringId).HasValue());
        auto prepared = std::move(batch).PrepareCommit();
        REQUIRE(prepared.HasValue());
        CHECK(lifecycle.m_PrepareCount == 1);
        const auto result = world.CommitPreparedMutation(
            std::move(prepared.GetValue()));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::Published);
        CHECK(lifecycle.m_ArmCount == 1);
        CHECK(lifecycle.m_SetterProbeAttemptCount >= 3);
        CHECK_FALSE(lifecycle.m_bSetterProbeChanged);
        CHECK(lifecycle.m_SetterProbe->GetDebugLabel()
            == lifecycle.m_SetterProbeBaseline);
        lifecycle.m_SetterProbe->SetDebugLabel("retirement-recovered");
        CHECK(lifecycle.m_SetterProbe->GetDebugLabel()
            == "retirement-recovered");
    }
}

namespace
{
    struct NestedPreparedPropertyAttempt final
    {
        Ant::Scene::Actor* m_Target = nullptr;
        Ant::Reflection::PreparedPropertyWrite* m_Nested = nullptr;
        std::string m_ValueObservedAfterDirectAttempt;
        bool m_bInvoked = false;
        bool m_bNestedApplied = true;
    };

    void AttemptNestedPreparedPropertyMutation(void* context) noexcept
    {
        auto& attempt = *static_cast<NestedPreparedPropertyAttempt*>(context);
        attempt.m_bInvoked = true;
        attempt.m_Target->SetDebugLabel("nested-direct");
        attempt.m_ValueObservedAfterDirectAttempt =
            attempt.m_Target->GetDebugLabel();
        attempt.m_bNestedApplied = std::move(*attempt.m_Nested).Apply();
    }
}

TEST_CASE(
    "Task4B prepared property authorization is sole-claim and non-reentrant",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Authorization]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "prepared-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());

    auto outer = Access::PrepareAuthoredPropertyWriteForTest(
        batch,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("outer"),
        });
    auto nested = Access::PrepareAuthoredPropertyWriteForTest(
        batch,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("nested"),
        });
    REQUIRE(outer.HasValue());
    REQUIRE(nested.HasValue());
    Ant::Reflection::PreparedPropertyWrite nestedToken =
        std::move(nested.GetValue());
    auto* const candidate = Access::ResolveMutableActor(
        batch,
        created.GetValue());
    REQUIRE(candidate != nullptr);
    const std::string original = candidate->GetDebugLabel();
    NestedPreparedPropertyAttempt attempt{
        .m_Target = candidate,
        .m_Nested = &nestedToken,
    };
    REQUIRE(Access::TryArmPreparedPropertyClaimCallbackForTest(
        &AttemptNestedPreparedPropertyMutation,
        &attempt));

    CHECK(Access::ApplyPreparedPropertyWriteForTest(
        batch,
        created.GetValue(),
        *identity,
        std::move(outer.GetValue())));
    CHECK(attempt.m_bInvoked);
    CHECK_FALSE(attempt.m_bNestedApplied);
    CHECK(attempt.m_ValueObservedAfterDirectAttempt == original);
    CHECK(candidate->GetDebugLabel() == "outer");
    CHECK_FALSE(Access::ClearPreparedPropertyClaimCallbackForTest());
    batch.Abort();
}

TEST_CASE(
    "Task4B denied stale prepared token never dereferences its destroyed target",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Authorization][Stale]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    auto created = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "stale-target",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(created.HasValue());
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());
    auto prepared = Access::PrepareAuthoredPropertyWriteForTest(
        batch,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = created.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("stale"),
        });
    REQUIRE(prepared.HasValue());
    const Ant::Scene::Actor* const staleAddress =
        batch.ResolveActor(created.GetValue());
    REQUIRE(staleAddress != nullptr);
    batch.Abort();
    CHECK(CatalogTestActor::s_DestructionCount > 0);

    CHECK_FALSE(std::move(prepared.GetValue()).Apply());
    CHECK(staleAddress != nullptr); // address identity only; never dereferenced
}

TEST_CASE(
    "Task4B prepared property tokens reject live targets cross-World scopes and reuse after consumption",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Authorization][Matrix]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());
    const Ant::Reflection::TypeInfo* const actorType =
        registry.FindType("Actor");
    REQUIRE(actorType != nullptr);
    const Ant::Reflection::PropertyInfo* const property =
        actorType->FindProperty("DebugLabel");
    REQUIRE(property != nullptr);

    Ant::Scene::World worldA;
    Ant::Scene::World worldB;
    worldA.SetTypeRegistry(&registry);
    worldB.SetTypeRegistry(&registry);
    REQUIRE(worldA.SetActorTypeCatalog(&catalog));
    REQUIRE(worldB.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle liveHandle =
        worldA.SpawnActor<CatalogTestActor>("live-token-target");
    Ant::Scene::Actor* const live = worldA.ResolveActor(liveHandle);
    REQUIRE(live != nullptr);
    const std::string liveBaseline = live->GetDebugLabel();
    auto livePrepared = property->PrepareStagedWrite(
        live,
        *identity,
        Ant::Reflection::PropertyValue::FromString("forbidden-live"));
    REQUIRE(livePrepared.HasValue());
    CHECK_FALSE(std::move(livePrepared.GetValue()).Apply());
    CHECK(live->GetDebugLabel() == liveBaseline);

    auto beginA = worldA.BeginMutationBatch();
    auto beginB = worldB.BeginMutationBatch();
    REQUIRE(beginA.HasValue());
    REQUIRE(beginB.HasValue());
    Ant::Scene::WorldMutationBatch batchA = std::move(beginA.GetValue());
    Ant::Scene::WorldMutationBatch batchB = std::move(beginB.GetValue());
    auto idA = batchA.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "candidate-A",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    auto idB = batchB.StageCreate(Ant::Scene::WorldMutationActorCreate{
        .m_ReflectedTypeName = "CatalogTestActor",
        .m_AuthoredName = "candidate-B",
        .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
    });
    REQUIRE(idA.HasValue());
    REQUIRE(idB.HasValue());
    auto preparedA = Access::PrepareAuthoredPropertyWriteForTest(
        batchA,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = idA.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("write-A"),
        });
    auto preparedB = Access::PrepareAuthoredPropertyWriteForTest(
        batchB,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = idB.GetValue(),
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString("write-B"),
        });
    REQUIRE(preparedA.HasValue());
    REQUIRE(preparedB.HasValue());
    Ant::Reflection::PreparedPropertyWrite tokenA =
        std::move(preparedA.GetValue());
    Ant::Reflection::PreparedPropertyWrite tokenB =
        std::move(preparedB.GetValue());
    Ant::Scene::Actor* const candidateA = Access::ResolveMutableActor(
        batchA,
        idA.GetValue());
    Ant::Scene::Actor* const candidateB = Access::ResolveMutableActor(
        batchB,
        idB.GetValue());
    REQUIRE(candidateA != nullptr);
    REQUIRE(candidateB != nullptr);
    const std::string baselineA = candidateA->GetDebugLabel();
    const std::string baselineB = candidateB->GetDebugLabel();
    const std::uint64_t revisionA = worldA.GetMutationRevision();
    const std::uint64_t revisionB = worldB.GetMutationRevision();

    CHECK_FALSE(Access::ApplyPreparedPropertyWriteForTest(
        batchB,
        idB.GetValue(),
        *identity,
        std::move(tokenA)));
    CHECK(candidateA->GetDebugLabel() == baselineA);
    CHECK(candidateB->GetDebugLabel() == baselineB);
    CHECK_FALSE(Access::ApplyPreparedPropertyWriteForTest(
        batchA,
        idA.GetValue(),
        *identity,
        std::move(tokenA)));
    CHECK(Access::ApplyPreparedPropertyWriteForTest(
        batchB,
        idB.GetValue(),
        *identity,
        std::move(tokenB)));
    CHECK(candidateB->GetDebugLabel() == "write-B");
    CHECK_FALSE(std::move(tokenB).Apply());
    CHECK(worldA.GetMutationRevision() == revisionA);
    CHECK(worldB.GetMutationRevision() == revisionB);
    batchA.Abort();
    batchB.Abort();
}

TEST_CASE(
    "Task4B prepared property authorization rejects a same-address successor with a new batch identity",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Authorization][ABA]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const auto identity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(identity.has_value());
    const Ant::Scene::SceneObjectId reusedId = MakeSceneObjectId();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto firstBegin = world.BeginMutationBatch(&source);
    REQUIRE(firstBegin.HasValue());
    Ant::Scene::WorldMutationBatch first = std::move(firstBegin.GetValue());
    auto firstCreated = first.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "first-address-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                reusedId),
        });
    REQUIRE(firstCreated.HasValue());
    auto stalePrepared = Access::PrepareAuthoredPropertyWriteForTest(
        first,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = reusedId,
            .m_Property = *identity,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "stale-write"),
        });
    REQUIRE(stalePrepared.HasValue());
    Ant::Reflection::PreparedPropertyWrite staleToken =
        std::move(stalePrepared.GetValue());
    const Ant::Scene::Actor* const staleAddress = first.ResolveActor(reusedId);
    REQUIRE(staleAddress != nullptr);
    auto firstPreparedResult = std::move(first).PrepareCommit();
    REQUIRE(firstPreparedResult.HasValue());
    void* const retainedStorage =
        Access::RetainPreparedActorStorageForReuseForTest(
            firstPreparedResult.GetValue(),
            reusedId,
            &DestroyTask4PropertyActorForStorageReuse);
    REQUIRE(retainedStorage == staleAddress);
    {
        Ant::Scene::PreparedWorldMutation releaseFirstGate =
            std::move(firstPreparedResult.GetValue());
    }
    try
    {
        g_Task4PropertyActorFactoryStash =
            Ant::UniquePtr<Task4PropertyActor>(
                new (retainedStorage) Task4PropertyActor(
                    "same-address-successor"));
    }
    catch (...)
    {
        Ant::Memory::Free(retainedStorage);
        throw;
    }
    REQUIRE(g_Task4PropertyActorFactoryStash.Get() == retainedStorage);

    auto secondBegin = world.BeginMutationBatch();
    REQUIRE(secondBegin.HasValue());
    Ant::Scene::WorldMutationBatch second = std::move(secondBegin.GetValue());
    auto secondCreated = second.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "same-address-successor",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                reusedId),
        });
    REQUIRE(secondCreated.HasValue());
    Ant::Scene::Actor* const successor = Access::ResolveMutableActor(
        second,
        reusedId);
    REQUIRE(successor != nullptr);
    REQUIRE(static_cast<const void*>(successor)
        == static_cast<const void*>(staleAddress));
    const std::string successorBaseline = successor->GetDebugLabel();

    CHECK_FALSE(Access::ApplyPreparedPropertyWriteForTest(
        second,
        reusedId,
        *identity,
        std::move(staleToken)));
    CHECK(successor->GetDebugLabel() == successorBaseline);
    second.Abort();
}

TEST_CASE(
    "Task4B final property validation requires canonical runtime name and TypeId provenance",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;

    SECTION("Actor runtime cannot masquerade as a valid base registry entry")
    {
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        const auto actor = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "CatalogTestActor",
                .m_AuthoredName = "actor-provenance",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(actor.HasValue());
        const auto property = registry.ResolveFrozenPropertyIdentity(
            "Actor",
            "DebugLabel");
        REQUIRE(property.has_value());
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = actor.GetValue(),
                .m_Property = *property,
                .m_Value = Ant::Reflection::PropertyValue::FromString(
                    "configured"),
            }).HasValue());
        REQUIRE(Access::OverrideProvisionalReflectedTypeNameForTest(
            batch,
            actor.GetValue(),
            "Actor"));

        const auto prepared = std::move(batch).PrepareCommit();

        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::PropertyIdentityMismatch);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(Access::GetActiveGeneration(world) == 0);
    }

    SECTION("Component runtime cannot masquerade as another valid component entry")
    {
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenRegistryWithCatalogTestActor();
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        const auto actor = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "CatalogTestActor",
                .m_AuthoredName = "component-provenance",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(actor.HasValue());
        const auto component = batch.StageCreate(
            Ant::Scene::WorldMutationComponentCreate{
                .m_OwnerId = actor.GetValue(),
                .m_ReflectedTypeName = "StaticMeshComponent",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(component.HasValue());
        REQUIRE(batch.SetRoot(
            actor.GetValue(),
            component.GetValue()).HasValue());
        const auto property = registry.ResolveFrozenPropertyIdentity(
            "ActorComponent",
            "Active");
        REQUIRE(property.has_value());
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = component.GetValue(),
                .m_Property = *property,
                .m_Value = Ant::Reflection::PropertyValue::FromBool(false),
            }).HasValue());
        REQUIRE(Access::OverrideProvisionalReflectedTypeNameForTest(
            batch,
            component.GetValue(),
            "SceneComponent"));

        const auto prepared = std::move(batch).PrepareCommit();

        REQUIRE_FALSE(prepared.HasValue());
        CHECK(prepared.GetError()
            == Ant::Scene::WorldMutationError::PropertyIdentityMismatch);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(Access::GetActiveGeneration(world) == 0);
    }
}

TEST_CASE(
    "Task4B property overlay Ant allocation failure preserves the exact staged candidate",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Allocation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithCatalogTestActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto actor = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "CatalogTestActor",
            .m_AuthoredName = "overlay-allocation",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(actor.HasValue());
    const auto property = registry.ResolveFrozenPropertyIdentity(
        "Actor",
        "DebugLabel");
    REQUIRE(property.has_value());
    const auto stage = [&batch, &actor, &property](std::string value)
    {
        return batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = actor.GetValue(),
                .m_Property = *property,
                .m_Value = Ant::Reflection::PropertyValue::FromString(
                    std::move(value)),
            });
    };

    const std::size_t initialLiveBytes = Ant::Memory::GetStats().m_LiveBytes;
    const Access::RecordingSnapshot initial =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(Access::FailNextPropertyOverlayAllocationForTest());
    const auto initialFailure = stage("first-failure");
    REQUIRE_FALSE(initialFailure.HasValue());
    CHECK(initialFailure.GetError()
        == Ant::Scene::WorldMutationError::AllocationFailed);
    CHECK_FALSE(Access::ClearPropertyOverlayAllocationFailureForTest());
    CHECK(Access::CaptureRecordingSnapshot(batch) == initial);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == initialLiveBytes);

    REQUIRE(stage("first-success").HasValue());
    const Access::RecordingSnapshot first =
        Access::CaptureRecordingSnapshot(batch);
    const std::size_t firstLiveBytes = Ant::Memory::GetStats().m_LiveBytes;
    const Ant::Scene::Actor* const candidate =
        batch.ResolveActor(actor.GetValue());
    REQUIRE(candidate != nullptr);
    REQUIRE(candidate->GetDebugLabel() == "first-success");
    REQUIRE(Access::FailNextPropertyOverlayAllocationForTest());
    const auto coalescingFailure = stage("coalescing-failure");
    REQUIRE_FALSE(coalescingFailure.HasValue());
    CHECK(coalescingFailure.GetError()
        == Ant::Scene::WorldMutationError::AllocationFailed);
    CHECK_FALSE(Access::ClearPropertyOverlayAllocationFailureForTest());
    CHECK(Access::CaptureRecordingSnapshot(batch) == first);
    CHECK(candidate->GetDebugLabel() == "first-success");
    CHECK(Ant::Memory::GetStats().m_LiveBytes == firstLiveBytes);
    batch.Abort();
}

TEST_CASE(
    "Task4B final property validation executes callbacks from the exact captured twin registry",
    "[Scene][Authoring][MutationBatch][Task4B][PropertyStage][Provenance][CapturedRegistry]")
{
    TwinRegistryCallbackState callbacksA;
    TwinRegistryCallbackState callbacksB;
    Ant::Reflection::TypeRegistry registryA =
        MakeFrozenTwinCallbackRegistry(callbacksA);
    Ant::Reflection::TypeRegistry registryB =
        MakeFrozenTwinCallbackRegistry(callbacksB);
    REQUIRE(registryA.GetSchemaFingerprint()
        == registryB.GetSchemaFingerprint());
    REQUIRE(registryA.FindType("CatalogTestActor")->GetSchemaFingerprint()
        == registryB.FindType("CatalogTestActor")->GetSchemaFingerprint());
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registryA).m_bSuccess);
    REQUIRE(catalog.IsCompatibleWith(registryB));
    Ant::Scene::World world;
    world.SetTypeRegistry(&registryA);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto actor = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "CatalogTestActor",
            .m_AuthoredName = "captured-twin",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(actor.HasValue());
    CHECK(callbacksA.m_GetterCalls == 1);
    CHECK(callbacksA.m_ValidatorCalls == 0);
    CHECK(callbacksB.m_GetterCalls == 0);
    CHECK(callbacksB.m_ValidatorCalls == 0);
    callbacksA = {};
    callbacksB = {};
    const auto property = registryA.ResolveFrozenPropertyIdentity(
        "CatalogTestActor",
        "TwinLabel");
    REQUIRE(property.has_value());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = actor.GetValue(),
            .m_Property = *property,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "captured-A"),
        }).HasValue());
    CHECK(callbacksA.m_GetterCalls == 1);
    CHECK(callbacksA.m_ValidatorCalls == 1);
    CHECK(callbacksB.m_GetterCalls == 0);
    CHECK(callbacksB.m_ValidatorCalls == 0);

    auto prepared = std::move(batch).PrepareCommit();

    REQUIRE(prepared.HasValue());
    CHECK(callbacksA.m_GetterCalls == 2);
    CHECK(callbacksA.m_ValidatorCalls == 2);
    CHECK(callbacksB.m_GetterCalls == 0);
    CHECK(callbacksB.m_ValidatorCalls == 0);
}

TEST_CASE(
    "Reflected mutation reference source enumerates every projected descriptor deterministically",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Capture]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    STATIC_REQUIRE(std::is_move_constructible_v<
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner>);
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    auto preparedResult = [&]()
    {
        Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        const auto owner = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "Task4PropertyActor",
                .m_AuthoredName = "reference-owner",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        const auto target = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "Task4PropertyActor",
                .m_AuthoredName = "reference-target",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(owner.HasValue());
        REQUIRE(target.HasValue());
        const auto property = registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "SceneObjectReference");
        REQUIRE(property.has_value());
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = owner.GetValue(),
                .m_Property = *property,
                .m_Value = Ant::Reflection::PropertyValue::
                    FromSceneObjectReference(target.GetValue()),
            }).HasValue());
        return std::move(batch).PrepareCommit();
    }();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    REQUIRE(facts.size() == 2);
    CHECK(facts[0].m_OwnerId != facts[1].m_OwnerId);
    CHECK(facts[0].m_DeclaringTypeName == "Task4PropertyActor");
    CHECK(facts[0].m_PropertyPath == "SceneObjectReference");
    CHECK(facts[0].m_TargetId == facts[1].m_OwnerId);
    CHECK(facts[0].m_ExpectedTargetKind
        == Ant::Scene::SceneObjectKind::Actor);
    CHECK(facts[0].m_ExpectedTargetType
        == Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
    CHECK(facts[0].m_Policy
        == Ant::Scene::WorldMutationReferencePolicy::Optional);
    CHECK(facts[0].m_Context != nullptr);
    CHECK(facts[0].m_bHasValidator);
    CHECK(facts[0].m_bHasPatch);
    CHECK_FALSE(facts[1].m_TargetId.IsValid());
    CHECK(facts[1].m_Context != nullptr);
    CHECK(facts[1].m_Context != facts[0].m_Context);
    CHECK(facts[1].m_bHasValidator);
    CHECK_FALSE(facts[1].m_bHasPatch);
    CHECK(Access::GetReflectedContextCount(contexts) == 2);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 2);

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner movedContexts(
        std::move(contexts));
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    CHECK(Access::GetReflectedContextCount(movedContexts) == 2);
    CHECK(Access::CapturePreparedReferenceFacts(prepared) == facts);

    Ant::Scene::World failureWorld;
    failureWorld.SetTypeRegistry(&registry);
    REQUIRE(failureWorld.SetActorTypeCatalog(&catalog));
    const std::size_t contextCheckpoint =
        Access::GetReflectedContextCount(movedContexts);
    Task4PropertyActor::s_bReferenceCaptureFails = true;
    Ant::Scene::ReflectedWorldMutationReferenceSource failureSource(
        movedContexts);
    auto failureBegin = failureWorld.BeginMutationBatch(&failureSource);
    REQUIRE(failureBegin.HasValue());
    Ant::Scene::WorldMutationBatch failureBatch =
        std::move(failureBegin.GetValue());
    REQUIRE(failureBatch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "failed-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        }).HasValue());
    auto failed = std::move(failureBatch).PrepareCommit();
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    CHECK(Access::GetReflectedContextCount(movedContexts)
        == contextCheckpoint);
    CHECK(Access::GetActiveGeneration(failureWorld) == 0);

    Task4PropertyActor::s_bReferenceCaptureFails = false;
    const Ant::Scene::WorldMutationCommitResult committed =
        world.CommitPreparedMutation(std::move(prepared));
    CHECK(committed.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 6);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);

    SECTION("retained Component owner uses the private mutable binding")
    {
        Task4ReferenceComponent::s_CaptureCount = 0;
        Task4ReferenceComponent::s_ValidateCount = 0;
        Task4ReferenceComponent::s_ApplyCount = 0;
        Task4ReferenceComponent::s_RestoreCount = 0;
        Ant::Reflection::TypeRegistry componentRegistry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(componentRegistry)
            .m_bSuccess);
        REQUIRE(RegisterTask4ReferenceComponent(componentRegistry)
            .m_bSuccess);
        REQUIRE(componentRegistry.Freeze().m_bSuccess);
        Ant::Scene::ActorTypeCatalog componentCatalog;
        REQUIRE(componentCatalog.Freeze(componentRegistry).m_bSuccess);
        Ant::Scene::World componentWorld;
        componentWorld.SetTypeRegistry(&componentRegistry);
        REQUIRE(componentWorld.SetActorTypeCatalog(&componentCatalog));
        const Ant::Scene::ActorHandle componentOwnerHandle =
            componentWorld.SpawnActor("component-reference-owner");
        const Ant::Scene::ActorHandle componentTargetHandle =
            componentWorld.SpawnActor("component-reference-target");
        const Ant::Scene::ActorHandle unrelatedHandle =
            componentWorld.SpawnActor("component-reference-change");
        Ant::Scene::Actor* const componentOwner =
            componentWorld.ResolveActor(componentOwnerHandle);
        Ant::Scene::Actor* const componentTarget =
            componentWorld.ResolveActor(componentTargetHandle);
        Ant::Scene::Actor* const unrelated =
            componentWorld.ResolveActor(unrelatedHandle);
        REQUIRE(componentOwner != nullptr);
        REQUIRE(componentTarget != nullptr);
        REQUIRE(unrelated != nullptr);
        Task4ReferenceComponent& component =
            componentOwner->AddComponent<Task4ReferenceComponent>();
        component.m_Reference = componentTarget->GetSceneObjectId();

        Ant::Scene::ReflectedWorldMutationReferenceContextOwner
            componentContexts;
        Ant::Scene::ReflectedWorldMutationReferenceSource componentSource(
            componentContexts);
        auto componentBegin =
            componentWorld.BeginMutationBatch(&componentSource);
        REQUIRE(componentBegin.HasValue());
        Ant::Scene::WorldMutationBatch componentBatch =
            std::move(componentBegin.GetValue());
        REQUIRE(componentBatch.StageDelete(
            unrelated->GetSceneObjectId()).HasValue());
        auto componentPreparedResult =
            std::move(componentBatch).PrepareCommit();
        REQUIRE(componentPreparedResult.HasValue());
        Ant::Scene::PreparedWorldMutation componentPrepared =
            std::move(componentPreparedResult.GetValue());
        const auto componentFacts =
            Access::CapturePreparedReferenceFacts(componentPrepared);
        REQUIRE(componentFacts.size() == 1);
        CHECK(componentFacts[0].m_OwnerId
            == component.GetSceneObjectId());
        CHECK(componentFacts[0].m_TargetId
            == componentTarget->GetSceneObjectId());
        CHECK(componentFacts[0].m_DeclaringTypeName
            == "Task4ReferenceComponent");
        CHECK(Task4ReferenceComponent::s_CaptureCount == 1);
        CHECK(Task4ReferenceComponent::s_ValidateCount == 1);
        CHECK(Task4ReferenceComponent::s_ApplyCount == 0);
        CHECK(Task4ReferenceComponent::s_RestoreCount == 0);
    }
}

TEST_CASE(
    "Reflected mutation reference source orders retained and provisional Actor and Component owners",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Capture]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenOrderedReferenceRegistry();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<OrderedReferenceDerivedActor>(
        "OrderedReferenceDerivedActor",
        &MakeOrderedReferenceDerivedActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::SceneObjectId targetId = MakeSceneObjectId();
    const Ant::Scene::ActorHandle retainedHandle =
        world.SpawnActor<OrderedReferenceDerivedActor>(
            "ordered-retained-owner");
    auto* const retained = static_cast<OrderedReferenceDerivedActor*>(
        world.ResolveActor(retainedHandle));
    REQUIRE(retained != nullptr);
    retained->m_BaseReference = targetId;
    retained->m_DerivedReference = targetId;

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto provisionalOwner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "OrderedReferenceDerivedActor",
            .m_AuthoredName = "ordered-provisional-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    const auto target = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "OrderedReferenceDerivedActor",
            .m_AuthoredName = "ordered-provisional-target",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(targetId),
        });
    REQUIRE(provisionalOwner.HasValue());
    REQUIRE(target.HasValue());
    const auto baseIdentity = registry.ResolveFrozenPropertyIdentity(
        "OrderedReferenceBaseActor",
        "BaseReference");
    const auto derivedIdentity = registry.ResolveFrozenPropertyIdentity(
        "OrderedReferenceDerivedActor",
        "DerivedReference");
    const auto componentIdentity = registry.ResolveFrozenPropertyIdentity(
        "OrderedReferenceComponent",
        "ComponentReference");
    REQUIRE(baseIdentity.has_value());
    REQUIRE(derivedIdentity.has_value());
    REQUIRE(componentIdentity.has_value());
    const auto stageActorReference = [&] (
        Ant::Scene::SceneObjectId ownerId,
        const Ant::Reflection::FrozenPropertyIdentity& identity)
    {
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = ownerId,
                .m_Property = identity,
                .m_Value = Ant::Reflection::PropertyValue::
                    FromSceneObjectReference(targetId),
            }).HasValue());
    };
    stageActorReference(provisionalOwner.GetValue(), *baseIdentity);
    stageActorReference(provisionalOwner.GetValue(), *derivedIdentity);
    const auto component = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = provisionalOwner.GetValue(),
            .m_ReflectedTypeName = "OrderedReferenceComponent",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(component.HasValue());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = component.GetValue(),
            .m_Property = *componentIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(targetId),
        }).HasValue());
    const std::vector<Ant::Scene::SceneObjectId> actorOrder(
        Access::GetProjectedActorOrder(batch).begin(),
        Access::GetProjectedActorOrder(batch).end());
    const std::vector<Ant::Scene::SceneObjectId> componentOrder(
        Access::GetProjectedComponentOrder(batch).begin(),
        Access::GetProjectedComponentOrder(batch).end());
    REQUIRE(actorOrder.size() == 3);
    CHECK(actorOrder[0] == retained->GetSceneObjectId());
    CHECK(actorOrder[1] == provisionalOwner.GetValue());
    CHECK(actorOrder[2] == targetId);
    REQUIRE(componentOrder.size() == 1);
    CHECK(componentOrder[0] == component.GetValue());

    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    REQUIRE(facts.size() == 7);
    const std::array<Ant::Scene::SceneObjectId, 7> expectedOwners{
        retained->GetSceneObjectId(),
        retained->GetSceneObjectId(),
        provisionalOwner.GetValue(),
        provisionalOwner.GetValue(),
        targetId,
        targetId,
        component.GetValue(),
    };
    const std::array<std::string_view, 7> expectedDeclaringTypes{
        "OrderedReferenceBaseActor",
        "OrderedReferenceDerivedActor",
        "OrderedReferenceBaseActor",
        "OrderedReferenceDerivedActor",
        "OrderedReferenceBaseActor",
        "OrderedReferenceDerivedActor",
        "OrderedReferenceComponent",
    };
    const std::array<std::string_view, 7> expectedPaths{
        "BaseReference",
        "DerivedReference",
        "BaseReference",
        "DerivedReference",
        "BaseReference",
        "DerivedReference",
        "ComponentReference",
    };
    for (std::size_t index = 0; index < facts.size(); ++index)
    {
        CAPTURE(index);
        CHECK(facts[index].m_OwnerId == expectedOwners[index]);
        CHECK(facts[index].m_DeclaringTypeName
            == expectedDeclaringTypes[index]);
        CHECK(facts[index].m_PropertyPath == expectedPaths[index]);
        CHECK(facts[index].m_bHasValidator);
        if (index < 4 || index == 6)
        {
            CHECK(facts[index].m_TargetId == targetId);
            CHECK(facts[index].m_bHasPatch);
        }
        else
        {
            CHECK_FALSE(facts[index].m_TargetId.IsValid());
            CHECK_FALSE(facts[index].m_bHasPatch);
        }
    }
    CHECK(facts[0].m_TargetId == targetId);
    CHECK(facts[6].m_OwnerId == component.GetValue());
    CHECK(Access::GetReflectedContextCount(contexts) == facts.size());
}

TEST_CASE(
    "Reflected mutation reference patches validate twice and apply or restore exactly once",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Patch]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("reference-owner");
    const Ant::Scene::ActorHandle firstTargetHandle =
        world.SpawnActor<Task4PropertyActor>("first-target");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    auto* const firstTarget = static_cast<Task4PropertyActor*>(
        world.ResolveActor(firstTargetHandle));
    REQUIRE(owner != nullptr);
    REQUIRE(firstTarget != nullptr);
    const Ant::Scene::SceneObjectId ownerId = owner->GetSceneObjectId();
    const Ant::Scene::SceneObjectId firstTargetId =
        firstTarget->GetSceneObjectId();
    owner->m_Reference = firstTargetId;
    REQUIRE(registry.FindType("Actor") != nullptr);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(
        firstTargetId,
        registry.FindType("Actor")->GetId()).IsResolved());
    world.BeginPlay();

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    Task4PropertyActor::s_ReferenceValidateCount = 0;
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(firstTargetId).HasValue());
    REQUIRE(Access::GetProjectedActorOrder(batch).size() == 1);
    CHECK(Access::GetProjectedActorOrder(batch).front() == ownerId);
    CHECK(batch.ResolveActor(ownerId) == owner);
    CHECK(batch.ResolveActor(firstTargetId) == nullptr);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(ownerId).IsResolved());
    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 1);
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const Ant::Scene::WorldMutationCommitResult published =
        world.CommitPreparedMutation(std::move(prepared));
    REQUIRE(published.m_Status
        == Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 3);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 1);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
    CHECK_FALSE(owner->m_Reference.IsValid());
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(firstTargetId).IsResolved());

    const Ant::Scene::ActorHandle secondTargetHandle =
        world.SpawnActor<Task4PropertyActor>("second-target");
    auto* const secondTarget = static_cast<Task4PropertyActor*>(
        world.ResolveActor(secondTargetHandle));
    REQUIRE(secondTarget != nullptr);
    const Ant::Scene::SceneObjectId secondTargetId =
        secondTarget->GetSceneObjectId();
    owner->m_Reference = secondTargetId;
    Task4PropertyActor::s_ReferenceValidateCount = 0;
    Task4PropertyActor::s_ReferenceApplyCount = 0;
    Task4PropertyActor::s_ReferenceRestoreCount = 0;
    auto rollbackBegin = world.BeginMutationBatch(&source);
    REQUIRE(rollbackBegin.HasValue());
    Ant::Scene::WorldMutationBatch rollbackBatch =
        std::move(rollbackBegin.GetValue());
    REQUIRE(rollbackBatch.StageDelete(secondTargetId).HasValue());
    const auto failingCandidate = rollbackBatch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "activation-failure",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(failingCandidate.HasValue());
    auto rollbackPreparedResult =
        std::move(rollbackBatch).PrepareCommit();
    REQUIRE(rollbackPreparedResult.HasValue());
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 2);
    Ant::Scene::PreparedWorldMutation rollbackPrepared =
        std::move(rollbackPreparedResult.GetValue());
    Task4PropertyActor::s_bThrowOnBeginPlay = true;
    const Ant::Scene::WorldMutationCommitResult rolledBack =
        world.CommitPreparedMutation(std::move(rollbackPrepared));
    Task4PropertyActor::s_bThrowOnBeginPlay = false;
    CHECK(rolledBack.m_Status
        != Ant::Scene::WorldMutationCommitStatus::Published);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 6);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 1);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 1);
    CHECK(owner->m_Reference == secondTargetId);
    CHECK(world.GetSceneObjectRegistry()
        .ResolveActor(secondTargetId).IsResolved());
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(failingCandidate.GetValue()).IsResolved());
}

TEST_CASE(
    "Reflected mutation reference facts reject commit-entry and post-retirement drift",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Patch][Drift]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor(false, false, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<TransactionalMutationActor>(
        "TransactionalMutationActor",
        &MakeTransactionalMutationActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("drift-owner");
    const Ant::Scene::ActorHandle targetHandle =
        world.SpawnActor<Task4PropertyActor>("drift-target");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    const auto* const target = static_cast<const Task4PropertyActor*>(
        world.ResolveActor(targetHandle));
    REQUIRE(owner != nullptr);
    REQUIRE(target != nullptr);
    const Ant::Scene::SceneObjectId targetId = target->GetSceneObjectId();
    owner->m_Reference = targetId;
    MutationLifecycleState lifecycle{
        .m_World = &world,
        .m_ReflectedReferenceOwnerToInvalidateOnEnd = owner,
    };
    g_MutationLifecycleState = &lifecycle;
    const Ant::Scene::SceneObjectId retiredId = MakeSceneObjectId();
    REQUIRE(world.SpawnActorByTypeWithId(
        "TransactionalMutationActor",
        "drift-retired",
        retiredId).IsValid());
    world.BeginPlay();
    REQUIRE(lifecycle.m_Counter == 1);
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(retiredId).HasValue());
    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    REQUIRE(facts.size() == 2);
    const int preparedValidateCount =
        Task4PropertyActor::s_ReferenceValidateCount;
    REQUIRE(preparedValidateCount == 2);

    SECTION("commit-entry drift")
    {
        owner->m_Reference = {};
        const Ant::Scene::WorldMutationCommitResult result =
            world.CommitPreparedMutation(std::move(prepared));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::StateDiverged);
        CHECK_FALSE(result.m_bPublished);
        CHECK(result.m_ResultMutationRevision == 0);
        CHECK(Task4PropertyActor::s_ReferenceValidateCount
            == preparedValidateCount + 1);
        CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
        CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
        CHECK_FALSE(owner->m_Reference.IsValid());
        CHECK(lifecycle.m_Counter == 1);
        CHECK(lifecycle.m_ArmCount == 0);
        REQUIRE_FALSE(result.m_PublicationDiagnostics
            .GetRecords().empty());
        const auto* diagnostic = std::get_if<
            Ant::Scene::WorldMutationReferenceDiagnostic>(
                &result.m_PublicationDiagnostics.GetRecords().front());
        REQUIRE(diagnostic != nullptr);
        CHECK(diagnostic->m_DetectionPhase
            == Ant::Scene::WorldMutationReferenceDetectionPhase::
                CommitEntry);
    }

    SECTION("post-retirement drift")
    {
        const Ant::Scene::WorldMutationCommitResult result =
            world.CommitPreparedMutation(std::move(prepared));
        CHECK(result.m_Status
            == Ant::Scene::WorldMutationCommitStatus::
                PublicationFailedRolledBack);
        CHECK_FALSE(result.m_bPublished);
        CHECK(result.m_ResultMutationRevision == 0);
        CHECK(Task4PropertyActor::s_ReferenceValidateCount
            == preparedValidateCount + 3);
        CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
        CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
        CHECK(owner->m_Reference == targetId);
        CHECK(lifecycle.m_Counter == 1);
        CHECK(lifecycle.m_ArmCount == 1);
        CHECK(lifecycle.m_CompensateCount == 1);
        CHECK(lifecycle.m_ValidateCount == 1);
        REQUIRE_FALSE(result.m_PublicationDiagnostics
            .GetRecords().empty());
        const auto* diagnostic = std::get_if<
            Ant::Scene::WorldMutationReferenceDiagnostic>(
                &result.m_PublicationDiagnostics.GetRecords().front());
        REQUIRE(diagnostic != nullptr);
        CHECK(diagnostic->m_DetectionPhase
            == Ant::Scene::WorldMutationReferenceDetectionPhase::
                PostRetirement);
    }

    CHECK(CaptureWorldFingerprint(world) == liveBefore);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(Access::GetActiveExternalAuthorizationIdentity(world) == 0);
    CHECK(Access::GetPhase(world) == 0);
    g_MutationLifecycleState = nullptr;
}

TEST_CASE(
    "Reflected mutation prepared discard and move-overwrite never patch live references",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Patch][Discard]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    struct PreparedFixture final
    {
        Ant::Scene::World m_World;
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner m_Contexts;
        Ant::Scene::SceneObjectId m_OwnerId;
        Ant::Scene::SceneObjectId m_TargetId;
        Task4PropertyActor* m_Owner = nullptr;
        WorldFingerprint m_Before;
        std::uint64_t m_Revision = 0;
    };
    const auto prepare = [&] (PreparedFixture& fixture)
    {
        fixture.m_World.SetTypeRegistry(&registry);
        REQUIRE(fixture.m_World.SetActorTypeCatalog(&catalog));
        const Ant::Scene::ActorHandle ownerHandle =
            fixture.m_World.SpawnActor<Task4PropertyActor>(
                "discard-owner");
        const Ant::Scene::ActorHandle targetHandle =
            fixture.m_World.SpawnActor<Task4PropertyActor>(
                "discard-target");
        fixture.m_Owner = static_cast<Task4PropertyActor*>(
            fixture.m_World.ResolveActor(ownerHandle));
        const auto* const target = static_cast<const Task4PropertyActor*>(
            fixture.m_World.ResolveActor(targetHandle));
        REQUIRE(fixture.m_Owner != nullptr);
        REQUIRE(target != nullptr);
        fixture.m_OwnerId = fixture.m_Owner->GetSceneObjectId();
        fixture.m_TargetId = target->GetSceneObjectId();
        fixture.m_Owner->m_Reference = fixture.m_TargetId;
        fixture.m_Before = CaptureWorldFingerprint(fixture.m_World);
        fixture.m_Revision = fixture.m_World.GetMutationRevision();
        Ant::Scene::ReflectedWorldMutationReferenceSource source(
            fixture.m_Contexts);
        auto begin = fixture.m_World.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageDelete(fixture.m_TargetId).HasValue());
        return std::move(batch).PrepareCommit();
    };

    SECTION("discard")
    {
        PreparedFixture fixture;
        {
            auto preparedResult = prepare(fixture);
            REQUIRE(preparedResult.HasValue());
            Ant::Scene::PreparedWorldMutation prepared =
                std::move(preparedResult.GetValue());
            REQUIRE(Access::CapturePreparedReferenceFacts(prepared).size()
                == 1);
        }
        CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
        CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
        CHECK(fixture.m_Owner->m_Reference == fixture.m_TargetId);
        CHECK(CaptureWorldFingerprint(fixture.m_World)
            == fixture.m_Before);
        CHECK(fixture.m_World.GetMutationRevision() == fixture.m_Revision);
        CHECK(Access::GetActiveGeneration(fixture.m_World) == 0);
    }

    SECTION("move-overwrite")
    {
        PreparedFixture first;
        PreparedFixture second;
        {
            auto firstResult = prepare(first);
            auto secondResult = prepare(second);
            REQUIRE(firstResult.HasValue());
            REQUIRE(secondResult.HasValue());
            Ant::Scene::PreparedWorldMutation prepared =
                std::move(firstResult.GetValue());
            prepared = std::move(secondResult.GetValue());
            CHECK(Access::GetActiveGeneration(first.m_World) == 0);
            CHECK(Access::GetActiveGeneration(second.m_World) != 0);
            CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
            CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
            CHECK(first.m_Owner->m_Reference == first.m_TargetId);
            CHECK(second.m_Owner->m_Reference == second.m_TargetId);
        }
        CHECK(Access::GetActiveGeneration(second.m_World) == 0);
        CHECK(CaptureWorldFingerprint(first.m_World) == first.m_Before);
        CHECK(CaptureWorldFingerprint(second.m_World) == second.m_Before);
        CHECK(first.m_World.GetMutationRevision() == first.m_Revision);
        CHECK(second.m_World.GetMutationRevision() == second.m_Revision);
    }
}

TEST_CASE(
    "Reflected mutation reference source preserves caller-owned context lifetime and strong failure",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Lifetime]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    const int validateBeforeOwnerDestruction =
        Task4PropertyActor::s_ReferenceValidateCount;
    {
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner movedContexts;
        auto preparedResult = [&]()
        {
            Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
            auto begin = world.BeginMutationBatch(&source);
            REQUIRE(begin.HasValue());
            Ant::Scene::WorldMutationBatch batch =
                std::move(begin.GetValue());
            for (std::size_t index = 0; index < 64; ++index)
            {
                CAPTURE(index);
                REQUIRE(batch.StageCreate(
                    Ant::Scene::WorldMutationActorCreate{
                        .m_ReflectedTypeName = "Task4PropertyActor",
                        .m_AuthoredName = "many-reference-contexts",
                        .m_IdClaim =
                            Ant::Scene::WorldMutationIdClaim::Generated(),
                    }).HasValue());
            }
            return std::move(batch).PrepareCommit();
        }();
        REQUIRE(preparedResult.HasValue());
        CHECK(Access::GetReflectedContextCount(contexts) == 64);
        const auto facts = Access::CapturePreparedReferenceFacts(
            preparedResult.GetValue());
        REQUIRE(facts.size() == 64);
        for (std::size_t index = 1; index < facts.size(); ++index)
        {
            CHECK(facts[index - 1].m_Context != facts[index].m_Context);
        }

        movedContexts = std::move(contexts);
        CHECK(Access::GetReflectedContextCount(contexts) == 0);
        CHECK(Access::GetReflectedContextCount(movedContexts) == 64);
        {
            Ant::Scene::PreparedWorldMutation prepared =
                std::move(preparedResult.GetValue());
            CHECK(prepared.IsPrepared());
        }
        CHECK(Access::GetActiveGeneration(world) == 0);

        Ant::Scene::World failureWorld;
        failureWorld.SetTypeRegistry(&registry);
        REQUIRE(failureWorld.SetActorTypeCatalog(&catalog));
        Ant::Scene::ReflectedWorldMutationReferenceSource failureSource(
            movedContexts);
        auto failureBegin = failureWorld.BeginMutationBatch(&failureSource);
        REQUIRE(failureBegin.HasValue());
        Ant::Scene::WorldMutationBatch failureBatch =
            std::move(failureBegin.GetValue());
        for (std::size_t index = 0; index < 32; ++index)
        {
            REQUIRE(failureBatch.StageCreate(
                Ant::Scene::WorldMutationActorCreate{
                    .m_ReflectedTypeName = "Task4PropertyActor",
                    .m_AuthoredName = "rollback-reference-contexts",
                    .m_IdClaim =
                        Ant::Scene::WorldMutationIdClaim::Generated(),
                }).HasValue());
        }
        const std::size_t checkpoint =
            Access::GetReflectedContextCount(movedContexts);
        Task4PropertyActor::s_ReferenceCaptureCalls = 0;
        Task4PropertyActor::s_ReferenceCaptureFailOrdinal = 17;
        auto failed = std::move(failureBatch).PrepareCommit();
        Task4PropertyActor::s_ReferenceCaptureFailOrdinal = 0;
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
        CHECK(Access::GetReflectedContextCount(movedContexts)
            == checkpoint);
        CHECK(Access::GetActiveGeneration(failureWorld) == 0);
    }
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == validateBeforeOwnerDestruction + 64);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
}

TEST_CASE(
    "Reflected mutation reference source maps getter and typed-access preparation failures strongly",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Lifetime][Failure]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("failure-owner");
    const Ant::Scene::ActorHandle targetHandle =
        world.SpawnActor<Task4PropertyActor>("failure-target");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    const auto* const target = static_cast<const Task4PropertyActor*>(
        world.ResolveActor(targetHandle));
    REQUIRE(owner != nullptr);
    REQUIRE(target != nullptr);
    owner->m_Reference = target->GetSceneObjectId();
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    const std::size_t antLiveBytesBeforeBatch =
        Ant::Memory::GetStats().m_LiveBytes;
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto candidate = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "failure-candidate",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(candidate.HasValue());
    const Access::RecordingSnapshot overlayBefore =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(overlayBefore.m_ActorCandidates.size() == 1);
    CHECK(overlayBefore.m_ActorCandidates.front().m_Id
        == candidate.GetValue());
    const std::size_t contextCheckpoint =
        Access::GetReflectedContextCount(contexts);
    const int destructionBeforePrepare =
        Task4PropertyActor::s_DestructionCount;

    int expectedCaptureCalls = 0;
    bool expectedReturnCallback = false;
    bool returnCallbackInvoked = false;
    Ant::Scene::WorldMutationError expectedError =
        Ant::Scene::WorldMutationError::ReferenceCaptureFailed;
    SECTION("getter returned failure")
    {
        Task4PropertyActor::s_ReferenceGetterMode = 1;
    }
    SECTION("getter threw")
    {
        Task4PropertyActor::s_ReferenceGetterMode = 2;
    }
    SECTION("getter returned wrong PropertyValue type")
    {
        Task4PropertyActor::s_ReferenceGetterMode = 3;
    }
    SECTION("typed access preparation returned failure")
    {
        Task4PropertyActor::s_bReferenceCaptureFails = true;
        expectedCaptureCalls = 1;
    }
    SECTION("typed access preparation threw")
    {
        Task4PropertyActor::s_bReferenceCaptureThrows = true;
        expectedCaptureCalls = 1;
    }
    // Core injects the next metadata allocation failure before its mode-specific bookkeeping.
    SECTION("typed access owned State allocation failed")
    {
        REQUIRE(Ant::Reflection::
            PreparedSceneObjectReferenceAccessTestAccess::
                FailNextStateAllocationForTesting());
        expectedCaptureCalls = 1;
        expectedError = Ant::Scene::WorldMutationError::AllocationFailed;
    }
    SECTION("owned frozen reference identity allocation failed")
    {
        Task4PropertyActor::
            s_bFailNextOwnedReferenceIdentityAllocation = true;
        expectedError = Ant::Scene::WorldMutationError::AllocationFailed;
    }
    SECTION("caller-owned context node allocation failed")
    {
        REQUIRE(Access::
            FailNextReflectedContextNodeAllocationForTest());
        expectedCaptureCalls = 1;
        expectedError = Ant::Scene::WorldMutationError::AllocationFailed;
    }
    SECTION("returned fact storage allocation failed")
    {
        REQUIRE(Access::TryArmReflectedCaptureReturnCallbackForTest(
            &ArmFailNextSceneAuthoringGlobalAllocation,
            &returnCallbackInvoked));
        expectedCaptureCalls = 3;
        expectedReturnCallback = true;
        expectedError = Ant::Scene::WorldMutationError::AllocationFailed;
    }

    auto failed = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError() == expectedError);
    CHECK_FALSE(Ant::Reflection::
        PreparedSceneObjectReferenceAccessTestAccess::
            ClearStateAllocationFailureForTesting());
    CHECK_FALSE(Access::
        ClearReflectedContextNodeAllocationFailureForTest());
    CHECK_FALSE(Access::
        ClearReflectedCaptureReturnCallbackForTest());
    CHECK(returnCallbackInvoked == expectedReturnCallback);
    CHECK_FALSE(g_bFailNextSceneAuthoringGlobalAllocation);
    CHECK(Task4PropertyActor::s_ReferenceCaptureCalls
        == expectedCaptureCalls);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
    CHECK(Access::GetReflectedContextCount(contexts)
        == contextCheckpoint);
    CHECK(Task4PropertyActor::s_DestructionCount
        == destructionBeforePrepare + 1);
    CHECK(CaptureWorldFingerprint(world) == liveBefore);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(Access::GetActiveExternalAuthorizationIdentity(world) == 0);
    CHECK(Access::GetPhase(world) == 0);
    CHECK(owner->m_Reference == target->GetSceneObjectId());
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(candidate.GetValue()).IsResolved());
    if (Ant::Memory::GetTrackingMode()
        == Ant::Memory::TrackingMode::Full)
    {
        CHECK(Ant::Memory::GetStats().m_LiveBytes
            == antLiveBytesBeforeBatch);
    }
}

namespace
{
    struct ReferenceActionUnderPropertyScopeAttempt final
    {
        Ant::Scene::WorldMutationBatchTestAccess::PreparedReferenceAction
            m_Action;
        bool m_bInvoked = false;
        bool m_bValidated = true;
    };

    void AttemptReferenceActionUnderPropertyScope(void* context) noexcept
    {
        auto& attempt =
            *static_cast<ReferenceActionUnderPropertyScopeAttempt*>(context);
        attempt.m_bInvoked = true;
        attempt.m_bValidated =
            attempt.m_Action.m_ValidateExpected != nullptr
            && attempt.m_Action.m_ValidateExpected(
                attempt.m_Action.m_Context,
                attempt.m_Action.m_OwnerId,
                attempt.m_Action.m_TargetId);
    }
}

TEST_CASE(
    "Reflected mutation reference authorization rejects wrong scope and ABA before dereference",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Authorization]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    using Operation = Access::PreparedReferenceActionOperation;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto referenceIdentity =
        registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "SceneObjectReference");
    const auto debugLabelIdentity =
        registry.ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
    REQUIRE(referenceIdentity.has_value());
    REQUIRE(debugLabelIdentity.has_value());

    Ant::Scene::World worldA;
    worldA.SetTypeRegistry(&registry);
    REQUIRE(worldA.SetActorTypeCatalog(&catalog));
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contextsA;
    Ant::Scene::ReflectedWorldMutationReferenceSource sourceA(contextsA);
    auto beginA = worldA.BeginMutationBatch(&sourceA);
    REQUIRE(beginA.HasValue());
    Ant::Scene::WorldMutationBatch batchA = std::move(beginA.GetValue());
    const auto ownerA = batchA.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-auth-owner-A",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    const auto targetA = batchA.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-auth-target-A",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(ownerA.HasValue());
    REQUIRE(targetA.HasValue());
    REQUIRE(batchA.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = ownerA.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(targetA.GetValue()),
        }).HasValue());
    auto* const ownerAddressA = static_cast<Task4PropertyActor*>(
        Access::ResolveMutableActor(batchA, ownerA.GetValue()));
    REQUIRE(ownerAddressA != nullptr);
    auto preparedResultA = std::move(batchA).PrepareCommit();
    REQUIRE(preparedResultA.HasValue());
    Ant::Scene::PreparedWorldMutation preparedA =
        std::move(preparedResultA.GetValue());
    const auto actionsA =
        Access::CapturePreparedReferenceActions(preparedA);
    const auto actionAIt = std::find_if(
        actionsA.begin(),
        actionsA.end(),
        [&](const Access::PreparedReferenceAction& action)
        {
            return action.m_OwnerId == ownerA.GetValue();
        });
    REQUIRE(actionAIt != actionsA.end());
    const Access::PreparedReferenceAction actionA = *actionAIt;
    REQUIRE(actionA.m_World == &worldA);
    REQUIRE(actionA.m_Generation != 0);
    REQUIRE(actionA.m_AuthorizationIdentity != 0);
    REQUIRE(actionA.m_OwnerAddress == ownerAddressA);
    REQUIRE(actionA.m_Context != nullptr);
    REQUIRE(actionA.m_ContextStamp != 0);
    REQUIRE(actionA.m_ValidateExpected != nullptr);
    REQUIRE(actionA.m_ApplyNull != nullptr);
    REQUIRE(actionA.m_RestoreExpected != nullptr);

    const int preparedValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;
    const int preparedApplyBaseline =
        Task4PropertyActor::s_ReferenceApplyCount;
    const int preparedRestoreBaseline =
        Task4PropertyActor::s_ReferenceRestoreCount;
    const std::uint64_t revisionA = worldA.GetMutationRevision();
    CHECK_FALSE(actionA.m_ValidateExpected(
        actionA.m_Context,
        actionA.m_OwnerId,
        actionA.m_TargetId));
    actionA.m_ApplyNull(actionA.m_Context);
    actionA.m_RestoreExpected(actionA.m_Context);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == preparedValidateBaseline);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount
        == preparedApplyBaseline);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount
        == preparedRestoreBaseline);
    CHECK(ownerAddressA->m_Reference == targetA.GetValue());
    CHECK(worldA.GetMutationRevision() == revisionA);

    CHECK(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == preparedValidateBaseline + 1);
    int deniedValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;

    auto wrongOwner = actionA;
    wrongOwner.m_OwnerId = MakeSceneObjectId();
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        wrongOwner,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    auto wrongTarget = actionA;
    wrongTarget.m_TargetId = MakeSceneObjectId();
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        wrongTarget,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    auto wrongProperty = actionA;
    wrongProperty.m_PropertyPath += ".Foreign";
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        wrongProperty,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    int contextSentinel = 0;
    auto wrongContext = actionA;
    wrongContext.m_Context = &contextSentinel;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        wrongContext,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    CHECK(contextSentinel == 0);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == deniedValidateBaseline);

    int ownerAddressSentinel = 0;
    bool wrongAddressContextClaimed = false;
    bool wrongAddressOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        &ownerAddressSentinel,
        nullptr,
        false,
        false,
        false,
        &wrongAddressContextClaimed,
        &wrongAddressOwnerClaimed));
    CHECK(wrongAddressContextClaimed);
    CHECK_FALSE(wrongAddressOwnerClaimed);
    CHECK(ownerAddressSentinel == 0);
    bool wrongStampContextClaimed = false;
    bool wrongStampOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        true,
        nullptr,
        nullptr,
        false,
        false,
        false,
        &wrongStampContextClaimed,
        &wrongStampOwnerClaimed));
    CHECK(wrongStampContextClaimed);
    CHECK_FALSE(wrongStampOwnerClaimed);
    bool wrongGenerationContextClaimed = true;
    bool wrongGenerationOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        nullptr,
        nullptr,
        true,
        false,
        false,
        &wrongGenerationContextClaimed,
        &wrongGenerationOwnerClaimed));
    CHECK_FALSE(wrongGenerationContextClaimed);
    CHECK_FALSE(wrongGenerationOwnerClaimed);
    bool wrongIdentityContextClaimed = true;
    bool wrongIdentityOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        nullptr,
        nullptr,
        false,
        true,
        false,
        &wrongIdentityContextClaimed,
        &wrongIdentityOwnerClaimed));
    CHECK_FALSE(wrongIdentityContextClaimed);
    CHECK_FALSE(wrongIdentityOwnerClaimed);
    bool wrongPhaseContextClaimed = true;
    bool wrongPhaseOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        true,
        false,
        nullptr,
        nullptr,
        false,
        false,
        false,
        &wrongPhaseContextClaimed,
        &wrongPhaseOwnerClaimed));
    CHECK_FALSE(wrongPhaseContextClaimed);
    CHECK_FALSE(wrongPhaseOwnerClaimed);
    bool wrongScopeOperationContextClaimed = true;
    bool wrongScopeOperationOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ApplyNull,
        Operation::ValidateExpected,
        false,
        false,
        false,
        nullptr,
        nullptr,
        false,
        false,
        false,
        &wrongScopeOperationContextClaimed,
        &wrongScopeOperationOwnerClaimed));
    CHECK_FALSE(wrongScopeOperationContextClaimed);
    CHECK_FALSE(wrongScopeOperationOwnerClaimed);
    bool mismatchedOperationContextClaimed = true;
    bool mismatchedOperationOwnerClaimed = true;
    (void)Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ApplyNull,
        false,
        false,
        false,
        nullptr,
        nullptr,
        false,
        false,
        false,
        &mismatchedOperationContextClaimed,
        &mismatchedOperationOwnerClaimed);
    CHECK_FALSE(mismatchedOperationContextClaimed);
    CHECK_FALSE(mismatchedOperationOwnerClaimed);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount
        == preparedApplyBaseline);
    CHECK(ownerAddressA->m_Reference == targetA.GetValue());
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == deniedValidateBaseline);

    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        true));
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == deniedValidateBaseline + 1);
    deniedValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;

    const Ant::Reflection::TypeInfo* const task4Type =
        registry.FindType("Task4PropertyActor");
    REQUIRE(task4Type != nullptr);
    const Ant::Reflection::PropertyInfo* const referenceProperty =
        task4Type->FindProperty("SceneObjectReference");
    REQUIRE(referenceProperty != nullptr);
    auto directPreparedAccess =
        referenceProperty->PrepareSceneObjectReferenceAccess(
            ownerAddressA,
            *referenceIdentity,
            targetA.GetValue());
    REQUIRE(directPreparedAccess.HasValue());
    CHECK_FALSE(directPreparedAccess.GetValue().ValidateExpected());
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == deniedValidateBaseline);

    Ant::Scene::World worldB;
    worldB.SetTypeRegistry(&registry);
    REQUIRE(worldB.SetActorTypeCatalog(&catalog));
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contextsB;
    Ant::Scene::ReflectedWorldMutationReferenceSource sourceB(contextsB);
    auto beginB = worldB.BeginMutationBatch(&sourceB);
    REQUIRE(beginB.HasValue());
    Ant::Scene::WorldMutationBatch batchB = std::move(beginB.GetValue());
    const auto ownerB = batchB.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-auth-owner-B",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                    ownerA.GetValue()),
        });
    const auto targetB = batchB.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-auth-target-B",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                    targetA.GetValue()),
        });
    REQUIRE(ownerB.HasValue());
    REQUIRE(targetB.HasValue());
    REQUIRE(batchB.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = ownerB.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(targetB.GetValue()),
        }).HasValue());
    auto preparedResultB = std::move(batchB).PrepareCommit();
    REQUIRE(preparedResultB.HasValue());
    Ant::Scene::PreparedWorldMutation preparedB =
        std::move(preparedResultB.GetValue());
    const auto actionsB =
        Access::CapturePreparedReferenceActions(preparedB);
    const auto actionBIt = std::find_if(
        actionsB.begin(),
        actionsB.end(),
        [&](const Access::PreparedReferenceAction& action)
        {
            return action.m_OwnerId == ownerB.GetValue();
        });
    REQUIRE(actionBIt != actionsB.end());
    const Access::PreparedReferenceAction actionB = *actionBIt;
    REQUIRE(actionB.m_AuthorizationIdentity
        != actionA.m_AuthorizationIdentity);
    const int crossWorldValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedB,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionB,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
    bool wrongWorldContextClaimed = true;
    bool wrongWorldOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedA,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        nullptr,
        &worldB,
        false,
        false,
        false,
        &wrongWorldContextClaimed,
        &wrongWorldOwnerClaimed));
    CHECK_FALSE(wrongWorldContextClaimed);
    CHECK_FALSE(wrongWorldOwnerClaimed);
    bool crossWorldContextClaimed = false;
    bool crossWorldOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        preparedB,
        actionA,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        actionA.m_OwnerAddress,
        nullptr,
        false,
        false,
        true,
        &crossWorldContextClaimed,
        &crossWorldOwnerClaimed));
    CHECK(crossWorldContextClaimed);
    CHECK_FALSE(crossWorldOwnerClaimed);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == crossWorldValidateBaseline);
    CHECK(Access::InvokePreparedReferenceActionWithScope(
        preparedB,
        actionB,
        Operation::ValidateExpected,
        Operation::ValidateExpected));

    Ant::Scene::World propertyWorld;
    propertyWorld.SetTypeRegistry(&registry);
    REQUIRE(propertyWorld.SetActorTypeCatalog(&catalog));
    auto propertyBegin = propertyWorld.BeginMutationBatch();
    REQUIRE(propertyBegin.HasValue());
    Ant::Scene::WorldMutationBatch propertyBatch =
        std::move(propertyBegin.GetValue());
    const auto propertyTarget = propertyBatch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-property-scope",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(propertyTarget.HasValue());
    auto preparedProperty = Access::PrepareAuthoredPropertyWriteForTest(
        propertyBatch,
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = propertyTarget.GetValue(),
            .m_Property = *debugLabelIdentity,
            .m_Value = Ant::Reflection::PropertyValue::FromString(
                "property-scope-write"),
        });
    REQUIRE(preparedProperty.HasValue());
    ReferenceActionUnderPropertyScopeAttempt propertyAttempt{
        .m_Action = actionA,
    };
    REQUIRE(Access::TryArmPreparedPropertyClaimCallbackForTest(
        &AttemptReferenceActionUnderPropertyScope,
        &propertyAttempt));
    const int propertyScopeValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;
    CHECK(Access::ApplyPreparedPropertyWriteForTest(
        propertyBatch,
        propertyTarget.GetValue(),
        *debugLabelIdentity,
        std::move(preparedProperty.GetValue())));
    CHECK(propertyAttempt.m_bInvoked);
    CHECK_FALSE(propertyAttempt.m_bValidated);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == propertyScopeValidateBaseline);
    CHECK_FALSE(Access::ClearPreparedPropertyClaimCallbackForTest());
    propertyBatch.Abort();

    Ant::Scene::World abaWorld;
    abaWorld.SetTypeRegistry(&registry);
    REQUIRE(abaWorld.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle abaTargetHandle =
        abaWorld.SpawnActor<Task4PropertyActor>("reference-aba-target");
    const Ant::Scene::Actor* const abaTarget =
        abaWorld.ResolveActor(abaTargetHandle);
    REQUIRE(abaTarget != nullptr);
    const Ant::Scene::SceneObjectId reusedId = MakeSceneObjectId();
    const void* staleOwnerAddress = nullptr;
    void* retainedOwnerStorage = nullptr;
    Access::PreparedReferenceAction staleAction;
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner staleContexts;
    {
        Ant::Scene::ReflectedWorldMutationReferenceSource staleSource(
            staleContexts);
        auto staleBegin = abaWorld.BeginMutationBatch(&staleSource);
        REQUIRE(staleBegin.HasValue());
        Ant::Scene::WorldMutationBatch staleBatch =
            std::move(staleBegin.GetValue());
        REQUIRE(staleBatch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "Task4PropertyActor",
                .m_AuthoredName = "reference-aba-first",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                        reusedId),
            }).HasValue());
        REQUIRE(staleBatch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = reusedId,
                .m_Property = *referenceIdentity,
                .m_Value = Ant::Reflection::PropertyValue::
                    FromSceneObjectReference(
                        abaTarget->GetSceneObjectId()),
            }).HasValue());
        staleOwnerAddress = staleBatch.ResolveActor(reusedId);
        REQUIRE(staleOwnerAddress != nullptr);
        auto stalePreparedResult =
            std::move(staleBatch).PrepareCommit();
        REQUIRE(stalePreparedResult.HasValue());
        const auto staleActions =
            Access::CapturePreparedReferenceActions(
                stalePreparedResult.GetValue());
        const auto stale = std::find_if(
            staleActions.begin(),
            staleActions.end(),
            [&](const Access::PreparedReferenceAction& action)
            {
                return action.m_OwnerId == reusedId;
            });
        REQUIRE(stale != staleActions.end());
        staleAction = *stale;
        retainedOwnerStorage =
            Access::RetainPreparedActorStorageForReuseForTest(
                stalePreparedResult.GetValue(),
                reusedId,
                &DestroyTask4PropertyActorForStorageReuse);
        REQUIRE(retainedOwnerStorage == staleOwnerAddress);
    }
    try
    {
        g_Task4PropertyActorFactoryStash =
            Ant::UniquePtr<Task4PropertyActor>(
                new (retainedOwnerStorage) Task4PropertyActor(
                    "reference-aba-successor"));
    }
    catch (...)
    {
        Ant::Memory::Free(retainedOwnerStorage);
        throw;
    }
    REQUIRE(g_Task4PropertyActorFactoryStash.Get() == retainedOwnerStorage);
    CHECK(Access::GetActiveGeneration(abaWorld) == 0);

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner
        successorContexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource successorSource(
        successorContexts);
    auto successorBegin = abaWorld.BeginMutationBatch(&successorSource);
    REQUIRE(successorBegin.HasValue());
    Ant::Scene::WorldMutationBatch successorBatch =
        std::move(successorBegin.GetValue());
    REQUIRE(successorBatch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "reference-aba-successor",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                reusedId),
        }).HasValue());
    auto* const successor = static_cast<Task4PropertyActor*>(
        Access::ResolveMutableActor(successorBatch, reusedId));
    REQUIRE(successor != nullptr);
    REQUIRE(static_cast<const void*>(successor) == staleOwnerAddress);
    REQUIRE(successorBatch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = reusedId,
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(abaTarget->GetSceneObjectId()),
        }).HasValue());
    auto successorPreparedResult =
        std::move(successorBatch).PrepareCommit();
    REQUIRE(successorPreparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation successorPrepared =
        std::move(successorPreparedResult.GetValue());
    const auto successorActions =
        Access::CapturePreparedReferenceActions(successorPrepared);
    const auto successorAction = std::find_if(
        successorActions.begin(),
        successorActions.end(),
        [&](const Access::PreparedReferenceAction& action)
        {
            return action.m_OwnerId == reusedId;
        });
    REQUIRE(successorAction != successorActions.end());
    REQUIRE(successorAction->m_AuthorizationIdentity
        != staleAction.m_AuthorizationIdentity);
    const int abaValidateBaseline =
        Task4PropertyActor::s_ReferenceValidateCount;
    const int abaApplyBaseline =
        Task4PropertyActor::s_ReferenceApplyCount;
    const int abaRestoreBaseline =
        Task4PropertyActor::s_ReferenceRestoreCount;
    const std::uint64_t abaRevision = abaWorld.GetMutationRevision();
    bool abaContextClaimed = false;
    bool abaOwnerClaimed = true;
    CHECK_FALSE(Access::InvokePreparedReferenceActionWithScope(
        successorPrepared,
        staleAction,
        Operation::ValidateExpected,
        Operation::ValidateExpected,
        false,
        false,
        false,
        nullptr,
        nullptr,
        false,
        false,
        true,
        &abaContextClaimed,
        &abaOwnerClaimed));
    CHECK(abaContextClaimed);
    CHECK_FALSE(abaOwnerClaimed);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount
        == abaValidateBaseline);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == abaApplyBaseline);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount
        == abaRestoreBaseline);
    CHECK(successor->m_Reference == abaTarget->GetSceneObjectId());
    CHECK(abaWorld.GetMutationRevision() == abaRevision);
    CHECK(Access::InvokePreparedReferenceActionWithScope(
        successorPrepared,
        *successorAction,
        Operation::ValidateExpected,
        Operation::ValidateExpected));
}

TEST_CASE(
    "Reflected mutation reference source observes final staged values before capture",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto referenceIdentity =
        registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "SceneObjectReference");
    REQUIRE(referenceIdentity.has_value());

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const Ant::Scene::SceneObjectId firstTargetId = MakeSceneObjectId();
    const Ant::Scene::SceneObjectId finalTargetId = MakeSceneObjectId();
    const auto owner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "final-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(owner.HasValue());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = owner.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(firstTargetId),
        }).HasValue());
    const Access::RecordingSnapshot firstWrite =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(firstWrite.m_PropertyWrites.size() == 1);
    CHECK(firstWrite.m_PropertyWrites[0].m_bActive);
    CHECK_FALSE(firstWrite.m_PropertyWrites[0].m_Baseline
        .AsSceneObjectReference().m_Id.IsValid());
    CHECK(firstWrite.m_PropertyWrites[0].m_Value
        .AsSceneObjectReference().m_Id == firstTargetId);

    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = owner.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference({}),
        }).HasValue());
    const Access::RecordingSnapshot returnedToBaseline =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(returnedToBaseline.m_PropertyWrites.size() == 1);
    CHECK_FALSE(returnedToBaseline.m_PropertyWrites[0].m_bActive);
    CHECK_FALSE(returnedToBaseline.m_PropertyWrites[0].m_Value
        .AsSceneObjectReference().m_Id.IsValid());

    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = owner.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(finalTargetId),
        }).HasValue());
    const Access::RecordingSnapshot rediverged =
        Access::CaptureRecordingSnapshot(batch);
    REQUIRE(rediverged.m_PropertyWrites.size() == 1);
    CHECK(rediverged.m_PropertyWrites[0].m_bActive);
    CHECK_FALSE(rediverged.m_PropertyWrites[0].m_Baseline
        .AsSceneObjectReference().m_Id.IsValid());
    CHECK(rediverged.m_PropertyWrites[0].m_Value
        .AsSceneObjectReference().m_Id == finalTargetId);

    const auto finalTarget = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "final-reference-target",
            .m_IdClaim =
                Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                    finalTargetId),
        });
    REQUIRE(finalTarget.HasValue());
    REQUIRE(batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = finalTarget.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference({}),
        }).HasValue());
    CHECK(Access::CaptureRecordingSnapshot(batch).m_PropertyWrites.size()
        == 1);
    const auto* const projectedOwner =
        static_cast<const Task4PropertyActor*>(
            batch.ResolveActor(owner.GetValue()));
    REQUIRE(projectedOwner != nullptr);
    REQUIRE(projectedOwner->m_Reference == finalTargetId);
    REQUIRE(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    const auto ownerFact = std::find_if(
        facts.begin(),
        facts.end(),
        [&](const Access::PreparedReferenceFactFingerprint& fact)
        {
            return fact.m_OwnerId == owner.GetValue();
        });
    REQUIRE(ownerFact != facts.end());
    CHECK(ownerFact->m_TargetId == finalTargetId);
    CHECK(ownerFact->m_TargetId != firstTargetId);
    CHECK(ownerFact->m_bHasValidator);
    CHECK(ownerFact->m_bHasPatch);
    const auto nullFact = std::find_if(
        facts.begin(),
        facts.end(),
        [&](const Access::PreparedReferenceFactFingerprint& fact)
        {
            return fact.m_OwnerId == finalTargetId;
        });
    REQUIRE(nullFact != facts.end());
    CHECK_FALSE(nullFact->m_TargetId.IsValid());
    CHECK(nullFact->m_bHasValidator);
    CHECK_FALSE(nullFact->m_bHasPatch);
    CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 2);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 2);

    {
        Ant::Scene::PreparedWorldMutation discarded = std::move(prepared);
    }
    CHECK(Access::GetActiveGeneration(world) == 0);

    Task4PropertyActor::s_ReferenceCaptureCalls = 0;
    Task4PropertyActor::s_ReferenceValidateCount = 0;
    const WorldFingerprint beforeFailure = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBeforeFailure = world.GetMutationRevision();
    const std::size_t contextCheckpoint =
        Access::GetReflectedContextCount(contexts);
    auto failureBegin = world.BeginMutationBatch(&source);
    REQUIRE(failureBegin.HasValue());
    Ant::Scene::WorldMutationBatch failureBatch =
        std::move(failureBegin.GetValue());
    const auto failedOwner = failureBatch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "invalid-final-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(failedOwner.HasValue());
    REQUIRE(failureBatch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = failedOwner.GetValue(),
            .m_Property = *referenceIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference(MakeSceneObjectId()),
        }).HasValue());
    auto failed = std::move(failureBatch).PrepareCommit();
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::PropertyValidationFailed);
    CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == contextCheckpoint);
    CHECK(CaptureWorldFingerprint(world) == beforeFailure);
    CHECK(world.GetMutationRevision() == revisionBeforeFailure);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(failedOwner.GetValue()).IsResolved());
}

TEST_CASE(
    "Reflected mutation reference staging rejects required null without candidate drift",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor(false, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto requiredIdentity =
        registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "RequiredSceneObjectReference");
    REQUIRE(requiredIdentity.has_value());

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto owner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "required-null-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(owner.HasValue());
    const Access::RecordingSnapshot beforeStage =
        Access::CaptureRecordingSnapshot(batch);
    const auto failed = batch.StageAuthoredProperty(
        Ant::Scene::WorldMutationAuthoredProperty{
            .m_TargetId = owner.GetValue(),
            .m_Property = *requiredIdentity,
            .m_Value = Ant::Reflection::PropertyValue::
                FromSceneObjectReference({}),
        });
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::PropertyValidationFailed);
    CHECK(Access::CaptureRecordingSnapshot(batch) == beforeStage);
    const auto* const candidate = static_cast<const Task4PropertyActor*>(
        batch.ResolveActor(owner.GetValue()));
    REQUIRE(candidate != nullptr);
    CHECK_FALSE(candidate->m_RequiredReference.IsValid());
    CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    CHECK(Access::GetActiveGeneration(world) != 0);
    batch.Abort();
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == liveBefore);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(owner.GetValue()).IsResolved());
}

TEST_CASE(
    "Reflected mutation final validation rejects invalid target domains before capture",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor(false, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto referenceIdentity =
        registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "SceneObjectReference");
    REQUIRE(referenceIdentity.has_value());

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto owner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "invalid-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(owner.HasValue());

    const auto expectFailure = [&] (Ant::Scene::SceneObjectId targetId)
    {
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = owner.GetValue(),
                .m_Property = *referenceIdentity,
                .m_Value = Ant::Reflection::PropertyValue::
                    FromSceneObjectReference(targetId),
            }).HasValue());
        const int destructionBeforePrepare =
            Task4PropertyActor::s_DestructionCount;
        const std::size_t contextCheckpoint =
            Access::GetReflectedContextCount(contexts);
        Task4PropertyActor::s_ReferenceCaptureCalls = 0;
        Task4PropertyActor::s_ReferenceValidateCount = 0;
        auto failed = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::PropertyValidationFailed);
        CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
        CHECK(Task4PropertyActor::s_ReferenceValidateCount == 0);
        CHECK(Access::GetReflectedContextCount(contexts)
            == contextCheckpoint);
        CHECK(Task4PropertyActor::s_DestructionCount
            == destructionBeforePrepare + 1);
        CHECK(CaptureWorldFingerprint(world) == liveBefore);
        CHECK(world.GetMutationRevision() == revisionBefore);
        CHECK(Access::GetActiveGeneration(world) == 0);
        CHECK_FALSE(world.GetSceneObjectRegistry()
            .ResolveActor(owner.GetValue()).IsResolved());
        CHECK_FALSE(world.GetSceneObjectRegistry()
            .ResolveActor(targetId).IsResolved());
    };

    SECTION("missing target")
    {
        expectFailure(MakeSceneObjectId());
    }

    SECTION("deleted provisional target")
    {
        const auto target = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "Task4PropertyActor",
                .m_AuthoredName = "deleted-reference-target",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(target.HasValue());
        REQUIRE(batch.StageDelete(target.GetValue()).HasValue());
        expectFailure(target.GetValue());
    }

    SECTION("wrong Actor runtime type")
    {
        const auto target = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "CatalogTestActor",
                .m_AuthoredName = "wrong-type-reference-target",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(target.HasValue());
        expectFailure(target.GetValue());
    }

    SECTION("wrong Component kind")
    {
        const auto component = batch.StageCreate(
            Ant::Scene::WorldMutationComponentCreate{
                .m_OwnerId = owner.GetValue(),
                .m_ReflectedTypeName = "SceneComponent",
                .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        REQUIRE(component.HasValue());
        REQUIRE(batch.SetRoot(
            owner.GetValue(),
            component.GetValue()).HasValue());
        expectFailure(component.GetValue());
    }

    SECTION("target belongs to another World")
    {
        Ant::Scene::World foreignWorld;
        foreignWorld.SetTypeRegistry(&registry);
        REQUIRE(foreignWorld.SetActorTypeCatalog(&catalog));
        const Ant::Scene::ActorHandle foreignHandle =
            foreignWorld.SpawnActor<Task4PropertyActor>(
                "foreign-reference-target");
        const Ant::Scene::Actor* const foreignTarget =
            foreignWorld.ResolveActor(foreignHandle);
        REQUIRE(foreignTarget != nullptr);
        const WorldFingerprint foreignBefore =
            CaptureWorldFingerprint(foreignWorld);
        const std::uint64_t foreignRevision =
            foreignWorld.GetMutationRevision();
        expectFailure(foreignTarget->GetSceneObjectId());
        CHECK(CaptureWorldFingerprint(foreignWorld) == foreignBefore);
        CHECK(foreignWorld.GetMutationRevision() == foreignRevision);
    }
}

TEST_CASE(
    "Reflected mutation final property checks run before reference capture",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor();
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const WorldFingerprint liveBefore = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto owner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "final-property-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(owner.HasValue());
    const auto stage = [&] (
        std::string_view propertyPath,
        Ant::Reflection::PropertyValue value)
    {
        const auto identity = registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            propertyPath);
        REQUIRE(identity.has_value());
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = owner.GetValue(),
                .m_Property = *identity,
                .m_Value = std::move(value),
            }).HasValue());
    };

    SECTION("prepared apply normalization diverges from coalesced value")
    {
        stage(
            "Normalized",
            Ant::Reflection::PropertyValue::FromInt64(5));
        const auto* const candidate =
            static_cast<const Task4PropertyActor*>(
                batch.ResolveActor(owner.GetValue()));
        REQUIRE(candidate != nullptr);
        REQUIRE(candidate->m_Normalized == 6);
    }

    SECTION("final getter returns the wrong PropertyValue type")
    {
        stage(
            "FinalGetter",
            Ant::Reflection::PropertyValue::FromInt64(2));
        Task4PropertyActor::s_FinalPassSequence = 0;
        Task4PropertyActor::s_FinalGetterOrder = 0;
        Task4PropertyActor::s_FinalValidatorOrder = 0;
        Task4PropertyActor::s_bFinalGetterWrongType = true;
    }

    SECTION("later write invalidates an earlier cross-field value")
    {
        stage(
            "CrossFieldValue",
            Ant::Reflection::PropertyValue::FromInt64(90));
        stage(
            "CrossFieldLimit",
            Ant::Reflection::PropertyValue::FromInt64(50));
    }

    const std::size_t contextCheckpoint =
        Access::GetReflectedContextCount(contexts);
    Task4PropertyActor::s_ReferenceCaptureCalls = 0;
    Task4PropertyActor::s_ReferenceValidateCount = 0;
    const int destructionBeforePrepare =
        Task4PropertyActor::s_DestructionCount;
    auto failed = std::move(batch).PrepareCommit();
    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::PropertyValidationFailed);
    CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == contextCheckpoint);
    CHECK(Task4PropertyActor::s_DestructionCount
        == destructionBeforePrepare + 1);
    CHECK(CaptureWorldFingerprint(world) == liveBefore);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK_FALSE(world.GetSceneObjectRegistry()
        .ResolveActor(owner.GetValue()).IsResolved());
    if (Task4PropertyActor::s_bFinalGetterWrongType)
    {
        CHECK(Task4PropertyActor::s_FinalGetterOrder == 1);
        CHECK(Task4PropertyActor::s_FinalValidatorOrder == 0);
    }
}

TEST_CASE(
    "Reflected mutation required references capture non-null values and reject deleted targets",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor(false, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    const auto requiredIdentity =
        registry.ResolveFrozenPropertyIdentity(
            "Task4PropertyActor",
            "RequiredSceneObjectReference");
    REQUIRE(requiredIdentity.has_value());
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto owner = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "required-reference-owner",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    const auto target = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "Task4PropertyActor",
            .m_AuthoredName = "required-reference-target",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(owner.HasValue());
    REQUIRE(target.HasValue());
    const auto stageRequired = [&] (
        Ant::Scene::SceneObjectId ownerId,
        Ant::Scene::SceneObjectId targetId)
    {
        REQUIRE(batch.StageAuthoredProperty(
            Ant::Scene::WorldMutationAuthoredProperty{
                .m_TargetId = ownerId,
                .m_Property = *requiredIdentity,
                .m_Value = Ant::Reflection::PropertyValue::
                    FromSceneObjectReference(targetId),
            }).HasValue());
    };
    stageRequired(owner.GetValue(), target.GetValue());
    stageRequired(target.GetValue(), target.GetValue());

    SECTION("surviving required values produce validators without patches")
    {
        auto preparedResult = std::move(batch).PrepareCommit();
        REQUIRE(preparedResult.HasValue());
        Ant::Scene::PreparedWorldMutation prepared =
            std::move(preparedResult.GetValue());
        const auto facts = Access::CapturePreparedReferenceFacts(prepared);
        REQUIRE(facts.size() == 4);
        const auto ownerRequired = std::find_if(
            facts.begin(),
            facts.end(),
            [&](const Access::PreparedReferenceFactFingerprint& fact)
            {
                return fact.m_OwnerId == owner.GetValue()
                    && fact.m_PropertyPath
                        == "RequiredSceneObjectReference";
            });
        const auto targetRequired = std::find_if(
            facts.begin(),
            facts.end(),
            [&](const Access::PreparedReferenceFactFingerprint& fact)
            {
                return fact.m_OwnerId == target.GetValue()
                    && fact.m_PropertyPath
                        == "RequiredSceneObjectReference";
            });
        REQUIRE(ownerRequired != facts.end());
        REQUIRE(targetRequired != facts.end());
        CHECK(ownerRequired->m_TargetId == target.GetValue());
        CHECK(targetRequired->m_TargetId == target.GetValue());
        CHECK(ownerRequired->m_Policy
            == Ant::Scene::WorldMutationReferencePolicy::Required);
        CHECK(targetRequired->m_Policy
            == Ant::Scene::WorldMutationReferencePolicy::Required);
        CHECK(ownerRequired->m_bHasValidator);
        CHECK(targetRequired->m_bHasValidator);
        CHECK_FALSE(ownerRequired->m_bHasPatch);
        CHECK_FALSE(targetRequired->m_bHasPatch);
    }

    SECTION("deleted required target fails before source capture")
    {
        REQUIRE(batch.StageDelete(target.GetValue()).HasValue());
        Task4PropertyActor::s_ReferenceCaptureCalls = 0;
        const std::size_t checkpoint =
            Access::GetReflectedContextCount(contexts);
        auto failed = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::PropertyValidationFailed);
        CHECK(Task4PropertyActor::s_ReferenceCaptureCalls == 0);
        CHECK(Access::GetReflectedContextCount(contexts) == checkpoint);
        CHECK(Access::GetActiveGeneration(world) == 0);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revisionBefore);
        CHECK_FALSE(world.GetSceneObjectRegistry()
            .ResolveActor(owner.GetValue()).IsResolved());
        CHECK_FALSE(world.GetSceneObjectRegistry()
            .ResolveActor(target.GetValue()).IsResolved());
    }
}

TEST_CASE(
    "Reflected mutation omits references from a completely deleted referring owner closure",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][FinalValidation]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenRegistryWithTask4PropertyActor(false, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(RegisterCatalogTestActor(catalog).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("deleted-reference-owner");
    const Ant::Scene::ActorHandle targetHandle =
        world.SpawnActor<Task4PropertyActor>("surviving-reference-target");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    auto* const target = static_cast<Task4PropertyActor*>(
        world.ResolveActor(targetHandle));
    REQUIRE(owner != nullptr);
    REQUIRE(target != nullptr);
    owner->m_Reference = target->GetSceneObjectId();
    owner->m_RequiredReference = target->GetSceneObjectId();
    target->m_RequiredReference = target->GetSceneObjectId();
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(owner->GetSceneObjectId()).HasValue());
    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    REQUIRE(facts.size() == 2);
    for (const auto& fact : facts)
    {
        CHECK(fact.m_OwnerId == target->GetSceneObjectId());
        CHECK(fact.m_OwnerId != owner->GetSceneObjectId());
    }
    CHECK(Access::GetReflectedContextCount(contexts) == 2);
    {
        Ant::Scene::PreparedWorldMutation discarded = std::move(prepared);
    }
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}

TEST_CASE(
    "Reflected mutation reference source uses only exact captured service provenance",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    g_TwinReferenceCallbacks = {};
    g_ForeignReferenceCaptureCalls = 0;
    Ant::Reflection::TypeRegistry registryA =
        MakeFrozenTwinReferenceRegistry(0);
    Ant::Reflection::TypeRegistry registryB =
        MakeFrozenTwinReferenceRegistry(1);
    REQUIRE(&registryA != &registryB);
    REQUIRE(registryA.GetSchemaFingerprint()
        == registryB.GetSchemaFingerprint());
    REQUIRE(registryA.FindType("Task4PropertyActor")
        ->GetSchemaFingerprint()
        == registryB.FindType("Task4PropertyActor")
            ->GetSchemaFingerprint());

    Ant::Scene::ActorTypeCatalog catalogA;
    Ant::Scene::ActorTypeCatalog catalogB;
    REQUIRE(catalogA.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalogB.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalogA.Freeze(registryA).m_bSuccess);
    REQUIRE(catalogB.Freeze(registryB).m_bSuccess);
    REQUIRE(&catalogA != &catalogB);
    REQUIRE(catalogA.IsCompatibleWith(registryA));
    REQUIRE(catalogB.IsCompatibleWith(registryB));

    Ant::Scene::World world;
    world.SetTypeRegistry(&registryA);
    REQUIRE(world.SetActorTypeCatalog(&catalogA));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("provenance-owner");
    const Ant::Scene::ActorHandle targetHandle =
        world.SpawnActor<Task4PropertyActor>("provenance-target");
    const Ant::Scene::ActorHandle unrelatedHandle =
        world.SpawnActor<Task4PropertyActor>("provenance-change");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    const Ant::Scene::Actor* const target =
        world.ResolveActor(targetHandle);
    const Ant::Scene::Actor* const unrelated =
        world.ResolveActor(unrelatedHandle);
    REQUIRE(owner != nullptr);
    REQUIRE(target != nullptr);
    REQUIRE(unrelated != nullptr);
    owner->m_Reference = target->GetSceneObjectId();
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const Access::RecordingSnapshot captured =
        Access::CaptureRecordingSnapshot(batch);
    CHECK(captured.m_TypeRegistry == &registryA);
    CHECK(captured.m_ActorTypeCatalog == &catalogA);
    REQUIRE(batch.StageDelete(
        unrelated->GetSceneObjectId()).HasValue());
    auto preparedResult = std::move(batch).PrepareCommit();
    REQUIRE(preparedResult.HasValue());
    Ant::Scene::PreparedWorldMutation prepared =
        std::move(preparedResult.GetValue());
    const auto facts = Access::CapturePreparedReferenceFacts(prepared);
    REQUIRE(facts.size() == 2);
    CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 4);
    CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 2);
    CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 2);
    CHECK(g_TwinReferenceCallbacks[1].m_GetterCalls == 0);
    CHECK(g_TwinReferenceCallbacks[1].m_CaptureCalls == 0);
    CHECK(g_TwinReferenceCallbacks[1].m_ValidatorCalls == 0);
    CHECK(g_ForeignReferenceCaptureCalls == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == 2);
    {
        Ant::Scene::PreparedWorldMutation discarded = std::move(prepared);
    }
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}

TEST_CASE(
    "Reflected mutation reference source rejects a missing captured Actor catalog",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    const Ant::Scene::ActorHandle survivorHandle =
        world.SpawnActor("missing-catalog-survivor");
    const Ant::Scene::ActorHandle removedHandle =
        world.SpawnActor("missing-catalog-change");
    const Ant::Scene::Actor* const survivor =
        world.ResolveActor(survivorHandle);
    const Ant::Scene::Actor* const removed =
        world.ResolveActor(removedHandle);
    REQUIRE(survivor != nullptr);
    REQUIRE(removed != nullptr);
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();

    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(Access::GetActiveGeneration(world) != 0);
    REQUIRE(batch.StageDelete(removed->GetSceneObjectId()).HasValue());

    auto failed = std::move(batch).PrepareCommit();

    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(Access::GetActiveExternalAuthorizationIdentity(world) == 0);
    CHECK(Access::GetPhase(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
    CHECK(world.ResolveActor(survivorHandle) == survivor);
    CHECK(world.ResolveActor(removedHandle) == removed);
}

TEST_CASE(
    "Reflected mutation reference source rejects foreign service provenance",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    g_TwinReferenceCallbacks = {};
    g_ForeignReferenceCaptureCalls = 0;
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenTwinReferenceRegistry(0, true);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Task4PropertyActor>("foreign-provenance-owner");
    const Ant::Scene::ActorHandle targetHandle =
        world.SpawnActor<Task4PropertyActor>("foreign-provenance-target");
    const Ant::Scene::ActorHandle unrelatedHandle =
        world.SpawnActor<Task4PropertyActor>("foreign-provenance-change");
    auto* const owner = static_cast<Task4PropertyActor*>(
        world.ResolveActor(ownerHandle));
    const Ant::Scene::Actor* const target = world.ResolveActor(targetHandle);
    const Ant::Scene::Actor* const unrelated =
        world.ResolveActor(unrelatedHandle);
    REQUIRE(owner != nullptr);
    REQUIRE(target != nullptr);
    REQUIRE(unrelated != nullptr);
    owner->m_Reference = target->GetSceneObjectId();
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    const std::size_t checkpoint =
        Access::GetReflectedContextCount(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(
        unrelated->GetSceneObjectId()).HasValue());

    auto failed = std::move(batch).PrepareCommit();

    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 2);
    CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 0);
    CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 1);
    CHECK(g_ForeignReferenceCaptureCalls == 1);
    CHECK(Task4PropertyActor::s_ReferenceValidateCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceApplyCount == 0);
    CHECK(Task4PropertyActor::s_ReferenceRestoreCount == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == checkpoint);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}

TEST_CASE(
    "Reflected mutation reference source rejects unfrozen and unknown runtime provenance",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    g_TwinReferenceCallbacks = {};

    SECTION("unfrozen captured registry")
    {
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        REQUIRE_FALSE(registry.IsFrozen());
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        const Ant::Scene::ActorHandle survivor =
            world.SpawnActor("unfrozen-survivor");
        const Ant::Scene::ActorHandle removed =
            world.SpawnActor("unfrozen-change");
        const Ant::Scene::Actor* const removedActor =
            world.ResolveActor(removed);
        REQUIRE(world.ResolveActor(survivor) != nullptr);
        REQUIRE(removedActor != nullptr);
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
        Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageDelete(
            removedActor->GetSceneObjectId()).HasValue());
        auto failed = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
        CHECK(Access::GetReflectedContextCount(contexts) == 0);
        CHECK(Access::GetActiveGeneration(world) == 0);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revisionBefore);
    }

    SECTION("unknown retained Actor runtime type")
    {
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenTwinReferenceRegistry(0);
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(catalog.RegisterType<Task4PropertyActor>(
            "Task4PropertyActor",
            &MakeTask4PropertyActor).m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const Ant::Scene::ActorHandle unknown =
            world.SpawnActor<UnknownReferenceActor>(
                "unknown-runtime-survivor");
        const Ant::Scene::ActorHandle removed =
            world.SpawnActor<Task4PropertyActor>(
                "unknown-runtime-change");
        const Ant::Scene::Actor* const removedActor =
            world.ResolveActor(removed);
        REQUIRE(world.ResolveActor(unknown) != nullptr);
        REQUIRE(removedActor != nullptr);
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
        Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageDelete(
            removedActor->GetSceneObjectId()).HasValue());
        auto failed = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
        CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 0);
        CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 0);
        CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 0);
        CHECK(Access::GetReflectedContextCount(contexts) == 0);
        CHECK(Access::GetActiveGeneration(world) == 0);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revisionBefore);
    }

    SECTION("unknown retained Component runtime type rolls back partial capture")
    {
        Ant::Reflection::TypeRegistry registry =
            MakeFrozenTwinReferenceRegistry(0);
        Ant::Scene::ActorTypeCatalog catalog;
        REQUIRE(catalog.RegisterType<Task4PropertyActor>(
            "Task4PropertyActor",
            &MakeTask4PropertyActor).m_bSuccess);
        REQUIRE(catalog.Freeze(registry).m_bSuccess);
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        REQUIRE(world.SetActorTypeCatalog(&catalog));
        const Ant::Scene::ActorHandle ownerHandle =
            world.SpawnActor<Task4PropertyActor>(
                "unknown-component-owner");
        const Ant::Scene::ActorHandle removed =
            world.SpawnActor<Task4PropertyActor>(
                "unknown-component-change");
        Ant::Scene::Actor* const owner = world.ResolveActor(ownerHandle);
        const Ant::Scene::Actor* const removedActor =
            world.ResolveActor(removed);
        REQUIRE(owner != nullptr);
        REQUIRE(removedActor != nullptr);
        UnknownReferenceComponent& unknown =
            owner->AddComponent<UnknownReferenceComponent>();
        REQUIRE(unknown.GetOwner() == owner);
        const WorldFingerprint before = CaptureWorldFingerprint(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();
        Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
        Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
        auto begin = world.BeginMutationBatch(&source);
        REQUIRE(begin.HasValue());
        Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
        REQUIRE(batch.StageDelete(
            removedActor->GetSceneObjectId()).HasValue());
        auto failed = std::move(batch).PrepareCommit();
        REQUIRE_FALSE(failed.HasValue());
        CHECK(failed.GetError()
            == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
        CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 2);
        CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 1);
        CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 1);
        CHECK(Access::GetReflectedContextCount(contexts) == 0);
        CHECK(Access::GetActiveGeneration(world) == 0);
        CHECK(CaptureWorldFingerprint(world) == before);
        CHECK(world.GetMutationRevision() == revisionBefore);
    }
}

TEST_CASE(
    "Reflected mutation reference source rejects equivalent substituted services",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    g_TwinReferenceCallbacks = {};
    Ant::Reflection::TypeRegistry registryA =
        MakeFrozenTwinReferenceRegistry(0);
    Ant::Reflection::TypeRegistry registryB =
        MakeFrozenTwinReferenceRegistry(1);
    REQUIRE(registryA.GetSchemaFingerprint()
        == registryB.GetSchemaFingerprint());
    Ant::Scene::ActorTypeCatalog catalogA;
    Ant::Scene::ActorTypeCatalog catalogB;
    REQUIRE(catalogA.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalogB.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalogA.Freeze(registryA).m_bSuccess);
    REQUIRE(catalogB.Freeze(registryB).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registryA);
    REQUIRE(world.SetActorTypeCatalog(&catalogA));
    const Ant::Scene::ActorHandle survivor =
        world.SpawnActor<Task4PropertyActor>(
            "substituted-service-survivor");
    const Ant::Scene::ActorHandle removed =
        world.SpawnActor<Task4PropertyActor>(
            "substituted-service-change");
    const Ant::Scene::Actor* const removedActor =
        world.ResolveActor(removed);
    REQUIRE(world.ResolveActor(survivor) != nullptr);
    REQUIRE(removedActor != nullptr);
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(
        removedActor->GetSceneObjectId()).HasValue());
    REQUIRE(Access::SubstituteBatchCapturedServicesForTest(
        batch,
        registryB,
        catalogB));

    auto failed = std::move(batch).PrepareCommit();

    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::StateDiverged);
    CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 0);
    CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 0);
    CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 0);
    CHECK(g_TwinReferenceCallbacks[1].m_GetterCalls == 0);
    CHECK(g_TwinReferenceCallbacks[1].m_CaptureCalls == 0);
    CHECK(g_TwinReferenceCallbacks[1].m_ValidatorCalls == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}

TEST_CASE(
    "Reflected mutation reference source rejects incompatible captured registry and catalog provenance",
    "[Scene][Authoring][MutationBatch][Task4B][ReflectedReferences][Provenance]")
{
    using Access = Ant::Scene::WorldMutationBatchTestAccess;
    Task4PropertyStaticReset reset;
    g_TwinReferenceCallbacks = {};
    Ant::Reflection::TypeRegistry registry =
        MakeFrozenTwinReferenceRegistry(0);
    Ant::Reflection::TypeRegistry incompatibleRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(incompatibleRegistry)
        .m_bSuccess);
    REQUIRE(incompatibleRegistry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<Task4PropertyActor>(
        "Task4PropertyActor",
        &MakeTask4PropertyActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    REQUIRE_FALSE(catalog.IsCompatibleWith(incompatibleRegistry));
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle survivor =
        world.SpawnActor<Task4PropertyActor>(
            "incompatible-service-survivor");
    const Ant::Scene::ActorHandle removed =
        world.SpawnActor<Task4PropertyActor>(
            "incompatible-service-change");
    const Ant::Scene::Actor* const removedActor =
        world.ResolveActor(removed);
    REQUIRE(world.ResolveActor(survivor) != nullptr);
    REQUIRE(removedActor != nullptr);
    const WorldFingerprint before = CaptureWorldFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
    Ant::Scene::ReflectedWorldMutationReferenceSource source(contexts);
    auto begin = world.BeginMutationBatch(&source);
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    REQUIRE(batch.StageDelete(
        removedActor->GetSceneObjectId()).HasValue());
    const Access::CapturedServices originalServices =
        Access::OverrideCapturedServicesForTest(
            batch,
            incompatibleRegistry,
            catalog);
    REQUIRE(originalServices.m_bApplied);

    auto failed = std::move(batch).PrepareCommit();
    Access::RestoreWorldServicesForTest(world, originalServices);

    REQUIRE_FALSE(failed.HasValue());
    CHECK(failed.GetError()
        == Ant::Scene::WorldMutationError::ReferenceCaptureFailed);
    CHECK(g_TwinReferenceCallbacks[0].m_GetterCalls == 0);
    CHECK(g_TwinReferenceCallbacks[0].m_CaptureCalls == 0);
    CHECK(g_TwinReferenceCallbacks[0].m_ValidatorCalls == 0);
    CHECK(Access::GetReflectedContextCount(contexts) == 0);
    CHECK(Access::GetActiveGeneration(world) == 0);
    CHECK(CaptureWorldFingerprint(world) == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}
