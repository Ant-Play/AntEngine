#include "ActorTypeCatalog.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "StaticMeshComponent.h"
#include "TypeInfo.h"
#include "World.h"
#include "WorldAuthoringSnapshot.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "TestSupport/WorldAuthoringSnapshotTestAccess.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <limits>
#include <span>
#include <string>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <vector>

static_assert(!std::is_default_constructible_v<
    Ant::Scene::WorldAuthoringSnapshot>);
static_assert(!std::is_copy_constructible_v<
    Ant::Scene::WorldAuthoringSnapshot>);
static_assert(!std::is_copy_assignable_v<
    Ant::Scene::WorldAuthoringSnapshot>);
static_assert(std::is_nothrow_move_constructible_v<
    Ant::Scene::WorldAuthoringSnapshot>);
static_assert(std::is_nothrow_move_assignable_v<
    Ant::Scene::WorldAuthoringSnapshot>);

static_assert(std::is_same_v<
    decltype(std::declval<const Ant::Scene::WorldAuthoringSnapshot&>()
        .GetActors()),
    std::span<const Ant::Scene::WorldAuthoringSnapshotActor>>);
static_assert(std::is_same_v<
    decltype(std::declval<const Ant::Scene::WorldAuthoringSnapshot&>()
        .GetComponents()),
    std::span<const Ant::Scene::WorldAuthoringSnapshotComponent>>);
static_assert(std::is_same_v<
    decltype(std::declval<const Ant::Scene::WorldAuthoringSnapshot&>()
        .GetGlobalComponentOrder()),
    std::span<const Ant::Scene::SceneObjectId>>);

static_assert(noexcept(
    std::declval<const Ant::Scene::World&>().CaptureAuthoringSnapshot(
        std::declval<const Ant::Reflection::TypeRegistry&>(),
        std::declval<const Ant::Scene::ActorTypeCatalog&>())));
static_assert(noexcept(
    std::declval<const Ant::Scene::World&>().ValidateAuthoringSnapshot(
        std::declval<const Ant::Scene::WorldAuthoringSnapshot&>())));

namespace
{
    class SnapshotFactoryComponent final : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotDualFactoryActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotNullFactoryComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotWrongFactoryComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotThrowingFactoryComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotPoisonedFactoryComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotMismatchedGetterComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotFailedGetterComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotThrowingGetterComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotNullFactoryActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotWrongFactoryActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotThrowingFactoryActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotPoisonedFactoryActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotMatrixPoisonComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    class SnapshotUnknownGraphActor final : public Ant::Scene::Actor
    {
    public:
        using Actor::Actor;
    };

    class SnapshotUnknownGraphComponent final
        : public Ant::Scene::ActorComponent
    {
    };

    class SnapshotStateAdvancingGetterComponent final
        : public Ant::Scene::SceneComponent
    {
    };

    std::size_t g_SnapshotFactoryCalls = 0;
    Ant::Scene::WorldAuthoringSnapshotTestAccess::DetachedActorPoison
        g_SnapshotActorPoison{};
    Ant::Scene::WorldAuthoringSnapshotTestAccess::DetachedComponentPoison
        g_SnapshotComponentPoison{};
    Ant::Scene::World* g_SnapshotPoisonWorld = nullptr;
    Ant::Scene::Actor* g_SnapshotPoisonActor = nullptr;
    Ant::Scene::SceneComponent* g_SnapshotPoisonSceneComponent = nullptr;
    Ant::Scene::World* g_SnapshotGetterWorld = nullptr;
    std::size_t g_SnapshotGetterCalls = 0;
    bool g_bSnapshotGetterBatchAccepted = false;

    Ant::Reflection::PropertyAccessResult ReadSnapshotStateAdvancingValue(
        const void*)
    {
        ++g_SnapshotGetterCalls;
        g_bSnapshotGetterBatchAccepted = false;
        if (g_SnapshotGetterWorld != nullptr)
        {
            auto begin = g_SnapshotGetterWorld->BeginMutationBatch();
            if (begin.HasValue())
            {
                begin.GetValue().Abort();
                g_bSnapshotGetterBatchAccepted = true;
            }
        }
        return Ant::Reflection::PropertyAccessResult::Success(
            Ant::Reflection::PropertyValue::FromDouble(42.0));
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent> MakeSnapshotFactoryComponent()
    {
        ++g_SnapshotFactoryCalls;
        return Ant::MakeUnique<SnapshotFactoryComponent>();
    }

    Ant::Reflection::TypeInfo MakeSnapshotFactoryComponentType()
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<SnapshotFactoryComponent>(),
            "SnapshotFactoryComponent",
            "Test",
            sizeof(SnapshotFactoryComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::SceneComponent>(),
            "SceneComponent");
        type.SetConstructible(true);
        return type;
    }

    Ant::Reflection::TypeInfo MakeSnapshotDualFactoryActorType()
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<SnapshotDualFactoryActor>(),
            "SnapshotDualFactoryActor",
            "Test",
            sizeof(SnapshotDualFactoryActor));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        type.SetConstructible(true);
        return type;
    }

    template <typename TActor>
    Ant::Reflection::TypeInfo MakeSnapshotActorType(
        std::string reflectedName)
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<TActor>(),
            std::move(reflectedName),
            "Test",
            sizeof(TActor));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        type.SetConstructible(true);
        return type;
    }

    template <typename TComponent>
    Ant::Reflection::TypeInfo MakeSnapshotComponentType(
        std::string reflectedName)
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<TComponent>(),
            std::move(reflectedName),
            "Test",
            sizeof(TComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::SceneComponent>(),
            "SceneComponent");
        type.SetConstructible(true);
        return type;
    }

    template <typename TComponent>
    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotCanonicalComponent()
    {
        return Ant::MakeUnique<TComponent>();
    }

    template <typename TComponent>
    Ant::Reflection::TypeInfo MakeSnapshotGetterProbeType(
        std::string reflectedName,
        Ant::Reflection::PropertyInfo::Getter getter)
    {
        Ant::Reflection::TypeInfo type =
            MakeSnapshotComponentType<TComponent>(reflectedName);
        type.AddProperty(Ant::Reflection::PropertyInfo(
            "ProbeValue",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Serializable
                | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            std::move(getter),
            Ant::Reflection::PropertyInfo::Setter{},
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Probe Value",
                .m_Category = "Test",
            }));
        return type;
    }

    bool RegisterSnapshotStateAdvancingGetterComponent(
        Ant::Reflection::TypeRegistry& registry)
    {
        return Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = MakeSnapshotGetterProbeType<
                    SnapshotStateAdvancingGetterComponent>(
                        "SnapshotStateAdvancingGetterComponent",
                        &ReadSnapshotStateAdvancingValue),
                .m_RuntimeType = std::type_index(
                    typeid(SnapshotStateAdvancingGetterComponent)),
                .m_Factory = &MakeSnapshotCanonicalComponent<
                    SnapshotStateAdvancingGetterComponent>,
            }).m_bSuccess;
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotNullFactoryComponent()
    {
        return nullptr;
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotWrongFactoryComponent()
    {
        return Ant::MakeUnique<Ant::Scene::SceneComponent>();
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotThrowingFactoryComponent()
    {
        throw std::runtime_error("snapshot throwing component factory");
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotPoisonedFactoryComponent()
    {
        auto component =
            Ant::MakeUnique<SnapshotPoisonedFactoryComponent>();
        Ant::Scene::WorldAuthoringSnapshotTestAccess::
            SetComponentRegistered(*component, true);
        return component;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotOrdinaryActor(
        std::string authoredName)
    {
        auto actor = Ant::MakeUnique<SnapshotDualFactoryActor>(
            std::move(authoredName));
        actor->AddComponent<Ant::Scene::SceneComponent>();
        return actor;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotDetachedActor(
        std::string authoredName)
    {
        return Ant::MakeUnique<SnapshotDualFactoryActor>(
            std::move(authoredName));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotNullFactoryActor(
        std::string)
    {
        return nullptr;
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotWrongFactoryActor(
        std::string authoredName)
    {
        return Ant::MakeUnique<Ant::Scene::Actor>(
            std::move(authoredName));
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotThrowingFactoryActor(
        std::string)
    {
        throw std::runtime_error("snapshot throwing actor factory");
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeSnapshotPoisonedFactoryActor(
        std::string authoredName)
    {
        auto actor = Ant::MakeUnique<SnapshotPoisonedFactoryActor>(
            std::move(authoredName));
        Ant::Scene::WorldAuthoringSnapshotTestAccess::
            PoisonDetachedActorShell(
                *actor,
                g_SnapshotActorPoison,
                g_SnapshotPoisonWorld,
                g_SnapshotPoisonSceneComponent);
        return actor;
    }

    Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSnapshotMatrixPoisonComponent()
    {
        auto component = Ant::MakeUnique<SnapshotMatrixPoisonComponent>();
        Ant::Scene::WorldAuthoringSnapshotTestAccess::
            PoisonDetachedComponentShell(
                *component,
                g_SnapshotComponentPoison,
                g_SnapshotPoisonActor,
                g_SnapshotPoisonSceneComponent);
        return component;
    }

    Ant::Scene::Actor& RequireSnapshotActor(
        Ant::Scene::World& world,
        Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* const actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }

    struct SnapshotSerializableDefault final
    {
        std::string m_Path;
        Ant::Reflection::PropertyValue m_Value;
    };

    std::vector<SnapshotSerializableDefault>
    CaptureSnapshotSerializableDefaults(
        const Ant::Reflection::TypeRegistry& registry,
        std::string_view reflectedTypeName,
        const void* exactObject)
    {
        std::vector<SnapshotSerializableDefault> defaults(std::size_t{0});
        const Ant::Reflection::TypeInfo* current =
            registry.FindType(reflectedTypeName);
        REQUIRE(current != nullptr);
        const std::size_t maximumDepth = registry.GetTypes().size();
        for (std::size_t depth = 0; depth <= maximumDepth; ++depth)
        {
            for (const Ant::Reflection::PropertyInfo& property :
                current->GetProperties())
            {
                if (!property.HasFlag(
                        Ant::Reflection::PropertyFlags::Serializable))
                {
                    continue;
                }
                const Ant::Reflection::PropertyAccessResult value =
                    property.GetValue(exactObject);
                INFO("property := " << current->GetName() << "."
                    << property.GetName());
                REQUIRE(value.m_bSuccess);
                REQUIRE(value.m_Value.GetType() == property.GetValueType());
                defaults.push_back(SnapshotSerializableDefault{
                    .m_Path = current->GetName() + "." + property.GetName(),
                    .m_Value = value.m_Value,
                });
            }
            if (!current->GetBaseType().has_value())
            {
                return defaults;
            }
            current = registry.FindType(*current->GetBaseType());
            REQUIRE(current != nullptr);
        }
        FAIL("reflection inheritance depth exceeded the frozen registry size");
        return defaults;
    }

    void CheckSnapshotSerializableDefaultsEqual(
        const std::vector<SnapshotSerializableDefault>& lhs,
        const std::vector<SnapshotSerializableDefault>& rhs)
    {
        REQUIRE(lhs.size() == rhs.size());
        for (std::size_t index = 0; index < lhs.size(); ++index)
        {
            INFO("property := " << lhs[index].m_Path);
            CHECK(lhs[index].m_Path == rhs[index].m_Path);
            CHECK(lhs[index].m_Value.IsSemanticallyEqual(rhs[index].m_Value));
        }
    }
}

TEST_CASE(
    "Scene authoring snapshot and detached type APIs expose the Task 3F contract",
    "[Scene][Authoring][Snapshot][Task3F][Contract]")
{
    Ant::Reflection::TypeRegistry registry;

    CHECK(Ant::Scene::FindSceneComponentTypeDescriptor(
        registry,
        "missing") == nullptr);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "missing") == nullptr);
}

TEST_CASE(
    "Actor type catalog pins the exact frozen registry origin",
    "[Scene][Authoring][Snapshot][Task3F][Services]")
{
    Ant::Reflection::TypeRegistry registryA;
    Ant::Reflection::TypeRegistry registryB;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryA).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryB).m_bSuccess);
    REQUIRE(registryA.Freeze().m_bSuccess);
    REQUIRE(registryB.Freeze().m_bSuccess);

    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registryA).m_bSuccess);
    CHECK(catalog.IsFrozenAgainst(registryA));
    CHECK_FALSE(catalog.IsFrozenAgainst(registryB));
    CHECK(catalog.IsCompatibleWith(registryA));
    CHECK(catalog.IsCompatibleWith(registryB));

    CHECK(catalog.Freeze(registryA).m_bSuccess);
    const Ant::Reflection::RegistrationResult rebound =
        catalog.Freeze(registryB);
    CHECK_FALSE(rebound.m_bSuccess);
    CHECK(catalog.IsFrozenAgainst(registryA));
    CHECK_FALSE(catalog.IsFrozenAgainst(registryB));

    Ant::Scene::World exactWorld;
    exactWorld.SetTypeRegistry(&registryA);
    CHECK(exactWorld.SetActorTypeCatalog(&catalog));
    CHECK(exactWorld.GetActorTypeCatalog() == &catalog);
    exactWorld.SetTypeRegistry(&registryB);
    CHECK(exactWorld.GetTypeRegistry() == &registryB);
    CHECK(exactWorld.GetActorTypeCatalog() == nullptr);

    Ant::Scene::World twinWorld;
    twinWorld.SetTypeRegistry(&registryB);
    CHECK_FALSE(twinWorld.SetActorTypeCatalog(&catalog));
    CHECK(twinWorld.GetActorTypeCatalog() == nullptr);
}

TEST_CASE(
    "Scene component type queries do not construct and detached load uses the canonical factory",
    "[Scene][Authoring][Snapshot][Task3F][Factory]")
{
    g_SnapshotFactoryCalls = 0;
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotFactoryComponentType(),
            .m_RuntimeType = std::type_index(typeid(SnapshotFactoryComponent)),
            .m_Factory = &MakeSnapshotFactoryComponent,
        }).m_bSuccess);

    CHECK(Ant::Scene::FindSceneComponentTypeDescriptor(
        registry,
        "SnapshotFactoryComponent") == nullptr);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotFactoryComponent") == nullptr);
    CHECK(g_SnapshotFactoryCalls == 0);

    REQUIRE(registry.Freeze().m_bSuccess);
    const Ant::Scene::SceneComponentTypeDescriptor* const descriptor =
        Ant::Scene::FindSceneComponentTypeDescriptor(
            registry,
            "SnapshotFactoryComponent");
    REQUIRE(descriptor != nullptr);
    CHECK(descriptor->GetReflectedTypeName() == "SnapshotFactoryComponent");
    CHECK(descriptor->GetTypeId()
        == Ant::Reflection::TypeId::For<SnapshotFactoryComponent>());
    CHECK(descriptor->GetRuntimeType()
        == std::type_index(typeid(SnapshotFactoryComponent)));
    CHECK(g_SnapshotFactoryCalls == 0);

    Ant::UniquePtr<Ant::Scene::ActorComponent> component =
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "SnapshotFactoryComponent");
    REQUIRE(component != nullptr);
    REQUIRE(dynamic_cast<SnapshotFactoryComponent*>(component.get()) != nullptr);
    CHECK(g_SnapshotFactoryCalls == 1);
    CHECK(Ant::Scene::FindSceneComponentTypeDescriptor(
        registry,
        *component) == descriptor);
    CHECK(component->GetOwner() == nullptr);
    CHECK_FALSE(component->GetHandle().IsValid());
    CHECK(component->GetSceneObjectId().IsValid());
    CHECK(component->IsActive());

    const auto* const sceneComponent =
        dynamic_cast<const Ant::Scene::SceneComponent*>(component.get());
    REQUIRE(sceneComponent != nullptr);
    CHECK(sceneComponent->GetAttachParent() == nullptr);
    CHECK(sceneComponent->GetAttachChildCount() == 0);
}

TEST_CASE(
    "Actor authored creation and detached restore use distinct canonical factories",
    "[Scene][Authoring][Snapshot][Task3F][Factory][Actor]")
{
    using BatchAccess = Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeSnapshotDualFactoryActorType()).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<SnapshotDualFactoryActor>(
        "SnapshotDualFactoryActor",
        &MakeSnapshotOrdinaryActor,
        &MakeSnapshotDetachedActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::Actor> ordinary = catalog.CreateActor(
        "SnapshotDualFactoryActor",
        "ordinary detached probe");
    REQUIRE(ordinary != nullptr);
    CHECK(ordinary->GetComponentCount() == 1);
    Ant::UniquePtr<Ant::Scene::Actor> detached =
        catalog.CreateDetachedActorShell(
            "SnapshotDualFactoryActor",
            "canonical detached shell");
    REQUIRE(detached != nullptr);
    REQUIRE(dynamic_cast<SnapshotDualFactoryActor*>(detached.Get())
        != nullptr);
    CHECK(detached->GetName() == "canonical detached shell");
    CHECK(detached->GetComponentCount() == 0);
    CHECK(detached->GetWorld() == nullptr);
    CHECK_FALSE(detached->GetHandle().IsValid());

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ordinaryHandle = world.SpawnActorByType(
        "SnapshotDualFactoryActor",
        "ordinary authored actor");
    Ant::Scene::Actor* const ordinaryActor =
        world.ResolveActor(ordinaryHandle);
    REQUIRE(ordinaryActor != nullptr);
    CHECK(ordinaryActor->GetComponentCount() == 1);

    const Ant::Scene::SceneObjectId restoredId =
        Ant::Scene::SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
    const Ant::Scene::ActorHandle restoredHandle =
        world.SpawnActorByTypeWithId(
            "SnapshotDualFactoryActor",
            "restored detached actor",
            restoredId);
    Ant::Scene::Actor* const restoredActor =
        world.ResolveActor(restoredHandle);
    REQUIRE(restoredActor != nullptr);
    CHECK(restoredActor->GetSceneObjectId() == restoredId);
    CHECK(restoredActor->GetComponentCount() == 0);

    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());
    const auto staged = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "SnapshotDualFactoryActor",
            .m_AuthoredName = "replayed detached actor",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE(staged.HasValue());
    Ant::Scene::Actor* const stagedActor =
        BatchAccess::ResolveMutableActor(batch, staged.GetValue());
    REQUIRE(stagedActor != nullptr);
    CHECK(stagedActor->GetComponentCount() == 0);
    batch.Abort();
}

TEST_CASE(
    "Component detached construction rejects bad factories through one canonical gate",
    "[Scene][Authoring][Snapshot][Task3F][Factory][Component][Failure]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotComponentType<
                SnapshotNullFactoryComponent>(
                    "SnapshotNullFactoryComponent"),
            .m_RuntimeType =
                std::type_index(typeid(SnapshotNullFactoryComponent)),
            .m_Factory = &MakeSnapshotNullFactoryComponent,
        }).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotComponentType<
                SnapshotWrongFactoryComponent>(
                    "SnapshotWrongFactoryComponent"),
            .m_RuntimeType =
                std::type_index(typeid(SnapshotWrongFactoryComponent)),
            .m_Factory = &MakeSnapshotWrongFactoryComponent,
        }).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotComponentType<
                SnapshotThrowingFactoryComponent>(
                    "SnapshotThrowingFactoryComponent"),
            .m_RuntimeType =
                std::type_index(typeid(SnapshotThrowingFactoryComponent)),
            .m_Factory = &MakeSnapshotThrowingFactoryComponent,
        }).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotComponentType<
                SnapshotPoisonedFactoryComponent>(
                    "SnapshotPoisonedFactoryComponent"),
            .m_RuntimeType =
                std::type_index(typeid(SnapshotPoisonedFactoryComponent)),
            .m_Factory = &MakeSnapshotPoisonedFactoryComponent,
        }).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotNullFactoryComponent") == nullptr);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        registry,
        "SnapshotNullFactoryComponent") == nullptr);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotWrongFactoryComponent") == nullptr);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        registry,
        "SnapshotWrongFactoryComponent") == nullptr);
    CHECK_THROWS_AS(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "SnapshotThrowingFactoryComponent"),
        std::runtime_error);
    CHECK_THROWS_AS(
        Ant::Scene::CreateComponentByTypeName(
            registry,
            "SnapshotThrowingFactoryComponent"),
        std::runtime_error);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotPoisonedFactoryComponent") == nullptr);
    CHECK(Ant::Scene::CreateComponentByTypeName(
        registry,
        "SnapshotPoisonedFactoryComponent") == nullptr);
}

TEST_CASE(
    "Component detached construction validates every Serializable default getter",
    "[Scene][Authoring][Snapshot][Task3F][Factory][Component][Defaults]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotGetterProbeType<
                SnapshotMismatchedGetterComponent>(
                    "SnapshotMismatchedGetterComponent",
                    [](const void*)
                    {
                        return Ant::Reflection::PropertyAccessResult::Success(
                            Ant::Reflection::PropertyValue::FromString(
                                "wrong type"));
                    }),
            .m_RuntimeType = std::type_index(
                typeid(SnapshotMismatchedGetterComponent)),
            .m_Factory = &MakeSnapshotCanonicalComponent<
                SnapshotMismatchedGetterComponent>,
        }).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotGetterProbeType<
                SnapshotFailedGetterComponent>(
                    "SnapshotFailedGetterComponent",
                    [](const void*)
                    {
                        return Ant::Reflection::PropertyAccessResult::Failure(
                            "deliberate getter failure");
                    }),
            .m_RuntimeType = std::type_index(
                typeid(SnapshotFailedGetterComponent)),
            .m_Factory = &MakeSnapshotCanonicalComponent<
                SnapshotFailedGetterComponent>,
        }).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotGetterProbeType<
                SnapshotThrowingGetterComponent>(
                    "SnapshotThrowingGetterComponent",
                    [](const void*) -> Ant::Reflection::PropertyAccessResult
                    {
                        throw std::runtime_error(
                            "deliberate getter exception");
                    }),
            .m_RuntimeType = std::type_index(
                typeid(SnapshotThrowingGetterComponent)),
            .m_Factory = &MakeSnapshotCanonicalComponent<
                SnapshotThrowingGetterComponent>,
        }).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotMismatchedGetterComponent") == nullptr);
    CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
        registry,
        "SnapshotFailedGetterComponent") == nullptr);
    CHECK_THROWS_AS(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "SnapshotThrowingGetterComponent"),
        std::runtime_error);
    CHECK_THROWS_AS(
        Ant::Scene::CreateComponentByTypeName(
            registry,
            "SnapshotThrowingGetterComponent"),
        std::runtime_error);
}

TEST_CASE(
    "Canonical Actor and Component shells expose deterministic Serializable defaults",
    "[Scene][Authoring][Snapshot][Task3F][Factory][Defaults]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::UniquePtr<Ant::Scene::Actor> actorA =
        catalog.CreateDetachedActorShell("Actor", "deterministic actor");
    Ant::UniquePtr<Ant::Scene::Actor> actorB =
        catalog.CreateDetachedActorShell("Actor", "deterministic actor");
    REQUIRE(actorA != nullptr);
    REQUIRE(actorB != nullptr);
    CHECK(actorA->GetWorld() == nullptr);
    CHECK(actorB->GetWorld() == nullptr);
    CHECK_FALSE(actorA->GetHandle().IsValid());
    CHECK_FALSE(actorB->GetHandle().IsValid());
    CHECK(actorA->GetComponentCount() == 0);
    CHECK(actorB->GetComponentCount() == 0);
    CheckSnapshotSerializableDefaultsEqual(
        CaptureSnapshotSerializableDefaults(registry, "Actor", actorA.Get()),
        CaptureSnapshotSerializableDefaults(registry, "Actor", actorB.Get()));

    constexpr std::array componentTypes{
        "SceneComponent",
        "StaticMeshComponent",
        "CameraComponent",
        "DirectionalLightComponent",
    };
    for (const std::string_view reflectedTypeName : componentTypes)
    {
        INFO("component type := " << reflectedTypeName);
        Ant::UniquePtr<Ant::Scene::ActorComponent> componentA =
            Ant::Scene::CreateDetachedComponentForSceneLoad(
                registry,
                reflectedTypeName);
        Ant::UniquePtr<Ant::Scene::ActorComponent> componentB =
            Ant::Scene::CreateDetachedComponentForSceneLoad(
                registry,
                reflectedTypeName);
        REQUIRE(componentA != nullptr);
        REQUIRE(componentB != nullptr);
        CHECK(componentA->GetOwner() == nullptr);
        CHECK(componentB->GetOwner() == nullptr);
        CHECK_FALSE(componentA->GetHandle().IsValid());
        CHECK_FALSE(componentB->GetHandle().IsValid());
        CheckSnapshotSerializableDefaultsEqual(
            CaptureSnapshotSerializableDefaults(
                registry,
                reflectedTypeName,
                componentA.Get()),
            CaptureSnapshotSerializableDefaults(
                registry,
                reflectedTypeName,
                componentB.Get()));
    }
}

TEST_CASE(
    "Canonical detached factories reject every hidden state poison before publication",
    "[Scene][Authoring][Snapshot][Task3F][Factory][HiddenState]")
{
    using Access = Ant::Scene::WorldAuthoringSnapshotTestAccess;
    using ActorPoison = Access::DetachedActorPoison;
    using ComponentPoison = Access::DetachedComponentPoison;
    using BatchAccess = Ant::Scene::WorldMutationBatchTestAccess;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeSnapshotActorType<SnapshotNullFactoryActor>(
            "SnapshotNullFactoryActor")).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeSnapshotActorType<SnapshotWrongFactoryActor>(
            "SnapshotWrongFactoryActor")).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeSnapshotActorType<SnapshotThrowingFactoryActor>(
            "SnapshotThrowingFactoryActor")).m_bSuccess);
    REQUIRE(registry.RegisterType(
        MakeSnapshotActorType<SnapshotPoisonedFactoryActor>(
            "SnapshotPoisonedFactoryActor")).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneComponentReflection(
        registry,
        Ant::Scene::SceneComponentReflectionDescriptor{
            .m_TypeInfo = MakeSnapshotComponentType<
                SnapshotMatrixPoisonComponent>(
                    "SnapshotMatrixPoisonComponent"),
            .m_RuntimeType = std::type_index(
                typeid(SnapshotMatrixPoisonComponent)),
            .m_Factory = &MakeSnapshotMatrixPoisonComponent,
        }).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);

    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.RegisterType<SnapshotNullFactoryActor>(
        "SnapshotNullFactoryActor",
        &MakeSnapshotNullFactoryActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<SnapshotWrongFactoryActor>(
        "SnapshotWrongFactoryActor",
        &MakeSnapshotWrongFactoryActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<SnapshotThrowingFactoryActor>(
        "SnapshotThrowingFactoryActor",
        &MakeSnapshotThrowingFactoryActor).m_bSuccess);
    REQUIRE(catalog.RegisterType<SnapshotPoisonedFactoryActor>(
        "SnapshotPoisonedFactoryActor",
        &MakeSnapshotPoisonedFactoryActor).m_bSuccess);
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World poisonWorld;
    Ant::Scene::Actor poisonOwner("poison owner");
    Ant::Scene::SceneComponent poisonTopology;
    g_SnapshotPoisonWorld = &poisonWorld;
    g_SnapshotPoisonActor = &poisonOwner;
    g_SnapshotPoisonSceneComponent = &poisonTopology;

    CHECK(catalog.CreateDetachedActorShell(
        "SnapshotNullFactoryActor",
        "null") == nullptr);
    CHECK(catalog.CreateDetachedActorShell(
        "SnapshotWrongFactoryActor",
        "wrong") == nullptr);
    CHECK_THROWS_AS(
        catalog.CreateDetachedActorShell(
            "SnapshotThrowingFactoryActor",
            "throwing"),
        std::runtime_error);

    constexpr std::array actorPoisons{
        ActorPoison::World,
        ActorPoison::Handle,
        ActorPoison::InvalidSceneObjectId,
        ActorPoison::ComponentSlot,
        ActorPoison::FreeComponentSlot,
        ActorPoison::ComponentAuthoredOrder,
        ActorPoison::ComponentCount,
        ActorPoison::NextFreshComponentGeneration,
        ActorPoison::RootComponent,
        ActorPoison::ComponentRemovalBlockDepth,
        ActorPoison::ComponentRemovalInProgressDepth,
        ActorPoison::RootRemovalWithoutReplacement,
        ActorPoison::Registered,
        ActorPoison::PendingKill,
        ActorPoison::EndPlayPending,
        ActorPoison::BegunPlay,
        ActorPoison::StructuralSeal,
        ActorPoison::BatchGeneration,
        ActorPoison::CandidateAssociation,
        ActorPoison::AuthoredWriteDepth,
    };
    for (const ActorPoison poison : actorPoisons)
    {
        INFO("Actor poison := " << static_cast<int>(poison));
        g_SnapshotActorPoison = poison;
        CHECK(catalog.CreateDetachedActorShell(
            "SnapshotPoisonedFactoryActor",
            "poisoned actor") == nullptr);
    }

    constexpr std::array componentPoisons{
        ComponentPoison::Owner,
        ComponentPoison::Handle,
        ComponentPoison::InvalidSceneObjectId,
        ComponentPoison::Registered,
        ComponentPoison::OwnerBegunPlay,
        ComponentPoison::StructuralSeal,
        ComponentPoison::BatchGeneration,
        ComponentPoison::CandidateAssociation,
        ComponentPoison::AuthoredWriteDepth,
        ComponentPoison::Parent,
        ComponentPoison::Child,
    };
    for (const ComponentPoison poison : componentPoisons)
    {
        INFO("Component poison := " << static_cast<int>(poison));
        g_SnapshotComponentPoison = poison;
        CHECK(Ant::Scene::CreateDetachedComponentForSceneLoad(
            registry,
            "SnapshotMatrixPoisonComponent") == nullptr);
        CHECK(Ant::Scene::CreateComponentByTypeName(
            registry,
            "SnapshotMatrixPoisonComponent") == nullptr);
    }

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const Ant::Scene::ActorHandle ownerHandle =
        world.SpawnActor<Ant::Scene::Actor>("batch poison owner");
    const Ant::Scene::Actor* const owner = world.ResolveActor(ownerHandle);
    REQUIRE(owner != nullptr);
    auto begin = world.BeginMutationBatch();
    REQUIRE(begin.HasValue());
    Ant::Scene::WorldMutationBatch batch = std::move(begin.GetValue());

    g_SnapshotActorPoison = ActorPoison::Registered;
    const BatchAccess::RecordingSnapshot beforeActor =
        BatchAccess::CaptureRecordingSnapshot(batch);
    const auto rejectedActor = batch.StageCreate(
        Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = "SnapshotPoisonedFactoryActor",
            .m_AuthoredName = "rejected poisoned actor",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE_FALSE(rejectedActor.HasValue());
    CHECK(rejectedActor.GetError()
        == Ant::Scene::WorldMutationError::InvalidActorFactoryProduct);
    CHECK(BatchAccess::CaptureRecordingSnapshot(batch) == beforeActor);

    g_SnapshotComponentPoison = ComponentPoison::Registered;
    const BatchAccess::RecordingSnapshot beforeComponent =
        BatchAccess::CaptureRecordingSnapshot(batch);
    const auto rejectedComponent = batch.StageCreate(
        Ant::Scene::WorldMutationComponentCreate{
            .m_OwnerId = owner->GetSceneObjectId(),
            .m_ReflectedTypeName = "SnapshotMatrixPoisonComponent",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::Generated(),
        });
    REQUIRE_FALSE(rejectedComponent.HasValue());
    CHECK(rejectedComponent.GetError()
        == Ant::Scene::WorldMutationError::UnknownComponentType);
    CHECK(BatchAccess::CaptureRecordingSnapshot(batch) == beforeComponent);
    batch.Abort();

    g_SnapshotPoisonWorld = nullptr;
    g_SnapshotPoisonActor = nullptr;
    g_SnapshotPoisonSceneComponent = nullptr;
}

TEST_CASE(
    "Scene authoring snapshot captures and validates an empty exact-service World",
    "[Scene][Authoring][Snapshot][Task3F][Capture]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    const std::uint64_t revision = world.GetMutationRevision();

    Ant::Scene::WorldAuthoringSnapshotCaptureResult captured =
        world.CaptureAuthoringSnapshot(registry, catalog);

    REQUIRE(captured.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::Captured);
    REQUIRE(captured.m_Snapshot != nullptr);
    CHECK(captured.m_Snapshot->GetCapturedRevision() == revision);
    CHECK(captured.m_Snapshot->GetTypeRegistry() == &registry);
    CHECK(captured.m_Snapshot->GetActorTypeCatalog() == &catalog);
    CHECK(captured.m_Snapshot->GetActors().empty());
    CHECK(captured.m_Snapshot->GetComponents().empty());
    CHECK(captured.m_Snapshot->GetGlobalComponentOrder().empty());
    CHECK(world.ValidateAuthoringSnapshot(*captured.m_Snapshot)
        == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);

    Ant::Scene::WorldAuthoringSnapshot moved(
        std::move(*captured.m_Snapshot));
    CHECK(world.ValidateAuthoringSnapshot(*captured.m_Snapshot)
        == Ant::Scene::WorldAuthoringSnapshotValidationStatus::InvalidToken);
    CHECK(world.ValidateAuthoringSnapshot(moved)
        == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);

    Ant::Scene::World foreign;
    CHECK(foreign.ValidateAuthoringSnapshot(moved)
        == Ant::Scene::WorldAuthoringSnapshotValidationStatus::InvalidToken);
}

TEST_CASE(
    "Scene authoring snapshot preserves authored orders roots hierarchy and unattached subtrees",
    "[Scene][Authoring][Snapshot][Task3F][Capture][Graph]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    Ant::Scene::Actor& actorA = RequireSnapshotActor(
        world,
        world.SpawnActor("Snapshot A"));
    Ant::Scene::Actor& actorB = RequireSnapshotActor(
        world,
        world.SpawnActor("Snapshot B"));
    Ant::Scene::SceneComponent& rootA =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& rootB =
        actorB.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::CameraComponent& childA =
        actorA.AddComponent<Ant::Scene::CameraComponent>();
    Ant::Scene::StaticMeshComponent& looseA =
        actorA.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::DirectionalLightComponent& childB =
        actorB.AddComponent<Ant::Scene::DirectionalLightComponent>();
    actorA.SetRootComponent(&rootA);
    actorB.SetRootComponent(&rootB);
    childA.AttachTo(rootA);
    childB.AttachTo(rootB);

    Ant::Scene::WorldAuthoringSnapshotCaptureResult captured =
        world.CaptureAuthoringSnapshot(registry, catalog);

    REQUIRE(captured.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::Captured);
    REQUIRE(captured.m_Snapshot != nullptr);
    const auto actors = captured.m_Snapshot->GetActors();
    const auto components = captured.m_Snapshot->GetComponents();
    const auto globalOrder =
        captured.m_Snapshot->GetGlobalComponentOrder();
    REQUIRE(actors.size() == 2);
    REQUIRE(components.size() == 5);
    REQUIRE(globalOrder.size() == components.size());

    CHECK(actors[0].m_Id == actorA.GetSceneObjectId());
    CHECK(actors[0].m_Handle == actorA.GetHandle());
    CHECK(actors[0].m_RootComponentId == rootA.GetSceneObjectId());
    CHECK(actors[0].m_Object == &actorA);
    CHECK(actors[0].m_ComponentIndices
        == std::vector<std::size_t>{ 0, 2, 3 });
    CHECK(actors[1].m_Id == actorB.GetSceneObjectId());
    CHECK(actors[1].m_Handle == actorB.GetHandle());
    CHECK(actors[1].m_RootComponentId == rootB.GetSceneObjectId());
    CHECK(actors[1].m_Object == &actorB);
    CHECK(actors[1].m_ComponentIndices
        == std::vector<std::size_t>{ 1, 4 });

    const std::array<const Ant::Scene::ActorComponent*, 5> expectedObjects{
        &rootA,
        &rootB,
        &childA,
        &looseA,
        &childB,
    };
    for (std::size_t index = 0; index < expectedObjects.size(); ++index)
    {
        CHECK(components[index].m_Object == expectedObjects[index]);
        CHECK(components[index].m_Id
            == expectedObjects[index]->GetSceneObjectId());
        CHECK(components[index].m_Handle
            == expectedObjects[index]->GetHandle());
        CHECK(globalOrder[index] == components[index].m_Id);
    }
    CHECK(components[0].m_OwnerId == actorA.GetSceneObjectId());
    CHECK_FALSE(components[0].m_ParentId.IsValid());
    CHECK(components[1].m_OwnerId == actorB.GetSceneObjectId());
    CHECK_FALSE(components[1].m_ParentId.IsValid());
    CHECK(components[2].m_OwnerId == actorA.GetSceneObjectId());
    CHECK(components[2].m_ParentId == rootA.GetSceneObjectId());
    CHECK(components[2].m_SiblingOrder == 0);
    CHECK(components[3].m_OwnerId == actorA.GetSceneObjectId());
    CHECK_FALSE(components[3].m_ParentId.IsValid());
    CHECK(components[4].m_OwnerId == actorB.GetSceneObjectId());
    CHECK(components[4].m_ParentId == rootB.GetSceneObjectId());
    CHECK(components[4].m_SiblingOrder == 0);
    CHECK(world.ValidateAuthoringSnapshot(*captured.m_Snapshot)
        == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);
}

TEST_CASE(
    "Scene authoring snapshot rejects every corrupted authored graph invariant strongly",
    "[Scene][Authoring][Snapshot][Task3F][Capture][Graph][Corruption]")
{
    using Access = Ant::Scene::WorldAuthoringSnapshotTestAccess;
    using Corruption = Access::AuthoringGraphCorruption;
    using FingerprintAccess =
        Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    const Ant::Scene::ActorHandle actorAHandle = world.SpawnActor("Graph A");
    const Ant::Scene::ActorHandle actorBHandle = world.SpawnActor("Graph B");
    const Ant::Scene::ActorHandle actorCHandle = world.SpawnActor("Graph C");
    const Ant::Scene::ActorHandle actorDHandle = world.SpawnActor("Graph D");
    Ant::Scene::Actor& actorA = RequireSnapshotActor(world, actorAHandle);
    Ant::Scene::Actor& actorB = RequireSnapshotActor(world, actorBHandle);
    REQUIRE(world.ResolveActor(actorCHandle) != nullptr);
    REQUIRE(world.ResolveActor(actorDHandle) != nullptr);
    const Ant::Scene::SceneObjectId actorBId = actorB.GetSceneObjectId();
    REQUIRE(world.ReserveSceneObjectId(actorBId));
    REQUIRE(world.DestroyActor(actorBHandle));
    REQUIRE(world.DestroyActor(actorDHandle));
    world.ProcessPendingDestroy();
    REQUIRE(world.IsSceneObjectIdReserved(actorBId));

    Ant::Scene::SceneComponent& root =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& childA =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& childB =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& looseA =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& looseB =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& removedA =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& removedB =
        actorA.AddComponent<Ant::Scene::SceneComponent>();
    actorA.SetRootComponent(&root);
    childA.AttachTo(root);
    childB.AttachTo(root);
    const Ant::Scene::SceneObjectId removedAId = removedA.GetSceneObjectId();
    REQUIRE(world.ReserveSceneObjectId(removedAId));
    REQUIRE(actorA.RemoveComponent(removedA.GetHandle()));
    REQUIRE(actorA.RemoveComponent(removedB.GetHandle()));
    REQUIRE(world.IsSceneObjectIdReserved(removedAId));
    CHECK(looseA.GetAttachParent() == nullptr);
    CHECK(looseB.GetAttachParent() == nullptr);

    const auto canonical = world.CaptureAuthoringSnapshot(registry, catalog);
    REQUIRE(canonical.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::Captured);
    REQUIRE(canonical.m_Snapshot != nullptr);
    const auto containsId = [](const auto& values,
                                Ant::Scene::SceneObjectId expected)
    {
        for (const auto& value : values)
        {
            if (value == expected)
            {
                return true;
            }
        }
        return false;
    };
    const auto actorOrder =
        world.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot();
    const auto componentOrder =
        world.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
    CHECK(world.GetActorCount() == 2);
    CHECK(actorA.GetComponentCount() == 5);
    CHECK(actorOrder.size() == 2);
    CHECK(componentOrder.size() == 5);
    CHECK_FALSE(containsId(actorOrder, actorBId));
    CHECK_FALSE(containsId(componentOrder, removedAId));
    CHECK_FALSE(world.GetSceneObjectRegistry().ResolveActor(actorBId)
        .IsResolved());
    CHECK_FALSE(world.GetSceneObjectRegistry().ResolveComponent(removedAId)
        .IsResolved());
    CHECK(canonical.m_Snapshot->GetActors().size() == 2);
    CHECK(canonical.m_Snapshot->GetComponents().size() == 5);
    for (const Ant::Scene::WorldAuthoringSnapshotActor& snapshotActor
        : canonical.m_Snapshot->GetActors())
    {
        CHECK(snapshotActor.m_Id != actorBId);
    }
    for (const Ant::Scene::WorldAuthoringSnapshotComponent& snapshotComponent
        : canonical.m_Snapshot->GetComponents())
    {
        CHECK(snapshotComponent.m_Id != removedAId);
    }

    Corruption corruption = Corruption::RegistryEntryKind;
    SECTION("registry entry")
    {
        corruption = Corruption::RegistryEntryKind;
    }
    SECTION("reservation restore state")
    {
        corruption = Corruption::ReservationRestoreInFlight;
    }
    SECTION("reservation kind")
    {
        corruption = Corruption::ReservationKind;
    }
    SECTION("reservation live overlap")
    {
        corruption = Corruption::ReservationLiveOverlap;
    }
    SECTION("Actor slot generation")
    {
        corruption = Corruption::ActorSlotGeneration;
    }
    SECTION("Actor free-list duplicate")
    {
        corruption = Corruption::ActorFreeDuplicate;
    }
    SECTION("Actor free-list out of range")
    {
        corruption = Corruption::ActorFreeOutOfRange;
    }
    SECTION("Actor free-list occupied entry")
    {
        corruption = Corruption::ActorFreeOccupied;
    }
    SECTION("Actor next-fresh generation")
    {
        corruption = Corruption::ActorNextFreshGeneration;
    }
    SECTION("Actor count")
    {
        corruption = Corruption::ActorCount;
    }
    SECTION("Actor authored order")
    {
        corruption = Corruption::ActorAuthoredOrder;
    }
    SECTION("Component slot generation")
    {
        corruption = Corruption::ComponentSlotGeneration;
    }
    SECTION("Component free-list duplicate")
    {
        corruption = Corruption::ComponentFreeDuplicate;
    }
    SECTION("Component free-list out of range")
    {
        corruption = Corruption::ComponentFreeOutOfRange;
    }
    SECTION("Component free-list occupied entry")
    {
        corruption = Corruption::ComponentFreeOccupied;
    }
    SECTION("Component next-fresh generation")
    {
        corruption = Corruption::ComponentNextFreshGeneration;
    }
    SECTION("Component count")
    {
        corruption = Corruption::ComponentCount;
    }
    SECTION("global Component authored order")
    {
        corruption = Corruption::GlobalComponentAuthoredOrder;
    }
    SECTION("per-Actor Component authored order")
    {
        corruption = Corruption::OwnerComponentAuthoredOrder;
    }
    SECTION("Actor authored ID")
    {
        corruption = Corruption::ActorId;
    }
    SECTION("Component authored ID")
    {
        corruption = Corruption::ComponentId;
    }
    SECTION("Component owner")
    {
        corruption = Corruption::ComponentOwner;
    }
    SECTION("designated root")
    {
        corruption = Corruption::Root;
    }
    SECTION("parent edge without matching child")
    {
        corruption = Corruption::ParentWithoutChild;
    }
    SECTION("child edge without matching parent")
    {
        corruption = Corruption::ChildWithoutParent;
    }
    SECTION("duplicate sibling")
    {
        corruption = Corruption::DuplicateChild;
    }
    SECTION("hierarchy cycle")
    {
        corruption = Corruption::Cycle;
    }

    const Access::AuthoringGraphState graphBefore =
        Access::CaptureAuthoringGraphState(world);
    const auto fingerprintBefore =
        FingerprintAccess::CaptureWorldInternalFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    CAPTURE(static_cast<std::uint32_t>(corruption));
    Access::CorruptAuthoringGraph(world, corruption);
    const auto rejected = world.CaptureAuthoringSnapshot(registry, catalog);
    CHECK(rejected.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            InvalidAuthoringGraph);
    CHECK(rejected.m_Snapshot == nullptr);
    CHECK(world.GetMutationRevision() == revisionBefore);
    Access::RestoreAuthoringGraphState(world, graphBefore);
    CHECK(FingerprintAccess::CaptureWorldInternalFingerprint(world)
        == fingerprintBefore);
    const auto recaptured = world.CaptureAuthoringSnapshot(registry, catalog);
    CHECK(recaptured.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::Captured);
    CHECK(recaptured.m_Snapshot != nullptr);
}

TEST_CASE(
    "Scene authoring snapshot rejects unregistered reflected runtime types",
    "[Scene][Authoring][Snapshot][Task3F][Capture][Graph][Type]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));

    SECTION("Actor runtime type")
    {
        REQUIRE(world.SpawnActor<SnapshotUnknownGraphActor>(
            "unknown graph actor").IsValid());
    }
    SECTION("Component runtime type")
    {
        Ant::Scene::Actor& actor = RequireSnapshotActor(
            world,
            world.SpawnActor("unknown component owner"));
        actor.AddComponent<SnapshotUnknownGraphComponent>();
    }

    const auto rejected = world.CaptureAuthoringSnapshot(registry, catalog);
    CHECK(rejected.m_Status
        == Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            InvalidAuthoringGraph);
    CHECK(rejected.m_Snapshot == nullptr);
}

TEST_CASE(
    "Scene authoring snapshot rejects non-authoritative World state without mutation",
    "[Scene][Authoring][Snapshot][Task3F][State]")
{
    using SnapshotAccess = Ant::Scene::WorldAuthoringSnapshotTestAccess;
    using FingerprintAccess =
        Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalog;
    REQUIRE(catalog.Freeze(registry).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registry);
    REQUIRE(world.SetActorTypeCatalog(&catalog));
    Ant::Scene::Actor& actor = RequireSnapshotActor(
        world,
        world.SpawnActor("Snapshot state owner"));
    const auto canonicalHidden = SnapshotAccess::CaptureHiddenState(world);

    Ant::Scene::WorldAuthoringSnapshotCaptureStatus expected =
        Ant::Scene::WorldAuthoringSnapshotCaptureStatus::WorldBusy;
    SECTION("deferred lifecycle")
    {
        SnapshotAccess::SetLifecycleMode(
            world,
            Ant::Scene::WorldLifecycleMode::Deferred);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            NotImmediate;
    }
    SECTION("consumed contents")
    {
        SnapshotAccess::SetContentsConsumed(world, true);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            ConsumedOrFrozen;
    }
    SECTION("replacement source frozen")
    {
        SnapshotAccess::SetReplacementSourceInFlight(world, true);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            ConsumedOrFrozen;
    }
    SECTION("replacement permit armed")
    {
        SnapshotAccess::SetActiveReplacementPermitId(world, 1);
    }
    SECTION("replacement commit phase")
    {
        SnapshotAccess::SetReplacementPhase(world, 1);
    }
    SECTION("mutation batch phase")
    {
        SnapshotAccess::SetMutationBatchPhase(world, 1);
    }
    SECTION("lifecycle callback")
    {
        SnapshotAccess::SetLifecycleCallbackDepth(world, 1);
    }
    SECTION("public operation reentry")
    {
        SnapshotAccess::SetPublicOperationDepth(world, 1);
    }
    SECTION("candidate discard")
    {
        SnapshotAccess::SetCandidateDiscardDepth(world, 1);
    }
    SECTION("pending destroy flush")
    {
        SnapshotAccess::SetPendingDestroyFlushRequested(world, true);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            PendingKillObject;
    }
    SECTION("hidden Actor pending kill")
    {
        SnapshotAccess::SetActorPendingKill(actor, true);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            PendingKillObject;
    }
    SECTION("hidden Actor end-play pending")
    {
        SnapshotAccess::SetActorEndPlayPending(actor, true);
        expected = Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
            PendingKillObject;
    }

    const auto before =
        FingerprintAccess::CaptureWorldInternalFingerprint(world);
    const auto hiddenBefore = SnapshotAccess::CaptureHiddenState(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    const auto captured = world.CaptureAuthoringSnapshot(registry, catalog);
    CHECK(captured.m_Status == expected);
    CHECK(captured.m_Snapshot == nullptr);
    CHECK(FingerprintAccess::CaptureWorldInternalFingerprint(world)
        == before);
    CHECK(SnapshotAccess::CaptureHiddenState(world) == hiddenBefore);
    CHECK(world.GetMutationRevision() == revisionBefore);
    SnapshotAccess::RestoreHiddenState(world, canonicalHidden);
}

TEST_CASE(
    "Scene authoring snapshot requires its exact frozen service pair strongly",
    "[Scene][Authoring][Snapshot][Task3F][State][Services]")
{
    using FingerprintAccess =
        Ant::Scene::PreparedWorldReplacementTestAccess;

    Ant::Reflection::TypeRegistry registryA;
    Ant::Reflection::TypeRegistry registryB;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryA).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryB).m_bSuccess);
    REQUIRE(registryA.Freeze().m_bSuccess);
    REQUIRE(registryB.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalogA;
    Ant::Scene::ActorTypeCatalog catalogB;
    REQUIRE(catalogA.Freeze(registryA).m_bSuccess);
    REQUIRE(catalogB.Freeze(registryB).m_bSuccess);
    Ant::Scene::World world;

    const Ant::Reflection::TypeRegistry* expectedRegistry = &registryA;
    const Ant::Scene::ActorTypeCatalog* expectedCatalog = &catalogA;
    SECTION("both services missing")
    {
    }
    SECTION("catalog missing")
    {
        world.SetTypeRegistry(&registryA);
    }
    SECTION("schema-equivalent expected pair is not the bound pair")
    {
        world.SetTypeRegistry(&registryA);
        REQUIRE(world.SetActorTypeCatalog(&catalogA));
        expectedRegistry = &registryB;
        expectedCatalog = &catalogB;
    }
    SECTION("catalog frozen against an equivalent twin is rejected")
    {
        world.SetTypeRegistry(&registryA);
        REQUIRE_FALSE(world.SetActorTypeCatalog(&catalogB));
    }

    const auto before =
        FingerprintAccess::CaptureWorldInternalFingerprint(world);
    const std::uint64_t revisionBefore = world.GetMutationRevision();
    const auto captured = world.CaptureAuthoringSnapshot(
        *expectedRegistry,
        *expectedCatalog);
    CHECK(captured.m_Status == Ant::Scene::
        WorldAuthoringSnapshotCaptureStatus::MissingOrMismatchedServices);
    CHECK(captured.m_Snapshot == nullptr);
    CHECK(FingerprintAccess::CaptureWorldInternalFingerprint(world)
        == before);
    CHECK(world.GetMutationRevision() == revisionBefore);
}

TEST_CASE(
    "Scene authoring snapshot final validation classifies exact drift in fixed priority",
    "[Scene][Authoring][Snapshot][Task3F][Validation]")
{
    using SnapshotAccess = Ant::Scene::WorldAuthoringSnapshotTestAccess;

    Ant::Reflection::TypeRegistry registryA;
    Ant::Reflection::TypeRegistry registryB;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryA).m_bSuccess);
    REQUIRE(Ant::Scene::RegisterSceneReflection(registryB).m_bSuccess);
    REQUIRE(RegisterSnapshotStateAdvancingGetterComponent(registryA));
    REQUIRE(RegisterSnapshotStateAdvancingGetterComponent(registryB));
    REQUIRE(registryA.Freeze().m_bSuccess);
    REQUIRE(registryB.Freeze().m_bSuccess);
    Ant::Scene::ActorTypeCatalog catalogA;
    Ant::Scene::ActorTypeCatalog catalogB;
    REQUIRE(catalogA.Freeze(registryA).m_bSuccess);
    REQUIRE(catalogB.Freeze(registryB).m_bSuccess);
    Ant::Scene::World world;
    world.SetTypeRegistry(&registryA);
    REQUIRE(world.SetActorTypeCatalog(&catalogA));
    Ant::Scene::Actor& actor = RequireSnapshotActor(
        world,
        world.SpawnActor("Snapshot validation owner"));
    SnapshotStateAdvancingGetterComponent& getterComponent =
        actor.AddComponent<SnapshotStateAdvancingGetterComponent>();
    actor.SetRootComponent(&getterComponent);
    const Ant::Reflection::TypeInfo* const getterType =
        registryA.FindType("SnapshotStateAdvancingGetterComponent");
    REQUIRE(getterType != nullptr);
    const Ant::Reflection::PropertyInfo* getterProperty = nullptr;
    for (const Ant::Reflection::PropertyInfo& property
        : getterType->GetProperties())
    {
        if (property.GetName() == "ProbeValue")
        {
            getterProperty = &property;
            break;
        }
    }
    REQUIRE(getterProperty != nullptr);

    const auto capture = [&]()
    {
        auto result = world.CaptureAuthoringSnapshot(registryA, catalogA);
        REQUIRE(result.m_Status == Ant::Scene::
            WorldAuthoringSnapshotCaptureStatus::Captured);
        REQUIRE(result.m_Snapshot != nullptr);
        return std::move(result.m_Snapshot);
    };

    SECTION("structural revision")
    {
        auto snapshot = capture();
        REQUIRE(world.SpawnActor("Snapshot structural edit").IsValid());
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                RevisionChanged);
    }
    SECTION("published serialized-authored property revision")
    {
        auto snapshot = capture();
        actor.SetDebugLabel("Snapshot changed label");
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                RevisionChanged);
    }
    SECTION("semantic no-op")
    {
        auto snapshot = capture();
        actor.SetDebugLabel(actor.GetDebugLabel());
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);
    }
    SECTION("service drift wins over its revision edge")
    {
        auto snapshot = capture();
        world.SetTypeRegistry(&registryB);
        REQUIRE(world.SetActorTypeCatalog(&catalogB));
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                ServicesChanged);
    }
    SECTION("operation state drift")
    {
        auto snapshot = capture();
        const auto canonical = SnapshotAccess::CaptureHiddenState(world);
        SnapshotAccess::SetPublicOperationDepth(world, 1);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                StateChanged);
        SnapshotAccess::RestoreHiddenState(world, canonical);
    }
    SECTION("private graph drift with fixed revision")
    {
        auto snapshot = capture();
        SnapshotAccess::SetActorAuthoredWriteDepth(actor, 1);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                GraphChanged);
        SnapshotAccess::SetActorAuthoredWriteDepth(actor, 0);
    }
    SECTION("public reservation revision")
    {
        auto snapshot = capture();
        const Ant::Scene::SceneObjectId reserved = actor.GetSceneObjectId();
        REQUIRE(world.ReserveSceneObjectId(reserved));
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                RevisionChanged);
    }
    SECTION("private reservation drift with fixed revision")
    {
        const Ant::Scene::SceneObjectId reserved = actor.GetSceneObjectId();
        const Ant::Scene::ActorHandle handle = actor.GetHandle();
        REQUIRE(world.ReserveSceneObjectId(reserved));
        REQUIRE(world.DestroyActor(handle));
        world.ProcessPendingDestroy();
        REQUIRE(world.IsSceneObjectIdReserved(reserved));
        auto snapshot = capture();
        SnapshotAccess::SetReservationKind(
            world,
            reserved,
            Ant::Scene::SceneObjectKind::Component);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                GraphChanged);
        SnapshotAccess::SetReservationKind(
            world,
            reserved,
            Ant::Scene::SceneObjectKind::Actor);
    }
    SECTION("fixed-revision Actor free-list order drift")
    {
        const Ant::Scene::ActorHandle first =
            world.SpawnActor("Snapshot free order first");
        const Ant::Scene::ActorHandle second =
            world.SpawnActor("Snapshot free order second");
        REQUIRE(first.IsValid());
        REQUIRE(second.IsValid());
        REQUIRE(world.DestroyActor(first));
        REQUIRE(world.DestroyActor(second));
        world.ProcessPendingDestroy();
        const auto canonical =
            SnapshotAccess::CaptureAuthoringGraphState(world);
        REQUIRE(canonical.m_FreeActorSlots.size() >= 2);
        auto snapshot = capture();
        SnapshotAccess::ReverseFreeActorSlots(world);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                GraphChanged);
        SnapshotAccess::ReverseFreeActorSlots(world);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);
    }
    SECTION("fixed-revision next-fresh allocator drift")
    {
        auto snapshot = capture();
        const auto canonical =
            SnapshotAccess::CaptureAuthoringGraphState(world);
        const std::uint32_t drifted =
            canonical.m_NextFreshActorGeneration
                == std::numeric_limits<std::uint32_t>::max()
            ? 1
            : canonical.m_NextFreshActorGeneration + 1;
        SnapshotAccess::SetNextFreshActorGeneration(world, drifted);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                GraphChanged);
        SnapshotAccess::RestoreAuthoringGraphState(world, canonical);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid);
    }
    SECTION("reflected getter abort advances only monotonic batch state")
    {
        auto snapshot = capture();
        const auto hiddenBefore = SnapshotAccess::CaptureHiddenState(world);
        const auto graphBefore =
            SnapshotAccess::CaptureAuthoringGraphState(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();
        REQUIRE(snapshot->GetActors().size() == 1);
        REQUIRE(snapshot->GetComponents().size() == 1);
        REQUIRE(snapshot->GetGlobalComponentOrder().size() == 1);

        g_SnapshotGetterCalls = 0;
        g_bSnapshotGetterBatchAccepted = false;
        g_SnapshotGetterWorld = &world;
        const Ant::Reflection::PropertyAccessResult read =
            getterProperty->GetValue(&getterComponent);
        g_SnapshotGetterWorld = nullptr;

        REQUIRE(read.m_bSuccess);
        CHECK(read.m_Value.GetType()
            == Ant::Reflection::PropertyValueType::Double);
        CHECK(read.m_Value.AsDouble() == 42.0);
        CHECK(g_SnapshotGetterCalls == 1);
        CHECK(g_bSnapshotGetterBatchAccepted);
        const auto hiddenAfter = SnapshotAccess::CaptureHiddenState(world);
        CHECK(hiddenAfter.m_NextMutationBatchGeneration
            > hiddenBefore.m_NextMutationBatchGeneration);
        auto normalizedAfter = hiddenAfter;
        normalizedAfter.m_NextMutationBatchGeneration =
            hiddenBefore.m_NextMutationBatchGeneration;
        CHECK(normalizedAfter == hiddenBefore);
        CHECK(SnapshotAccess::CaptureAuthoringGraphState(world) == graphBefore);
        CHECK(world.GetMutationRevision() == revisionBefore);
        CHECK(snapshot->GetCapturedRevision() == revisionBefore);
        CHECK(snapshot->GetTypeRegistry() == &registryA);
        CHECK(snapshot->GetActorTypeCatalog() == &catalogA);
        CHECK(snapshot->GetActors()[0].m_Object == &actor);
        CHECK(snapshot->GetComponents()[0].m_Object == &getterComponent);
        CHECK(snapshot->GetGlobalComponentOrder()[0]
            == getterComponent.GetSceneObjectId());
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                StateChanged);
    }
    SECTION("aborted replacement permit advances only monotonic permit state")
    {
        auto snapshot = capture();
        const auto hiddenBefore = SnapshotAccess::CaptureHiddenState(world);
        const auto graphBefore =
            SnapshotAccess::CaptureAuthoringGraphState(world);
        const std::uint64_t revisionBefore = world.GetMutationRevision();

        Ant::Scene::World staging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        staging.SetTypeRegistry(&registryA);
        REQUIRE(staging.SetActorTypeCatalog(&catalogA));
        REQUIRE(staging.SpawnActor("Snapshot permit staging").IsValid());
        auto preparation = world.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        auto preflight = world.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        REQUIRE(permit.IsArmed());
        permit.Abort();
        CHECK_FALSE(permit.IsArmed());

        const auto hiddenAfter = SnapshotAccess::CaptureHiddenState(world);
        CHECK(hiddenAfter.m_NextReplacementPermitId
            > hiddenBefore.m_NextReplacementPermitId);
        auto normalizedAfter = hiddenAfter;
        normalizedAfter.m_NextReplacementPermitId =
            hiddenBefore.m_NextReplacementPermitId;
        CHECK(normalizedAfter == hiddenBefore);
        CHECK(SnapshotAccess::CaptureAuthoringGraphState(world) == graphBefore);
        CHECK(world.GetMutationRevision() == revisionBefore);
        CHECK(snapshot->GetCapturedRevision() == revisionBefore);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                StateChanged);
    }
    SECTION("aborted batch advances monotonic state only")
    {
        auto snapshot = capture();
        auto begin = world.BeginMutationBatch();
        REQUIRE(begin.HasValue());
        begin.GetValue().Abort();
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                StateChanged);
    }
    SECTION("classification priority")
    {
        auto snapshot = capture();
        world.SetTypeRegistry(&registryB);
        SnapshotAccess::SetActorAuthoredWriteDepth(actor, 1);
        SnapshotAccess::SetPublicOperationDepth(world, 1);
        CHECK(world.ValidateAuthoringSnapshot(*snapshot)
            == Ant::Scene::WorldAuthoringSnapshotValidationStatus::
                ServicesChanged);
        const auto current = SnapshotAccess::CaptureHiddenState(world);
        auto restored = current;
        restored.m_PublicOperationDepth = 0;
        SnapshotAccess::RestoreHiddenState(world, restored);
        SnapshotAccess::SetActorAuthoredWriteDepth(actor, 0);
    }
}
