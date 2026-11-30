#include "FrozenPropertyIdentity.h"
#include "PreparedSceneObjectReferenceAccess.h"
#include "PropertyFlags.h"
#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "Memory/Memory.h"
#include "Memory/MemoryTracker.h"
#include "TestSupport/PreparedPropertyWriteTestAccess.h"
#include "TestSupport/PreparedSceneObjectReferenceAccessTestAccess.h"

#include "Identifiers/SceneObjectId.h"
#include "Math/Matrix.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace
{
    thread_local std::size_t g_FailingAllocationCountdown = 0;
    thread_local bool g_TrackAllocationBalance = false;
    thread_local std::size_t g_TrackedAllocations = 0;
    thread_local std::size_t g_TrackedDeletes = 0;
}

void* operator new(std::size_t size)
{
    if (g_FailingAllocationCountdown > 0
        && --g_FailingAllocationCountdown == 0)
    {
        throw std::bad_alloc();
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        if (g_TrackAllocationBalance)
        {
            ++g_TrackedAllocations;
        }
        return memory;
    }
    throw std::bad_alloc();
}

void operator delete(void* memory) noexcept
{
    if (g_TrackAllocationBalance && memory != nullptr)
    {
        ++g_TrackedDeletes;
    }
    std::free(memory);
}

void operator delete(void* memory, std::size_t) noexcept
{
    if (g_TrackAllocationBalance && memory != nullptr)
    {
        ++g_TrackedDeletes;
    }
    std::free(memory);
}

namespace
{
    struct CompileContractFixture
    {
        bool m_bValue = false;
    };

    struct ValidationFixture
    {
        std::int64_t m_Value = 5;
        std::int64_t m_Maximum = 10;
        std::size_t m_SetterCalls = 0;
    };

    struct ReferenceValidationFixture
    {
        Ant::Scene::SceneObjectId m_Target;
    };

    struct PreparedReferenceAccessFixture
    {
        Ant::Scene::SceneObjectId m_Target;
        std::size_t m_ValidateCalls = 0;
        std::size_t m_ApplyCalls = 0;
        std::size_t m_RestoreCalls = 0;
    };

    struct PreparedStringFixture
    {
        std::string m_Value;
    };

    template <int Tag>
    struct SchemaFixture
    {
        std::int64_t m_Value = 0;
        std::int64_t m_Second = 0;
        Ant::Scene::SceneObjectId m_Target;
    };

    template <int Tag>
    struct DescriptorFixture
    {
        std::int64_t m_Value = 0;
        Ant::Scene::SceneObjectId m_Target;
    };

    template <typename TObject>
    Ant::Reflection::PropertyInfo MakeIntProperty(
        std::string name,
        Ant::Reflection::PropertyFlags flags =
            Ant::Reflection::PropertyFlags::Editable
            | Ant::Reflection::PropertyFlags::Serializable,
        Ant::Reflection::PropertyTransactionPolicy policy =
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
        Ant::Reflection::PropertyEditorMetadata metadata = {})
    {
        return Ant::Reflection::PropertyInfo::Create<TObject, std::int64_t>(
            std::move(name),
            Ant::Reflection::PropertyValueType::Int64,
            flags,
            policy,
            [](const TObject& object) { return object.m_Value; },
            [](TObject& object, std::int64_t value) { object.m_Value = value; },
            std::move(metadata));
    }

    template <typename TObject>
    Ant::Reflection::PropertyInfo MakeSecondIntProperty(std::string name)
    {
        return Ant::Reflection::PropertyInfo::Create<TObject, std::int64_t>(
            std::move(name),
            Ant::Reflection::PropertyValueType::Int64,
            Ant::Reflection::PropertyFlags::Editable
                | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const TObject& object) { return object.m_Second; },
            [](TObject& object, std::int64_t value) { object.m_Second = value; },
            Ant::Reflection::PropertyEditorMetadata{});
    }

    template <typename TObject>
    Ant::Reflection::PropertyInfo WithTestReferenceAccess(
        Ant::Reflection::PropertyInfo property,
        bool bPatch)
    {
        using namespace Ant::Reflection;
        PreparedSceneObjectReferenceAccessRegistration<TObject> registration{
            .m_CaptureAuthorization = [](
                const void*,
                const FrozenPropertyIdentity&,
                Ant::Scene::SceneObjectId,
                std::uint64_t& authorizationIdentity,
                std::uint64_t& contextStamp)
            {
                authorizationIdentity = 1;
                contextStamp = 1;
                return true;
            },
            .m_ValidateExpected = [](
                const void*,
                Ant::Scene::SceneObjectId,
                const FrozenPropertyIdentity&,
                std::uint64_t,
                std::uint64_t) noexcept
            {
                return false;
            },
        };
        if (bPatch)
        {
            registration.m_ApplyNull = [](
                void*,
                Ant::Scene::SceneObjectId,
                const FrozenPropertyIdentity&,
                std::uint64_t,
                std::uint64_t) noexcept
            {
            };
            registration.m_RestoreExpected = registration.m_ApplyNull;
        }
        return PropertyInfo::WithSceneObjectReferenceAccess<TObject>(
            std::move(property),
            registration);
    }

    template <typename TBase, typename TDerived>
    Ant::Reflection::TypeRegistry MakeEquivalentSchemaRegistry(bool bDerivedFirst)
    {
        using namespace Ant::Reflection;

        TypeInfo base(
            TypeId::For<TBase>(),
            "SchemaBase",
            bDerivedFirst ? "IgnoredCategoryB" : "IgnoredCategoryA",
            bDerivedFirst ? 777u : sizeof(TBase));
        base.SetConstructible(!bDerivedFirst);
        base.AddProperty(MakeIntProperty<TBase>(
            "BaseValue",
            PropertyFlags::Editable | PropertyFlags::Serializable
                | (bDerivedFirst ? PropertyFlags::Advanced : PropertyFlags::ScriptVisible),
            PropertyTransactionPolicy::AutomaticValue,
            PropertyEditorMetadata{
                .m_DisplayName = bDerivedFirst ? "Different Display" : "Base Value",
                .m_Category = bDerivedFirst ? "Other UI" : "Schema",
                .m_MinValue = bDerivedFirst ? std::optional<double>(-100.0) : std::nullopt,
                .m_MaxValue = bDerivedFirst ? std::optional<double>(100.0) : std::nullopt,
            }));

        TypeInfo derived(
            TypeId::For<TDerived>(),
            "SchemaDerived",
            "Ignored",
            sizeof(TDerived));
        derived.SetBaseType(TypeId::For<TBase>(), "SchemaBase");
        derived.AddProperty(MakeIntProperty<TDerived>("DerivedValue"));

        TypeRegistry registry;
        RegistrationResult first = bDerivedFirst
            ? registry.RegisterType(std::move(derived))
            : registry.RegisterType(std::move(base));
        RegistrationResult second = bDerivedFirst
            ? registry.RegisterType(std::move(base))
            : registry.RegisterType(std::move(derived));
        if (!first.m_bSuccess || !second.m_bSuccess)
        {
            throw std::runtime_error("schema fixture registration failed");
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::runtime_error(freeze.m_Message);
        }
        return registry;
    }

    bool FreezeThrowsAtAllocation(
        Ant::Reflection::TypeRegistry& registry,
        std::size_t allocationOrdinal)
    {
        g_FailingAllocationCountdown = allocationOrdinal;
        try
        {
            (void)registry.Freeze();
            g_FailingAllocationCountdown = 0;
            return false;
        }
        catch (const std::bad_alloc&)
        {
            g_FailingAllocationCountdown = 0;
            return true;
        }
        catch (...)
        {
            g_FailingAllocationCountdown = 0;
            throw;
        }
    }

}

TEST_CASE("Reflection transaction contract is explicit at compile time", "[Reflection][Transaction][Compile]")
{
    using namespace Ant::Reflection;

    STATIC_REQUIRE(std::is_same_v<
        std::underlying_type_t<PropertyTransactionPolicy>,
        std::uint8_t>);
    CHECK(PropertyTransactionPolicy::NotTransactional != PropertyTransactionPolicy::AutomaticValue);
    CHECK(PropertyTransactionPolicy::AutomaticValue != PropertyTransactionPolicy::CustomChange);

    const auto parsed = Ant::Scene::SceneObjectId::Parse(
        "00112233-4455-6677-8899-aabbccddeeff");
    REQUIRE(parsed.HasValue());

    const PropertyValue reference = PropertyValue::FromSceneObjectReference(parsed.GetValue());
    CHECK(reference.AsSceneObjectReference().m_Id == parsed.GetValue());
    CHECK(reference.IsSemanticallyEqual(reference));
    CHECK(reference.GetAccountedMemoryCost() >= sizeof(PropertyValue));
    STATIC_REQUIRE(noexcept(reference.IsSemanticallyEqual(reference)));
    STATIC_REQUIRE(noexcept(reference.GetAccountedMemoryCost()));
    STATIC_REQUIRE(PropertyValueTraits<Ant::Scene::SceneObjectId>::Supported);

    PropertyInfo descriptor = PropertyInfo::Create<CompileContractFixture, bool>(
        "Value",
        PropertyValueType::Bool,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const CompileContractFixture& fixture) { return fixture.m_bValue; },
        [](CompileContractFixture& fixture, bool value) { fixture.m_bValue = value; },
        PropertyEditorMetadata{});
    CHECK(descriptor.GetTransactionPolicy() == PropertyTransactionPolicy::AutomaticValue);

    TypeInfo type(
        TypeId::For<CompileContractFixture>(),
        "CompileContractFixture",
        "Tests",
        sizeof(CompileContractFixture));
    type.AddProperty(std::move(descriptor));

    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(type)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    CHECK(registry.GetSchemaFingerprint().IsValid());
    const TypeInfo* frozenType = registry.FindType("CompileContractFixture");
    REQUIRE(frozenType != nullptr);
    CHECK(frozenType->GetSchemaFingerprint().IsValid());
}

TEST_CASE(
    "Prepared scene object reference access is move-only and exposes only fixed no-fail operations",
    "[Reflection][Transaction][ReferenceAccess][Compile]")
{
    using Ant::Reflection::PreparedSceneObjectReferenceAccess;
    STATIC_REQUIRE(std::is_move_constructible_v<
        PreparedSceneObjectReferenceAccess>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<
        PreparedSceneObjectReferenceAccess>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<
        PreparedSceneObjectReferenceAccess>);
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<
        PreparedSceneObjectReferenceAccess>);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<
        PreparedSceneObjectReferenceAccess>);
    STATIC_REQUIRE(noexcept(
        std::declval<const PreparedSceneObjectReferenceAccess&>()
            .ValidateExpected()));
    STATIC_REQUIRE(noexcept(
        std::declval<PreparedSceneObjectReferenceAccess&>().ApplyNull()));
    STATIC_REQUIRE(noexcept(
        std::declval<PreparedSceneObjectReferenceAccess&>()
            .RestoreExpected()));

    using namespace Ant::Reflection;
    const auto parsed = Ant::Scene::SceneObjectId::Parse(
        "90000000-0000-0000-0000-000000000001");
    REQUIRE(parsed.HasValue());

    PropertyInfo property = PropertyInfo::Create<
        PreparedReferenceAccessFixture,
        Ant::Scene::SceneObjectId>(
            "Target",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const PreparedReferenceAccessFixture& fixture)
            {
                return fixture.m_Target;
            },
            [](PreparedReferenceAccessFixture& fixture,
                Ant::Scene::SceneObjectId value)
            {
                fixture.m_Target = value;
            },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(false));
    property = PropertyInfo::WithSceneObjectReferenceAccess<
        PreparedReferenceAccessFixture>(
            std::move(property),
            PreparedSceneObjectReferenceAccessRegistration<
                PreparedReferenceAccessFixture>{
                .m_CaptureAuthorization = [](
                    const void*,
                    const FrozenPropertyIdentity&,
                    Ant::Scene::SceneObjectId,
                    std::uint64_t& authorizationIdentity,
                    std::uint64_t& contextStamp)
                {
                    authorizationIdentity = 41;
                    contextStamp = 73;
                    return true;
                },
                .m_ValidateExpected = [](
                    const void* owner,
                    Ant::Scene::SceneObjectId expected,
                    const FrozenPropertyIdentity&,
                    std::uint64_t authorizationIdentity,
                    std::uint64_t contextStamp) noexcept
                {
                    auto& fixture = *static_cast<
                        PreparedReferenceAccessFixture*>(
                            const_cast<void*>(owner));
                    ++fixture.m_ValidateCalls;
                    return authorizationIdentity == 41
                        && contextStamp == 73
                        && fixture.m_Target == expected;
                },
                .m_ApplyNull = [](
                    void* owner,
                    Ant::Scene::SceneObjectId,
                    const FrozenPropertyIdentity&,
                    std::uint64_t authorizationIdentity,
                    std::uint64_t contextStamp) noexcept
                {
                    auto& fixture = *static_cast<
                        PreparedReferenceAccessFixture*>(owner);
                    if (authorizationIdentity == 41 && contextStamp == 73)
                    {
                        fixture.m_Target = {};
                        ++fixture.m_ApplyCalls;
                    }
                },
                .m_RestoreExpected = [](
                    void* owner,
                    Ant::Scene::SceneObjectId expected,
                    const FrozenPropertyIdentity&,
                    std::uint64_t authorizationIdentity,
                    std::uint64_t contextStamp) noexcept
                {
                    auto& fixture = *static_cast<
                        PreparedReferenceAccessFixture*>(owner);
                    if (authorizationIdentity == 41 && contextStamp == 73)
                    {
                        fixture.m_Target = expected;
                        ++fixture.m_RestoreCalls;
                    }
                },
            });
    TypeInfo type(
        TypeId::For<PreparedReferenceAccessFixture>(),
        "PreparedReferenceAccessFixture",
        "Tests",
        sizeof(PreparedReferenceAccessFixture));
    type.AddProperty(std::move(property));
    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(type)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "PreparedReferenceAccessFixture",
        "Target");
    REQUIRE(identity.has_value());
    const PropertyInfo* frozenProperty = registry
        .FindType("PreparedReferenceAccessFixture")
        ->FindProperty("Target");
    REQUIRE(frozenProperty != nullptr);

    PreparedReferenceAccessFixture fixture{ .m_Target = parsed.GetValue() };
    auto prepared = frozenProperty->PrepareSceneObjectReferenceAccess(
        &fixture,
        *identity,
        parsed.GetValue());
    REQUIRE(prepared.HasValue());
    PreparedSceneObjectReferenceAccess access =
        std::move(prepared.GetValue());
    CHECK(access.ValidateExpected());
    access.ApplyNull();
    CHECK_FALSE(fixture.m_Target.IsValid());
    CHECK_FALSE(access.ValidateExpected());
    access.RestoreExpected();
    CHECK(fixture.m_Target == parsed.GetValue());
    CHECK(access.ValidateExpected());
    CHECK(fixture.m_ValidateCalls == 3);
    CHECK(fixture.m_ApplyCalls == 1);
    CHECK(fixture.m_RestoreCalls == 1);

    if (Ant::Memory::GetTrackingMode()
        == Ant::Memory::TrackingMode::Full)
    {
        const std::size_t liveBytes = Ant::Memory::GetStats().m_LiveBytes;
        REQUIRE(PreparedSceneObjectReferenceAccessTestAccess::
            FailNextStateAllocationForTesting());
        CHECK_THROWS_AS(
            frozenProperty->PrepareSceneObjectReferenceAccess(
                &fixture,
                *identity,
                parsed.GetValue()),
            std::bad_alloc);
        CHECK_FALSE(PreparedSceneObjectReferenceAccessTestAccess::
            ClearStateAllocationFailureForTesting());
        CHECK(Ant::Memory::GetStats().m_LiveBytes == liveBytes);
        CHECK(fixture.m_Target == parsed.GetValue());
        CHECK(fixture.m_ValidateCalls == 3);
        CHECK(fixture.m_ApplyCalls == 1);
        CHECK(fixture.m_RestoreCalls == 1);
    }
}

TEST_CASE(
    "Scene object reference registration enforces typed validator and exact patch policy",
    "[Reflection][Transaction][ReferenceAccess][Registration]")
{
    using namespace Ant::Reflection;
    const auto makeWritable = [](bool bRequired)
    {
        return PropertyInfo::Create<
            DescriptorFixture<40>,
            Ant::Scene::SceneObjectId>(
                "Target",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const DescriptorFixture<40>& fixture)
                {
                    return fixture.m_Target;
                },
                [](DescriptorFixture<40>& fixture,
                    Ant::Scene::SceneObjectId target)
                {
                    fixture.m_Target = target;
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Actor(bRequired));
    };
    const auto registerOne = [](PropertyInfo property)
    {
        TypeInfo type(
            TypeId::For<DescriptorFixture<40>>(),
            "ReferencePolicyFixture",
            "Tests",
            sizeof(DescriptorFixture<40>));
        type.AddProperty(std::move(property));
        TypeRegistry registry;
        return registry.RegisterType(std::move(type));
    };

    CHECK_FALSE(registerOne(makeWritable(false)).m_bSuccess);
    CHECK_FALSE(registerOne(WithTestReferenceAccess<DescriptorFixture<40>>(
        makeWritable(false),
        false)).m_bSuccess);
    CHECK_FALSE(registerOne(WithTestReferenceAccess<DescriptorFixture<40>>(
        makeWritable(true),
        true)).m_bSuccess);

    PropertyInfo readOnly = PropertyInfo::CreateReadOnly<
        DescriptorFixture<40>,
        Ant::Scene::SceneObjectId>(
            "Target",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Serializable,
            PropertyTransactionPolicy::NotTransactional,
            [](const DescriptorFixture<40>& fixture)
            {
                return fixture.m_Target;
            },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(false));
    CHECK_FALSE(registerOne(WithTestReferenceAccess<DescriptorFixture<40>>(
        std::move(readOnly),
        true)).m_bSuccess);

    PropertyInfo wrongGetter(
        "Target",
        PropertyValueType::SceneObjectReference,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const void*)
        {
            return PropertyAccessResult::Success(
                PropertyValue::FromInt64(7));
        },
        [](void*, const PropertyValue&)
        {
            return PropertyAccessResult::Success();
        },
        PropertyEditorMetadata{},
        {},
        {},
        SceneObjectReferenceMetadata::Actor(false));
    TypeInfo type(
        TypeId::For<DescriptorFixture<41>>(),
        "WrongReferenceGetter",
        "Tests",
        sizeof(DescriptorFixture<41>));
    type.AddProperty(WithTestReferenceAccess<DescriptorFixture<41>>(
        std::move(wrongGetter),
        true));
    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(type)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "WrongReferenceGetter",
        "Target");
    REQUIRE(identity.has_value());
    const PropertyInfo* property = registry.FindType("WrongReferenceGetter")
        ->FindProperty("Target");
    REQUIRE(property != nullptr);
    DescriptorFixture<41> fixture;
    auto prepared = property->PrepareSceneObjectReferenceAccess(
        &fixture,
        *identity,
        {});
    CHECK_FALSE(prepared.HasValue());
}

TEST_CASE(
    "Prepared scene object reference access propagates authorization capture failure",
    "[Reflection][Transaction][ReferenceAccess][CaptureFailure]")
{
    using namespace Ant::Reflection;
    const auto parsed = Ant::Scene::SceneObjectId::Parse(
        "90000000-0000-0000-0000-000000000002");
    REQUIRE(parsed.HasValue());
    PropertyInfo property = PropertyInfo::Create<
        PreparedReferenceAccessFixture,
        Ant::Scene::SceneObjectId>(
            "Target",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const PreparedReferenceAccessFixture& fixture)
            {
                return fixture.m_Target;
            },
            [](PreparedReferenceAccessFixture& fixture,
                Ant::Scene::SceneObjectId value)
            {
                fixture.m_Target = value;
            },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(true));
    property = PropertyInfo::WithSceneObjectReferenceAccess<
        PreparedReferenceAccessFixture>(
            std::move(property),
            PreparedSceneObjectReferenceAccessRegistration<
                PreparedReferenceAccessFixture>{
                .m_CaptureAuthorization = [](
                    const void*,
                    const FrozenPropertyIdentity&,
                    Ant::Scene::SceneObjectId,
                    std::uint64_t& authorizationIdentity,
                    std::uint64_t& contextStamp)
                {
                    authorizationIdentity = 41;
                    contextStamp = 73;
                    return false;
                },
                .m_ValidateExpected = [](
                    const void* owner,
                    Ant::Scene::SceneObjectId,
                    const FrozenPropertyIdentity&,
                    std::uint64_t,
                    std::uint64_t) noexcept
                {
                    ++static_cast<PreparedReferenceAccessFixture*>(
                        const_cast<void*>(owner))->m_ValidateCalls;
                    return true;
                },
            });
    TypeInfo type(
        TypeId::For<PreparedReferenceAccessFixture>(),
        "CaptureFailureReferenceAccess",
        "Tests",
        sizeof(PreparedReferenceAccessFixture));
    type.AddProperty(std::move(property));
    TypeRegistry registry;
    const RegistrationResult registration =
        registry.RegisterType(std::move(type));
    INFO(registration.m_Message);
    REQUIRE(registration.m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    const auto identity = registry.ResolveFrozenPropertyIdentity(
        "CaptureFailureReferenceAccess",
        "Target");
    REQUIRE(identity.has_value());
    const PropertyInfo* const frozenProperty = registry
        .FindType("CaptureFailureReferenceAccess")
        ->FindProperty("Target");
    REQUIRE(frozenProperty != nullptr);
    PreparedReferenceAccessFixture fixture{
        .m_Target = parsed.GetValue(),
    };

    auto prepared = frozenProperty->PrepareSceneObjectReferenceAccess(
        &fixture,
        *identity,
        parsed.GetValue());

    CHECK_FALSE(prepared.HasValue());
    CHECK(fixture.m_ValidateCalls == 0);
    CHECK(fixture.m_ApplyCalls == 0);
    CHECK(fixture.m_RestoreCalls == 0);
    CHECK(fixture.m_Target == parsed.GetValue());
}

TEST_CASE(
    "Prepared property write construction owns its payload across every allocation fault",
    "[Reflection][Transaction][PreparedWrite][Allocation]")
{
    using namespace Ant::Reflection;

    const std::string typeName(96, 'T');
    const std::string propertyName(96, 'P');
    TypeInfo type(
        TypeId::For<PreparedStringFixture>(),
        typeName,
        "Tests",
        sizeof(PreparedStringFixture));
    type.AddProperty(PropertyInfo::CreateWithPreparedWrite<
        PreparedStringFixture,
        std::string>(
        propertyName,
        PropertyValueType::String,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const PreparedStringFixture& fixture) { return fixture.m_Value; },
        [](PreparedStringFixture& fixture, std::string value)
        {
            fixture.m_Value = std::move(value);
        },
        PreparedPropertyWriteAccess<PreparedStringFixture, std::string>{
            .m_CaptureAuthorization = [](
                const void*,
                const FrozenPropertyIdentity&,
                const PropertyValue&,
                std::uint64_t& authorizationIdentity,
                std::uint64_t& candidateAssociation)
            {
                authorizationIdentity = 0;
                candidateAssociation = 0;
                return false;
            },
            .m_Apply = [](
                void*,
                std::string&&,
                const FrozenPropertyIdentity&,
                std::uint64_t,
                std::uint64_t) noexcept
            {
                return false;
            },
        },
        PropertyEditorMetadata{}));

    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(type)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    const std::optional<FrozenPropertyIdentity> identity =
        registry.ResolveFrozenPropertyIdentity(typeName, propertyName);
    REQUIRE(identity.has_value());
    const TypeInfo* frozenType = registry.FindType(typeName);
    REQUIRE(frozenType != nullptr);
    const PropertyInfo* property = frozenType->FindProperty(propertyName);
    REQUIRE(property != nullptr);

    PreparedStringFixture fixture{ .m_Value = std::string(128, 'A') };
    const PropertyValue replacement =
        PropertyValue::FromString(std::string(128, 'B'));
    bool bObservedFault = false;
    bool bObservedSuccess = false;
    for (std::size_t ordinal = 1; ordinal <= 32; ++ordinal)
    {
        g_TrackedAllocations = 0;
        g_TrackedDeletes = 0;
        g_TrackAllocationBalance = true;
        g_FailingAllocationCountdown = ordinal;
        try
        {
            auto prepared = property->PrepareStagedWrite(
                &fixture,
                *identity,
                replacement);
            g_FailingAllocationCountdown = 0;
            if (prepared.HasValue())
            {
                bObservedSuccess = true;
            }
        }
        catch (const std::bad_alloc&)
        {
            bObservedFault = true;
            g_FailingAllocationCountdown = 0;
        }
        g_FailingAllocationCountdown = 0;
        g_TrackAllocationBalance = false;
        INFO("allocation ordinal " << ordinal);
        REQUIRE(g_TrackedAllocations == g_TrackedDeletes);
        if (bObservedSuccess && ordinal > 12)
        {
            break;
        }
    }
    CHECK(bObservedFault);
    CHECK(bObservedSuccess);
    CHECK(fixture.m_Value == std::string(128, 'A'));

    if (Ant::Memory::GetTrackingMode()
        == Ant::Memory::TrackingMode::Full)
    {
        const std::size_t liveBytes =
            Ant::Memory::GetStats().m_LiveBytes;
        Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        CHECK_THROWS_AS(
            property->PrepareStagedWrite(
                &fixture,
                *identity,
                replacement),
            std::bad_alloc);
        CHECK_FALSE(PreparedPropertyWriteTestAccess::
            ClearStateAllocationFailureForTesting());
        CHECK(Ant::Memory::GetStats().m_LiveBytes == liveBytes);

        REQUIRE(PreparedPropertyWriteTestAccess::
            FailNextStateAllocationForTesting());
        CHECK_THROWS_AS(
            property->PrepareStagedWrite(
                &fixture,
                *identity,
                replacement),
            std::bad_alloc);
        CHECK_FALSE(PreparedPropertyWriteTestAccess::
            ClearStateAllocationFailureForTesting());
        CHECK(Ant::Memory::GetStats().m_LiveBytes == liveBytes);

        {
            auto first = property->PrepareStagedWrite(
                &fixture,
                *identity,
                replacement);
            auto second = property->PrepareStagedWrite(
                &fixture,
                *identity,
                replacement);
            REQUIRE(first.HasValue());
            REQUIRE(second.HasValue());
            first.GetValue() = std::move(second.GetValue());
        }
        CHECK(Ant::Memory::GetStats().m_LiveBytes == liveBytes);
    }
}

TEST_CASE(
    "FrozenPropertyIdentity is non-forgeable copied evidence without runtime identity",
    "[Reflection][Transaction][Identity][Compile]")
{
    using namespace Ant::Reflection;

    STATIC_REQUIRE_FALSE(std::is_default_constructible_v<FrozenPropertyIdentity>);
    STATIC_REQUIRE(std::is_copy_constructible_v<FrozenPropertyIdentity>);
    STATIC_REQUIRE(std::is_copy_assignable_v<FrozenPropertyIdentity>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<FrozenPropertyIdentity>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<FrozenPropertyIdentity>);
    STATIC_REQUIRE_FALSE(std::is_constructible_v<
        FrozenPropertyIdentity,
        std::string,
        std::string,
        PropertyValueType,
        PropertyTransactionPolicy,
        SchemaFingerprint>);

    const std::filesystem::path headerPath =
        std::filesystem::path(ANT_REFLECTION_PUBLIC_DIR) / "FrozenPropertyIdentity.h";
    std::ifstream input(headerPath);
    REQUIRE(input);
    const std::string source{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()};
    for (const std::string_view forbidden : {
             "TypeId",
             "TypeInfo*",
             "TypeInfo *",
             "PropertyInfo*",
             "PropertyInfo *",
             "void*",
             "void *",
             "unique_ptr",
             "shared_ptr",
             "SharedPtr",
             "std::function",
             "uintptr_t",
             "Getter",
             "Setter",
             "Callback",
             "callback",
             "m_Registry",
             "m_Object",
         })
    {
        INFO("FrozenPropertyIdentity.h must not contain " << forbidden);
        CHECK(source.find(forbidden) == std::string::npos);
    }
}

TEST_CASE(
    "FrozenPropertyIdentity resolves only exact declarations and owns evidence past registry lifetime",
    "[Reflection][Transaction][Identity]")
{
    using namespace Ant::Reflection;

    std::optional<FrozenPropertyIdentity> survivingIdentity;
    SchemaFingerprint expectedBaseFingerprint;
    {
        TypeInfo base(
            TypeId::For<SchemaFixture<40>>(),
            "IdentityBase",
            "Tests",
            sizeof(SchemaFixture<40>));
        base.AddProperty(MakeIntProperty<SchemaFixture<40>>("Value"));

        TypeInfo derived(
            TypeId::For<SchemaFixture<41>>(),
            "IdentityDerived",
            "Tests",
            sizeof(SchemaFixture<41>));
        derived.SetBaseType(TypeId::For<SchemaFixture<40>>(), "IdentityBase");
        derived.AddProperty(MakeIntProperty<SchemaFixture<41>>("DerivedValue"));

        TypeRegistry registry;
        REQUIRE(registry.RegisterType(std::move(derived)).m_bSuccess);
        REQUIRE(registry.RegisterType(std::move(base)).m_bSuccess);

        CHECK_FALSE(registry.ResolveFrozenPropertyIdentity("IdentityBase", "Value").has_value());
        REQUIRE(registry.Freeze().m_bSuccess);

        const TypeInfo* frozenBase = registry.FindType("IdentityBase");
        REQUIRE(frozenBase != nullptr);
        expectedBaseFingerprint = frozenBase->GetSchemaFingerprint();
        REQUIRE(expectedBaseFingerprint.IsValid());

        std::string declaringTypeName = "IdentityBase";
        std::string canonicalPropertyPath = "Value";
        if (Ant::Memory::GetTrackingMode()
            == Ant::Memory::TrackingMode::Full)
        {
            const std::size_t liveBytes =
                Ant::Memory::GetStats().m_LiveBytes;
            Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
            CHECK_THROWS_AS(
                registry.ResolveFrozenPropertyIdentity(
                    declaringTypeName,
                    canonicalPropertyPath),
                std::bad_alloc);
            CHECK(Ant::Memory::GetStats().m_LiveBytes == liveBytes);
        }
        const auto baseIdentity = registry.ResolveFrozenPropertyIdentity(
            declaringTypeName,
            canonicalPropertyPath);
        REQUIRE(baseIdentity.has_value());
        CHECK(baseIdentity->GetDeclaringTypeName() == "IdentityBase");
        CHECK(baseIdentity->GetCanonicalPropertyPath() == "Value");
        CHECK(baseIdentity->GetValueType() == PropertyValueType::Int64);
        CHECK(baseIdentity->GetTransactionPolicy()
            == PropertyTransactionPolicy::AutomaticValue);
        CHECK(baseIdentity->GetDeclaringTypeFingerprint() == expectedBaseFingerprint);

        declaringTypeName.assign("mutated caller storage");
        canonicalPropertyPath.assign("mutated caller path");
        CHECK(baseIdentity->GetDeclaringTypeName() == "IdentityBase");
        CHECK(baseIdentity->GetCanonicalPropertyPath() == "Value");

        CHECK_FALSE(registry.ResolveFrozenPropertyIdentity(
            "IdentityDerived",
            "Value").has_value());
        const auto derivedIdentity = registry.ResolveFrozenPropertyIdentity(
            "IdentityDerived",
            "DerivedValue");
        REQUIRE(derivedIdentity.has_value());
        CHECK(derivedIdentity->GetDeclaringTypeName() == "IdentityDerived");
        CHECK(derivedIdentity->GetCanonicalPropertyPath() == "DerivedValue");
        CHECK(derivedIdentity->GetDeclaringTypeFingerprint()
            == registry.FindType("IdentityDerived")->GetSchemaFingerprint());
        CHECK_FALSE(registry.ResolveFrozenPropertyIdentity(
            "IdentityBase",
            "Missing").has_value());
        CHECK_FALSE(registry.ResolveFrozenPropertyIdentity(
            "MissingType",
            "Value").has_value());

        FrozenPropertyIdentity copied = *baseIdentity;
        FrozenPropertyIdentity moved = std::move(copied);
        CHECK(moved.GetDeclaringTypeName() == "IdentityBase");
        CHECK(moved.GetCanonicalPropertyPath() == "Value");
        survivingIdentity = std::move(moved);
    }

    REQUIRE(survivingIdentity.has_value());
    CHECK(survivingIdentity->GetDeclaringTypeName() == "IdentityBase");
    CHECK(survivingIdentity->GetCanonicalPropertyPath() == "Value");
    CHECK(survivingIdentity->GetValueType() == PropertyValueType::Int64);
    CHECK(survivingIdentity->GetTransactionPolicy()
        == PropertyTransactionPolicy::AutomaticValue);
    CHECK(survivingIdentity->GetDeclaringTypeFingerprint() == expectedBaseFingerprint);
}

TEST_CASE(
    "RegisterType rejects descriptor-local invalidity before publishing ownership",
    "[Reflection][Transaction][Registry][Descriptor]")
{
    using namespace Ant::Reflection;

    SECTION("duplicate local property name")
    {
        TypeInfo type(
            TypeId::For<DescriptorFixture<1>>(),
            "DuplicateLocal",
            "Tests",
            sizeof(DescriptorFixture<1>));
        type.AddProperty(MakeIntProperty<DescriptorFixture<1>>("Value"));
        type.AddProperty(MakeIntProperty<DescriptorFixture<1>>("Value"));

        TypeRegistry registry;
        const RegistrationResult result = registry.RegisterType(std::move(type));
        CHECK_FALSE(result.m_bSuccess);
        CHECK(result.m_Message.find("duplicate") != std::string::npos);
        CHECK(registry.FindType("DuplicateLocal") == nullptr);
        CHECK(registry.GetTypes().empty());
    }

    SECTION("None and Unsupported are not property descriptor value types")
    {
        for (const PropertyValueType invalidType : {
                 PropertyValueType::None,
                 PropertyValueType::Unsupported,
             })
        {
            TypeInfo type(
                TypeId::For<DescriptorFixture<2>>(),
                "UnsupportedDescriptor",
                "Tests",
                sizeof(DescriptorFixture<2>));
            type.AddProperty(PropertyInfo(
                "Value",
                invalidType,
                PropertyFlags::ReadOnly,
                PropertyTransactionPolicy::NotTransactional,
                [](const void*) { return PropertyAccessResult::Success(); },
                {},
                PropertyEditorMetadata{}));

            TypeRegistry registry;
            const RegistrationResult result = registry.RegisterType(std::move(type));
            CHECK_FALSE(result.m_bSuccess);
            CHECK(registry.GetTypes().empty());
        }
    }

    SECTION("AutomaticValue requires a getter and setter and cannot be read-only")
    {
        const auto registerAutomatic = [](
                                           PropertyInfo::Getter getter,
                                           PropertyInfo::Setter setter,
                                           PropertyFlags flags)
        {
            TypeInfo type(
                TypeId::For<DescriptorFixture<3>>(),
                "AutomaticPolicy",
                "Tests",
                sizeof(DescriptorFixture<3>));
            type.AddProperty(PropertyInfo(
                "Value",
                PropertyValueType::Int64,
                flags,
                PropertyTransactionPolicy::AutomaticValue,
                std::move(getter),
                std::move(setter),
                PropertyEditorMetadata{}));
            TypeRegistry registry;
            return registry.RegisterType(std::move(type));
        };

        const PropertyInfo::Getter getter = [](const void*)
        {
            return PropertyAccessResult::Success(PropertyValue::FromInt64(0));
        };
        const PropertyInfo::Setter setter = [](void*, const PropertyValue&)
        {
            return PropertyAccessResult::Success();
        };

        CHECK_FALSE(registerAutomatic({}, setter, PropertyFlags::Editable).m_bSuccess);
        CHECK_FALSE(registerAutomatic(getter, {}, PropertyFlags::Editable).m_bSuccess);
        CHECK_FALSE(registerAutomatic(
                        getter,
                        setter,
                        PropertyFlags::Editable | PropertyFlags::ReadOnly)
                        .m_bSuccess);
        CHECK(registerAutomatic(getter, setter, PropertyFlags::Editable).m_bSuccess);
    }

    SECTION("unknown transaction policies are rejected")
    {
        TypeInfo type(
            TypeId::For<DescriptorFixture<4>>(),
            "UnknownPolicy",
            "Tests",
            sizeof(DescriptorFixture<4>));
        type.AddProperty(PropertyInfo(
            "Value",
            PropertyValueType::Int64,
            PropertyFlags::ReadOnly,
            static_cast<PropertyTransactionPolicy>(0xffu),
            [](const void*)
            {
                return PropertyAccessResult::Success(PropertyValue::FromInt64(0));
            },
            {},
            PropertyEditorMetadata{}));

        TypeRegistry registry;
        CHECK_FALSE(registry.RegisterType(std::move(type)).m_bSuccess);
        CHECK(registry.GetTypes().empty());
    }

    SECTION("explicit known policies are independent from authored flags")
    {
        const auto registerPolicy = [](PropertyTransactionPolicy policy)
        {
            TypeInfo type(
                TypeId::For<DescriptorFixture<13>>(),
                "ExplicitPolicy",
                "Tests",
                sizeof(DescriptorFixture<13>));
            type.AddProperty(MakeIntProperty<DescriptorFixture<13>>(
                "Value",
                PropertyFlags::Editable | PropertyFlags::Serializable,
                policy));
            TypeRegistry registry;
            return registry.RegisterType(std::move(type));
        };

        CHECK(registerPolicy(PropertyTransactionPolicy::NotTransactional).m_bSuccess);
        CHECK(registerPolicy(PropertyTransactionPolicy::AutomaticValue).m_bSuccess);
        CHECK(registerPolicy(PropertyTransactionPolicy::CustomChange).m_bSuccess);

        TypeInfo readOnly(
            TypeId::For<DescriptorFixture<14>>(),
            "ReadOnlyNotTransactional",
            "Tests",
            sizeof(DescriptorFixture<14>));
        readOnly.AddProperty(
            PropertyInfo::CreateReadOnly<DescriptorFixture<14>, std::int64_t>(
                "Value",
                PropertyValueType::Int64,
                PropertyFlags::Transient,
                PropertyTransactionPolicy::NotTransactional,
                [](const DescriptorFixture<14>& fixture) { return fixture.m_Value; },
                PropertyEditorMetadata{}));
        TypeRegistry readOnlyRegistry;
        CHECK(readOnlyRegistry.RegisterType(std::move(readOnly)).m_bSuccess);
    }

    SECTION("reference metadata is mandatory only for SceneObjectReference")
    {
        TypeInfo missingMetadata(
            TypeId::For<DescriptorFixture<5>>(),
            "MissingReferenceMetadata",
            "Tests",
            sizeof(DescriptorFixture<5>));
        missingMetadata.AddProperty(
            PropertyInfo::Create<DescriptorFixture<5>, Ant::Scene::SceneObjectId>(
                "Target",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const DescriptorFixture<5>& fixture) { return fixture.m_Target; },
                [](DescriptorFixture<5>& fixture, Ant::Scene::SceneObjectId target)
                {
                    fixture.m_Target = target;
                },
                PropertyEditorMetadata{}));
        TypeRegistry missingRegistry;
        CHECK_FALSE(missingRegistry.RegisterType(std::move(missingMetadata)).m_bSuccess);
        CHECK(missingRegistry.GetTypes().empty());

        TypeInfo foreignMetadata(
            TypeId::For<DescriptorFixture<6>>(),
            "ForeignReferenceMetadata",
            "Tests",
            sizeof(DescriptorFixture<6>));
        foreignMetadata.AddProperty(PropertyInfo::Create<DescriptorFixture<6>, std::int64_t>(
            "Value",
            PropertyValueType::Int64,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const DescriptorFixture<6>& fixture) { return fixture.m_Value; },
            [](DescriptorFixture<6>& fixture, std::int64_t value) { fixture.m_Value = value; },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(false)));
        TypeRegistry foreignRegistry;
        CHECK_FALSE(foreignRegistry.RegisterType(std::move(foreignMetadata)).m_bSuccess);
        CHECK(foreignRegistry.GetTypes().empty());

        TypeInfo validReference(
            TypeId::For<DescriptorFixture<7>>(),
            "ValidReferenceMetadata",
            "Tests",
            sizeof(DescriptorFixture<7>));
        validReference.AddProperty(WithTestReferenceAccess<
            DescriptorFixture<7>>(
            PropertyInfo::Create<DescriptorFixture<7>, Ant::Scene::SceneObjectId>(
                "Target",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const DescriptorFixture<7>& fixture) { return fixture.m_Target; },
                [](DescriptorFixture<7>& fixture, Ant::Scene::SceneObjectId target)
                {
                    fixture.m_Target = target;
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Component(false)),
            true));
        TypeRegistry validRegistry;
        CHECK(validRegistry.RegisterType(std::move(validReference)).m_bSuccess);
    }
}

TEST_CASE("PropertyValue semantic equality is exact for every supported kind", "[Reflection][Transaction][Value]")
{
    using Ant::Reflection::PropertyValue;

    const auto parsedA = Ant::Scene::SceneObjectId::Parse(
        "00112233-4455-6677-8899-aabbccddeeff");
    const auto parsedB = Ant::Scene::SceneObjectId::Parse(
        "10112233-4455-6677-8899-aabbccddeeff");
    REQUIRE(parsedA.HasValue());
    REQUIRE(parsedB.HasValue());

    Ant::Math::Transform transform = Ant::Math::Transform::Identity();
    transform.SetLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    transform.SetScale3D(Ant::Math::Vector3(2.0, 3.0, 4.0));

    const std::vector<std::pair<PropertyValue, PropertyValue>> equalPairs = {
        { PropertyValue::None(), PropertyValue::None() },
        { PropertyValue::FromBool(true), PropertyValue::FromBool(true) },
        { PropertyValue::FromInt64(-42), PropertyValue::FromInt64(-42) },
        { PropertyValue::FromUInt64(42), PropertyValue::FromUInt64(42) },
        { PropertyValue::FromFloat(1.25f), PropertyValue::FromFloat(1.25f) },
        { PropertyValue::FromDouble(2.5), PropertyValue::FromDouble(2.5) },
        { PropertyValue::FromString("value"), PropertyValue::FromString("value") },
        { PropertyValue::FromVector2(Ant::Math::Vector2(1.0, 2.0)), PropertyValue::FromVector2(Ant::Math::Vector2(1.0, 2.0)) },
        { PropertyValue::FromVector3(Ant::Math::Vector3(1.0, 2.0, 3.0)), PropertyValue::FromVector3(Ant::Math::Vector3(1.0, 2.0, 3.0)) },
        { PropertyValue::FromQuaternion(Ant::Math::Quaternion(0.1, 0.2, 0.3, 0.4)), PropertyValue::FromQuaternion(Ant::Math::Quaternion(0.1, 0.2, 0.3, 0.4)) },
        { PropertyValue::FromTransform(transform), PropertyValue::FromTransform(transform) },
        { PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 0.4f)), PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 0.4f)) },
        { PropertyValue::FromAssetReference("asset://Meshes/Cube.antmesh"), PropertyValue::FromAssetReference("asset://Meshes/Cube.antmesh") },
        { PropertyValue::FromSceneObjectReference(parsedA.GetValue()), PropertyValue::FromSceneObjectReference(parsedA.GetValue()) },
    };

    for (const auto& [lhs, rhs] : equalPairs)
    {
        CHECK(lhs.IsSemanticallyEqual(rhs));
        CHECK(rhs.IsSemanticallyEqual(lhs));
    }

    CHECK_FALSE(PropertyValue::FromBool(false).IsSemanticallyEqual(PropertyValue::FromBool(true)));
    CHECK_FALSE(PropertyValue::None().IsSemanticallyEqual(PropertyValue::FromBool(false)));
    CHECK_FALSE(PropertyValue::FromInt64(-1).IsSemanticallyEqual(PropertyValue::FromInt64(1)));
    CHECK_FALSE(PropertyValue::FromUInt64(1).IsSemanticallyEqual(PropertyValue::FromUInt64(2)));
    CHECK_FALSE(PropertyValue::FromInt64(1).IsSemanticallyEqual(PropertyValue::FromUInt64(1)));
    CHECK_FALSE(PropertyValue::FromFloat(1.0f).IsSemanticallyEqual(PropertyValue::FromFloat(1.000001f)));
    CHECK_FALSE(PropertyValue::FromDouble(1.0).IsSemanticallyEqual(PropertyValue::FromDouble(1.0000000001)));
    CHECK_FALSE(PropertyValue::FromString("a").IsSemanticallyEqual(PropertyValue::FromString("b")));
    CHECK_FALSE(PropertyValue::FromVector2(Ant::Math::Vector2(1.0, 2.0)).IsSemanticallyEqual(
        PropertyValue::FromVector2(Ant::Math::Vector2(1.0, 3.0))));
    CHECK_FALSE(PropertyValue::FromVector3(Ant::Math::Vector3(1.0, 2.0, 3.0)).IsSemanticallyEqual(
        PropertyValue::FromVector3(Ant::Math::Vector3(1.0, 2.0, 4.0))));
    CHECK_FALSE(PropertyValue::FromQuaternion(Ant::Math::Quaternion(0.1, 0.2, 0.3, 0.4)).IsSemanticallyEqual(
        PropertyValue::FromQuaternion(Ant::Math::Quaternion(0.1, 0.2, 0.3, 0.5))));
    CHECK_FALSE(PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 0.4f)).IsSemanticallyEqual(
        PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 0.5f))));
    CHECK_FALSE(PropertyValue::FromAssetReference("asset://Meshes/A.antmesh").IsSemanticallyEqual(
        PropertyValue::FromAssetReference("asset://Meshes/B.antmesh")));
    CHECK_FALSE(PropertyValue::FromSceneObjectReference(parsedA.GetValue()).IsSemanticallyEqual(
        PropertyValue::FromSceneObjectReference(parsedB.GetValue())));
    CHECK(PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{}).IsSemanticallyEqual(
        PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{})));
    CHECK_FALSE(PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{}).IsSemanticallyEqual(
        PropertyValue::FromSceneObjectReference(parsedA.GetValue())));

    const float floatNan = std::numeric_limits<float>::quiet_NaN();
    const double doubleNan = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(PropertyValue::FromFloat(floatNan).IsSemanticallyEqual(PropertyValue::FromFloat(floatNan)));
    CHECK_FALSE(PropertyValue::FromDouble(doubleNan).IsSemanticallyEqual(PropertyValue::FromDouble(doubleNan)));
    CHECK(PropertyValue::FromFloat(0.0f).IsSemanticallyEqual(PropertyValue::FromFloat(-0.0f)));
    CHECK(PropertyValue::FromDouble(0.0).IsSemanticallyEqual(PropertyValue::FromDouble(-0.0)));
}

TEST_CASE("PropertyValue Transform equality observes all matrix override elements", "[Reflection][Transaction][Value][Transform]")
{
    Ant::Math::Transform decomposed = Ant::Math::Transform::Identity();
    Ant::Math::Matrix4x4 overriddenMatrix = decomposed.ToMatrix();
    overriddenMatrix.Set(0, 3, 0.25);
    const Ant::Math::Transform overridden = Ant::Math::Transform::FromMatrix(overriddenMatrix);

    CHECK(overridden.GetLocation().X() == decomposed.GetLocation().X());
    CHECK(overridden.GetLocation().Y() == decomposed.GetLocation().Y());
    CHECK(overridden.GetLocation().Z() == decomposed.GetLocation().Z());
    CHECK(overridden.GetScale3D().X() == decomposed.GetScale3D().X());
    CHECK(overridden.GetScale3D().Y() == decomposed.GetScale3D().Y());
    CHECK(overridden.GetScale3D().Z() == decomposed.GetScale3D().Z());
    CHECK(overridden.GetRotation().X() == decomposed.GetRotation().X());
    CHECK(overridden.GetRotation().Y() == decomposed.GetRotation().Y());
    CHECK(overridden.GetRotation().Z() == decomposed.GetRotation().Z());
    CHECK(overridden.GetRotation().W() == decomposed.GetRotation().W());

    const Ant::Reflection::PropertyValue plainValue =
        Ant::Reflection::PropertyValue::FromTransform(decomposed);
    const Ant::Reflection::PropertyValue overriddenValue =
        Ant::Reflection::PropertyValue::FromTransform(overridden);
    CHECK_FALSE(plainValue.IsSemanticallyEqual(overriddenValue));
}

TEST_CASE("PropertyValue accounting includes owned dynamic reservations", "[Reflection][Transaction][Value][Accounting]")
{
    using Ant::Reflection::PropertyValue;

    PropertyValue emptyString = PropertyValue::FromString({});
    CHECK(emptyString.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + emptyString.AsString().capacity() + 1);

    std::string longText(4096, 'x');
    PropertyValue longString = PropertyValue::FromString(longText);
    CHECK(longString.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + longString.AsString().capacity() + 1);

    PropertyValue asset = PropertyValue::FromAssetReference(
        "asset://A/Long/Path/That/Owns/Storage.antasset");
    CHECK(asset.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + asset.AsAssetReference().m_Path.capacity() + 1);

    PropertyValue emptyAsset = PropertyValue::FromAssetReference({});
    CHECK(emptyAsset.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + emptyAsset.AsAssetReference().m_Path.capacity() + 1);

    const PropertyValue copied = longString;
    CHECK(copied.IsSemanticallyEqual(longString));
    CHECK(copied.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + copied.AsString().capacity() + 1);

    PropertyValue moved = std::move(asset);
    CHECK(moved.AsAssetReference().m_Path == "asset://A/Long/Path/That/Owns/Storage.antasset");
    CHECK(moved.GetAccountedMemoryCost()
        == sizeof(PropertyValue) + moved.AsAssetReference().m_Path.capacity() + 1);

    const std::vector<PropertyValue> fixedCostValues = {
        PropertyValue::None(),
        PropertyValue::FromBool(true),
        PropertyValue::FromInt64(-1),
        PropertyValue::FromUInt64(1),
        PropertyValue::FromFloat(1.0f),
        PropertyValue::FromDouble(1.0),
        PropertyValue::FromVector2(Ant::Math::Vector2(1.0, 2.0)),
        PropertyValue::FromVector3(Ant::Math::Vector3(1.0, 2.0, 3.0)),
        PropertyValue::FromQuaternion(Ant::Math::Quaternion::Identity()),
        PropertyValue::FromTransform(Ant::Math::Transform::Identity()),
        PropertyValue::FromLinearColor(Ant::Math::LinearColor(1.0f, 0.0f, 0.0f, 1.0f)),
        PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{}),
    };
    for (const PropertyValue& value : fixedCostValues)
    {
        CHECK(value.GetAccountedMemoryCost() == sizeof(PropertyValue));
    }
}

TEST_CASE(
    "PropertyValue copy and move operations retain owned semantic payloads",
    "[Reflection][Transaction][Value][Ownership]")
{
    using Ant::Reflection::PropertyValue;

    STATIC_REQUIRE(std::is_copy_constructible_v<PropertyValue>);
    STATIC_REQUIRE(std::is_copy_assignable_v<PropertyValue>);
    STATIC_REQUIRE(std::is_nothrow_move_constructible_v<PropertyValue>);
    STATIC_REQUIRE(std::is_nothrow_move_assignable_v<PropertyValue>);

    const PropertyValue original = PropertyValue::FromString(std::string(512, 's'));
    PropertyValue copyConstructed(original);
    CHECK(copyConstructed.IsSemanticallyEqual(original));
    CHECK(copyConstructed.AsString().data() != original.AsString().data());

    PropertyValue copyAssigned = PropertyValue::None();
    copyAssigned = original;
    CHECK(copyAssigned.IsSemanticallyEqual(original));
    CHECK(copyAssigned.AsString().data() != original.AsString().data());

    PropertyValue moveConstructed(std::move(copyConstructed));
    CHECK(moveConstructed.IsSemanticallyEqual(original));

    PropertyValue moveAssigned = PropertyValue::FromBool(false);
    moveAssigned = std::move(copyAssigned);
    CHECK(moveAssigned.IsSemanticallyEqual(original));

    const PropertyValue asset = PropertyValue::FromAssetReference(
        "asset://Materials/OwnedPayload.antmat");
    PropertyValue copiedAsset = asset;
    CHECK(copiedAsset.IsSemanticallyEqual(asset));
    CHECK(copiedAsset.AsAssetReference().m_Path.data()
        != asset.AsAssetReference().m_Path.data());
}

TEST_CASE("PropertyInfo validates pure domains before object-aware state and mutation", "[Reflection][Transaction][Validation]")
{
    using namespace Ant::Reflection;

    std::size_t domainCalls = 0;
    std::size_t objectCalls = 0;
    PropertyInfo property = PropertyInfo::Create<ValidationFixture, std::int64_t>(
        "Value",
        PropertyValueType::Int64,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const ValidationFixture& fixture) { return fixture.m_Value; },
        [](ValidationFixture& fixture, std::int64_t value)
        {
            fixture.m_Value = value;
            ++fixture.m_SetterCalls;
        },
        PropertyEditorMetadata{},
        [&domainCalls](const PropertyValue& value)
        {
            ++domainCalls;
            return value.AsInt64() >= 0
                ? PropertyValidationResult::Success()
                : PropertyValidationResult::Failure("value must be nonnegative");
        },
        [&objectCalls](const void* object, const PropertyValue& value)
        {
            ++objectCalls;
            const auto& fixture = *static_cast<const ValidationFixture*>(object);
            return value.AsInt64() <= fixture.m_Maximum
                ? PropertyValidationResult::Success()
                : PropertyValidationResult::Failure("value exceeds owner maximum");
        });

    ValidationFixture fixture;
    const ValidationFixture original = fixture;

    PropertyValidationResult wrongType = property.ValidateValueDomain(PropertyValue::FromBool(true));
    CHECK_FALSE(wrongType.m_bSuccess);
    CHECK(domainCalls == 0);
    CHECK(objectCalls == 0);

    PropertyValidationResult invalidDomain = property.ValidateValueDomain(PropertyValue::FromInt64(-1));
    CHECK_FALSE(invalidDomain.m_bSuccess);
    CHECK(domainCalls == 1);
    CHECK(objectCalls == 0);
    CHECK(fixture.m_Value == original.m_Value);
    CHECK(fixture.m_SetterCalls == original.m_SetterCalls);

    PropertyValidationResult invalidOwner = property.ValidateValue(&fixture, PropertyValue::FromInt64(11));
    CHECK_FALSE(invalidOwner.m_bSuccess);
    CHECK(domainCalls == 2);
    CHECK(objectCalls == 1);
    CHECK(fixture.m_Value == original.m_Value);
    CHECK(fixture.m_SetterCalls == original.m_SetterCalls);

    PropertyValidationResult validStaged = property.ValidateValue(&fixture, PropertyValue::FromInt64(7));
    REQUIRE(validStaged.m_bSuccess);
    CHECK(domainCalls == 3);
    CHECK(objectCalls == 2);
    CHECK(fixture.m_Value == original.m_Value);

    const PropertyAccessResult rejected = property.SetValue(&fixture, PropertyValue::FromInt64(12));
    CHECK_FALSE(rejected.m_bSuccess);
    CHECK(domainCalls == 4);
    CHECK(objectCalls == 3);
    CHECK(fixture.m_Value == original.m_Value);
    CHECK(fixture.m_SetterCalls == original.m_SetterCalls);

    const PropertyAccessResult accepted = property.SetValue(&fixture, PropertyValue::FromInt64(8));
    REQUIRE(accepted.m_bSuccess);
    CHECK(domainCalls == 5);
    CHECK(objectCalls == 4);
    CHECK(fixture.m_Value == 8);
    CHECK(fixture.m_SetterCalls == 1);
}

TEST_CASE(
    "PropertyInfo propagates exceptions thrown by a typed setter",
    "[Reflection][Transaction][Validation]")
{
    using namespace Ant::Reflection;

    std::size_t setterCalls = 0;
    PropertyInfo property = PropertyInfo::Create<ValidationFixture, std::int64_t>(
        "Value",
        PropertyValueType::Int64,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const ValidationFixture& fixture) { return fixture.m_Value; },
        [&setterCalls](ValidationFixture&, std::int64_t)
        {
            ++setterCalls;
            throw std::bad_variant_access();
        },
        PropertyEditorMetadata{});

    ValidationFixture fixture;
    const ValidationFixture original = fixture;

    CHECK_THROWS_AS(
        property.SetValue(&fixture, PropertyValue::FromInt64(8)),
        std::bad_variant_access);
    CHECK(setterCalls == 1);
    CHECK(fixture.m_Value == original.m_Value);
    CHECK(fixture.m_Maximum == original.m_Maximum);
    CHECK(fixture.m_SetterCalls == original.m_SetterCalls);
}

TEST_CASE("PropertyInfo rejects getter mismatch read-only writes and required null references", "[Reflection][Transaction][Validation]")
{
    using namespace Ant::Reflection;

    ValidationFixture fixture;
    PropertyInfo mismatchedGetter(
        "BrokenGetter",
        PropertyValueType::Int64,
        PropertyFlags::ReadOnly,
        PropertyTransactionPolicy::NotTransactional,
        [](const void*)
        {
            return PropertyAccessResult::Success(PropertyValue::FromString("wrong"));
        },
        {},
        PropertyEditorMetadata{});
    const PropertyAccessResult getterResult = mismatchedGetter.GetValue(&fixture);
    CHECK_FALSE(getterResult.m_bSuccess);
    CHECK(getterResult.m_Message.find("getter") != std::string::npos);

    PropertyInfo readOnly = PropertyInfo::CreateReadOnly<ValidationFixture, std::int64_t>(
        "ReadOnlyValue",
        PropertyValueType::Int64,
        PropertyFlags::Transient,
        PropertyTransactionPolicy::NotTransactional,
        [](const ValidationFixture& value) { return value.m_Value; },
        PropertyEditorMetadata{});
    const PropertyAccessResult readOnlySet =
        readOnly.SetValue(&fixture, PropertyValue::FromInt64(9));
    CHECK_FALSE(readOnlySet.m_bSuccess);
    CHECK(fixture.m_Value == 5);
    CHECK(fixture.m_SetterCalls == 0);

    PropertyInfo requiredReference =
        PropertyInfo::Create<ReferenceValidationFixture, Ant::Scene::SceneObjectId>(
            "RequiredTarget",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const ReferenceValidationFixture& value) { return value.m_Target; },
            [](ReferenceValidationFixture& value, Ant::Scene::SceneObjectId target)
            {
                value.m_Target = target;
            },
            PropertyEditorMetadata{},
            {},
            {},
            SceneObjectReferenceMetadata::Actor(true, "ExpectedActor"));

    ReferenceValidationFixture referenceFixture;
    const PropertyValidationResult nullDomain = requiredReference.ValidateValueDomain(
        PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{}));
    CHECK_FALSE(nullDomain.m_bSuccess);
    const PropertyAccessResult nullSet = requiredReference.SetValue(
        &referenceFixture,
        PropertyValue::FromSceneObjectReference(Ant::Scene::SceneObjectId{}));
    CHECK_FALSE(nullSet.m_bSuccess);
    CHECK_FALSE(referenceFixture.m_Target.IsValid());
}

TEST_CASE("Freeze rejects then retries a missing expected reflected reference type atomically", "[Reflection][Transaction][Validation][Registry]")
{
    using namespace Ant::Reflection;

    TypeInfo owner(
        TypeId::For<ReferenceValidationFixture>(),
        "ReferenceValidationFixture",
        "Tests",
        sizeof(ReferenceValidationFixture));
    owner.AddProperty(WithTestReferenceAccess<ReferenceValidationFixture>(
        PropertyInfo::Create<ReferenceValidationFixture, Ant::Scene::SceneObjectId>(
        "Target",
        PropertyValueType::SceneObjectReference,
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue,
        [](const ReferenceValidationFixture& fixture) { return fixture.m_Target; },
        [](ReferenceValidationFixture& fixture, Ant::Scene::SceneObjectId target)
        {
            fixture.m_Target = target;
        },
        PropertyEditorMetadata{},
        {},
        {},
        SceneObjectReferenceMetadata::Component(false, "MissingComponentType")),
        true));

    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(owner)).m_bSuccess);
    const RegistrationResult freeze = registry.Freeze();
    CHECK_FALSE(freeze.m_bSuccess);
    CHECK_FALSE(registry.IsFrozen());
    CHECK_FALSE(registry.GetSchemaFingerprint().IsValid());
    const TypeInfo* registeredOwner = registry.FindType("ReferenceValidationFixture");
    REQUIRE(registeredOwner != nullptr);
    CHECK_FALSE(registeredOwner->GetSchemaFingerprint().IsValid());

    TypeInfo expectedType(
        TypeId::For<DescriptorFixture<8>>(),
        "MissingComponentType",
        "Tests",
        sizeof(DescriptorFixture<8>));
    REQUIRE(registry.RegisterType(std::move(expectedType)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    CHECK(registry.IsFrozen());
    CHECK(registry.GetSchemaFingerprint().IsValid());
    CHECK(registeredOwner->GetSchemaFingerprint().IsValid());
}

TEST_CASE(
    "Freeze rejects inherited property shadowing without partial fingerprint publication",
    "[Reflection][Transaction][Schema][Inheritance]")
{
    using namespace Ant::Reflection;

    TypeInfo base(
        TypeId::For<DescriptorFixture<9>>(),
        "ShadowBase",
        "Tests",
        sizeof(DescriptorFixture<9>));
    base.AddProperty(MakeIntProperty<DescriptorFixture<9>>("Value"));

    TypeInfo derived(
        TypeId::For<DescriptorFixture<10>>(),
        "ShadowDerived",
        "Tests",
        sizeof(DescriptorFixture<10>));
    derived.SetBaseType(TypeId::For<DescriptorFixture<9>>(), "ShadowBase");
    derived.AddProperty(MakeIntProperty<DescriptorFixture<10>>("Value"));

    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(derived)).m_bSuccess);
    REQUIRE(registry.RegisterType(std::move(base)).m_bSuccess);

    const RegistrationResult freeze = registry.Freeze();
    CHECK_FALSE(freeze.m_bSuccess);
    CHECK(freeze.m_Message.find("ShadowDerived") != std::string::npos);
    CHECK(freeze.m_Message.find("Value") != std::string::npos);
    CHECK_FALSE(registry.IsFrozen());
    CHECK_FALSE(registry.GetSchemaFingerprint().IsValid());
    REQUIRE(registry.FindType("ShadowBase") != nullptr);
    REQUIRE(registry.FindType("ShadowDerived") != nullptr);
    CHECK_FALSE(registry.FindType("ShadowBase")->GetSchemaFingerprint().IsValid());
    CHECK_FALSE(registry.FindType("ShadowDerived")->GetSchemaFingerprint().IsValid());
}

TEST_CASE(
    "Freeze allocation failures preserve all-or-nothing publication and remain retryable",
    "[Reflection][Transaction][Schema][Allocation]")
{
    using namespace Ant::Reflection;

    const auto makeRegistry = []
    {
        TypeInfo base(
            TypeId::For<DescriptorFixture<11>>(),
            "AtomicBase",
            "Tests",
            sizeof(DescriptorFixture<11>));
        base.AddProperty(MakeIntProperty<DescriptorFixture<11>>("BaseValue"));

        TypeInfo derived(
            TypeId::For<DescriptorFixture<12>>(),
            "AtomicDerived",
            "Tests",
            sizeof(DescriptorFixture<12>));
        derived.SetBaseType(TypeId::For<DescriptorFixture<11>>(), "AtomicBase");
        derived.AddProperty(MakeIntProperty<DescriptorFixture<12>>("DerivedValue"));

        TypeRegistry registry;
        if (!registry.RegisterType(std::move(derived)).m_bSuccess
            || !registry.RegisterType(std::move(base)).m_bSuccess)
        {
            throw std::runtime_error("atomic freeze fixture registration failed");
        }
        return registry;
    };

    TypeRegistry registry = makeRegistry();
    REQUIRE(FreezeThrowsAtAllocation(registry, 4));
    CHECK_FALSE(registry.IsFrozen());
    CHECK_FALSE(registry.GetSchemaFingerprint().IsValid());
    REQUIRE(registry.FindType("AtomicBase") != nullptr);
    REQUIRE(registry.FindType("AtomicDerived") != nullptr);
    CHECK_FALSE(registry.FindType("AtomicBase")->GetSchemaFingerprint().IsValid());
    CHECK_FALSE(registry.FindType("AtomicDerived")->GetSchemaFingerprint().IsValid());

    REQUIRE(registry.Freeze().m_bSuccess);
    CHECK(registry.IsFrozen());
    CHECK(registry.GetSchemaFingerprint().IsValid());
    CHECK(registry.FindType("AtomicBase")->GetSchemaFingerprint().IsValid());
    CHECK(registry.FindType("AtomicDerived")->GetSchemaFingerprint().IsValid());
}

TEST_CASE("Schema fingerprints ignore registration order runtime identity and UI metadata", "[Reflection][Transaction][Schema]")
{
    using namespace Ant::Reflection;

    TypeRegistry first = MakeEquivalentSchemaRegistry<SchemaFixture<1>, SchemaFixture<2>>(false);
    TypeRegistry second = MakeEquivalentSchemaRegistry<SchemaFixture<3>, SchemaFixture<4>>(true);

    REQUIRE(first.GetSchemaFingerprint().IsValid());
    CHECK(first.GetSchemaFingerprint() == second.GetSchemaFingerprint());
    REQUIRE(first.FindType("SchemaBase") != nullptr);
    REQUIRE(second.FindType("SchemaBase") != nullptr);
    REQUIRE(first.FindType("SchemaDerived") != nullptr);
    REQUIRE(second.FindType("SchemaDerived") != nullptr);
    CHECK(first.FindType("SchemaBase")->GetSchemaFingerprint()
        == second.FindType("SchemaBase")->GetSchemaFingerprint());
    CHECK(first.FindType("SchemaDerived")->GetSchemaFingerprint()
        == second.FindType("SchemaDerived")->GetSchemaFingerprint());
}

TEST_CASE(
    "Schema fingerprints canonicalize the resolved base type name",
    "[Reflection][Transaction][Schema]")
{
    using namespace Ant::Reflection;

    const auto makeRegistry = [](std::string suppliedBaseTypeName)
    {
        TypeInfo base(
            TypeId::For<SchemaFixture<31>>(),
            "CanonicalBase",
            "Tests",
            sizeof(SchemaFixture<31>));
        base.AddProperty(MakeIntProperty<SchemaFixture<31>>("BaseValue"));

        TypeInfo derived(
            TypeId::For<SchemaFixture<32>>(),
            "CanonicalDerived",
            "Tests",
            sizeof(SchemaFixture<32>));
        derived.SetBaseType(
            TypeId::For<SchemaFixture<31>>(),
            std::move(suppliedBaseTypeName));
        derived.AddProperty(MakeIntProperty<SchemaFixture<32>>("DerivedValue"));

        TypeRegistry registry;
        if (!registry.RegisterType(std::move(base)).m_bSuccess
            || !registry.RegisterType(std::move(derived)).m_bSuccess)
        {
            throw std::runtime_error("canonical base-name fixture registration failed");
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::runtime_error(freeze.m_Message);
        }
        return registry;
    };

    TypeRegistry exactName = makeRegistry("CanonicalBase");
    TypeRegistry emptyName = makeRegistry("");
    TypeRegistry wrongName = makeRegistry("CallerSuppliedAlias");

    const TypeInfo* exactDerived = exactName.FindType("CanonicalDerived");
    const TypeInfo* emptyDerived = emptyName.FindType("CanonicalDerived");
    const TypeInfo* wrongDerived = wrongName.FindType("CanonicalDerived");
    REQUIRE(exactDerived != nullptr);
    REQUIRE(emptyDerived != nullptr);
    REQUIRE(wrongDerived != nullptr);
    REQUIRE(exactDerived->GetBaseType() == TypeId::For<SchemaFixture<31>>());
    REQUIRE(emptyDerived->GetBaseType() == exactDerived->GetBaseType());
    REQUIRE(wrongDerived->GetBaseType() == exactDerived->GetBaseType());

    CHECK(emptyDerived->GetSchemaFingerprint() == exactDerived->GetSchemaFingerprint());
    CHECK(wrongDerived->GetSchemaFingerprint() == exactDerived->GetSchemaFingerprint());
    CHECK(emptyName.GetSchemaFingerprint() == exactName.GetSchemaFingerprint());
    CHECK(wrongName.GetSchemaFingerprint() == exactName.GetSchemaFingerprint());
}

TEST_CASE("Schema fingerprints observe property order inheritance flags policy type and reference metadata", "[Reflection][Transaction][Schema]")
{
    using namespace Ant::Reflection;

    auto makeSingleTypeRegistry = [](TypeInfo type)
    {
        TypeRegistry registry;
        if (!registry.RegisterType(std::move(type)).m_bSuccess)
        {
            throw std::runtime_error("schema fixture registration failed");
        }
        const RegistrationResult freeze = registry.Freeze();
        if (!freeze.m_bSuccess)
        {
            throw std::runtime_error(freeze.m_Message);
        }
        return registry;
    };

    TypeInfo orderedA(TypeId::For<SchemaFixture<10>>(), "Ordered", "Tests", sizeof(SchemaFixture<10>));
    orderedA.AddProperty(MakeIntProperty<SchemaFixture<10>>("First"));
    orderedA.AddProperty(MakeSecondIntProperty<SchemaFixture<10>>("Second"));
    TypeRegistry orderedRegistryA = makeSingleTypeRegistry(std::move(orderedA));

    TypeInfo orderedB(TypeId::For<SchemaFixture<11>>(), "Ordered", "Tests", sizeof(SchemaFixture<11>));
    orderedB.AddProperty(MakeSecondIntProperty<SchemaFixture<11>>("Second"));
    orderedB.AddProperty(MakeIntProperty<SchemaFixture<11>>("First"));
    TypeRegistry orderedRegistryB = makeSingleTypeRegistry(std::move(orderedB));
    CHECK(orderedRegistryA.GetSchemaFingerprint() != orderedRegistryB.GetSchemaFingerprint());

    TypeInfo flagA(TypeId::For<SchemaFixture<12>>(), "Changed", "Tests", sizeof(SchemaFixture<12>));
    flagA.AddProperty(MakeIntProperty<SchemaFixture<12>>(
        "Value",
        PropertyFlags::Editable | PropertyFlags::Serializable));
    TypeRegistry flagRegistryA = makeSingleTypeRegistry(std::move(flagA));
    TypeInfo flagB(TypeId::For<SchemaFixture<13>>(), "Changed", "Tests", sizeof(SchemaFixture<13>));
    flagB.AddProperty(MakeIntProperty<SchemaFixture<13>>(
        "Value",
        PropertyFlags::Editable | PropertyFlags::Serializable | PropertyFlags::Transient));
    TypeRegistry flagRegistryB = makeSingleTypeRegistry(std::move(flagB));
    CHECK(flagRegistryA.GetSchemaFingerprint() != flagRegistryB.GetSchemaFingerprint());

    TypeInfo policyA(TypeId::For<SchemaFixture<14>>(), "Policy", "Tests", sizeof(SchemaFixture<14>));
    policyA.AddProperty(MakeIntProperty<SchemaFixture<14>>(
        "Value",
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::AutomaticValue));
    TypeRegistry policyRegistryA = makeSingleTypeRegistry(std::move(policyA));
    TypeInfo policyB(TypeId::For<SchemaFixture<15>>(), "Policy", "Tests", sizeof(SchemaFixture<15>));
    policyB.AddProperty(MakeIntProperty<SchemaFixture<15>>(
        "Value",
        PropertyFlags::Editable | PropertyFlags::Serializable,
        PropertyTransactionPolicy::CustomChange));
    TypeRegistry policyRegistryB = makeSingleTypeRegistry(std::move(policyB));
    CHECK(policyRegistryA.GetSchemaFingerprint() != policyRegistryB.GetSchemaFingerprint());

    auto makeRawProperty = [](PropertyValueType type)
    {
        return PropertyInfo(
            "Value",
            type,
            PropertyFlags::ReadOnly,
            PropertyTransactionPolicy::NotTransactional,
            [type](const void*)
            {
                return type == PropertyValueType::Bool
                    ? PropertyAccessResult::Success(PropertyValue::FromBool(false))
                    : PropertyAccessResult::Success(PropertyValue::FromInt64(0));
            },
            {},
            PropertyEditorMetadata{});
    };
    TypeInfo valueTypeA(TypeId::For<SchemaFixture<16>>(), "ValueType", "Tests", 1);
    valueTypeA.AddProperty(makeRawProperty(PropertyValueType::Bool));
    TypeRegistry valueTypeRegistryA = makeSingleTypeRegistry(std::move(valueTypeA));
    TypeInfo valueTypeB(TypeId::For<SchemaFixture<17>>(), "ValueType", "Tests", 2);
    valueTypeB.AddProperty(makeRawProperty(PropertyValueType::Int64));
    TypeRegistry valueTypeRegistryB = makeSingleTypeRegistry(std::move(valueTypeB));
    CHECK(valueTypeRegistryA.GetSchemaFingerprint() != valueTypeRegistryB.GetSchemaFingerprint());

    auto makeReferenceRegistry = [](bool bRequired, SceneObjectReferenceKind kind)
    {
        TypeInfo type(TypeId::For<SchemaFixture<18>>(), "Reference", "Tests", sizeof(SchemaFixture<18>));
        const SceneObjectReferenceMetadata metadata = kind == SceneObjectReferenceKind::Actor
            ? SceneObjectReferenceMetadata::Actor(bRequired)
            : SceneObjectReferenceMetadata::Component(bRequired);
        type.AddProperty(WithTestReferenceAccess<SchemaFixture<18>>(
            PropertyInfo::Create<SchemaFixture<18>, Ant::Scene::SceneObjectId>(
            "Target",
            PropertyValueType::SceneObjectReference,
            PropertyFlags::Editable | PropertyFlags::Serializable,
            PropertyTransactionPolicy::AutomaticValue,
            [](const SchemaFixture<18>& fixture) { return fixture.m_Target; },
            [](SchemaFixture<18>& fixture, Ant::Scene::SceneObjectId target) { fixture.m_Target = target; },
            PropertyEditorMetadata{},
            {},
            {},
            metadata),
            !bRequired));
        TypeRegistry registry;
        if (!registry.RegisterType(std::move(type)).m_bSuccess || !registry.Freeze().m_bSuccess)
        {
            throw std::runtime_error("reference schema fixture failed");
        }
        return registry;
    };
    TypeRegistry optionalActor = makeReferenceRegistry(false, SceneObjectReferenceKind::Actor);
    TypeRegistry requiredActor = makeReferenceRegistry(true, SceneObjectReferenceKind::Actor);
    TypeRegistry optionalComponent = makeReferenceRegistry(false, SceneObjectReferenceKind::Component);
    CHECK(optionalActor.GetSchemaFingerprint() != requiredActor.GetSchemaFingerprint());
    CHECK(optionalActor.GetSchemaFingerprint() != optionalComponent.GetSchemaFingerprint());

    TypeRegistry inheritedA = MakeEquivalentSchemaRegistry<SchemaFixture<20>, SchemaFixture<21>>(false);
    TypeInfo changedBase(TypeId::For<SchemaFixture<22>>(), "SchemaBase", "Tests", sizeof(SchemaFixture<22>));
    changedBase.AddProperty(MakeIntProperty<SchemaFixture<22>>("ChangedBaseValue"));
    TypeInfo sameDerived(TypeId::For<SchemaFixture<23>>(), "SchemaDerived", "Tests", sizeof(SchemaFixture<23>));
    sameDerived.SetBaseType(TypeId::For<SchemaFixture<22>>(), "SchemaBase");
    sameDerived.AddProperty(MakeIntProperty<SchemaFixture<23>>("DerivedValue"));
    TypeRegistry inheritedB;
    REQUIRE(inheritedB.RegisterType(std::move(changedBase)).m_bSuccess);
    REQUIRE(inheritedB.RegisterType(std::move(sameDerived)).m_bSuccess);
    REQUIRE(inheritedB.Freeze().m_bSuccess);
    CHECK(inheritedA.FindType("SchemaDerived")->GetSchemaFingerprint()
        != inheritedB.FindType("SchemaDerived")->GetSchemaFingerprint());
}

TEST_CASE("Schema fingerprint normalization reserves zero and representative schema is golden", "[Reflection][Transaction][Schema][Golden]")
{
    using namespace Ant::Reflection;

    CHECK_FALSE(SchemaFingerprint{}.IsValid());
    CHECK(SchemaFingerprint::NormalizeComputedForTesting(0u, 0u) == SchemaFingerprint(0u, 1u));
    CHECK(SchemaFingerprint::NormalizeComputedForTesting(7u, 9u) == SchemaFingerprint(7u, 9u));

    TypeInfo golden(TypeId::For<SchemaFixture<30>>(), "GoldenType", "Tests", sizeof(SchemaFixture<30>));
    golden.AddProperty(MakeIntProperty<SchemaFixture<30>>("Value"));
    TypeRegistry registry;
    REQUIRE(registry.RegisterType(std::move(golden)).m_bSuccess);
    REQUIRE(registry.Freeze().m_bSuccess);
    REQUIRE(registry.FindType("GoldenType") != nullptr);

    CHECK(registry.FindType("GoldenType")->GetSchemaFingerprint()
        == SchemaFingerprint(0x9a25410b940df800ull, 0xd587d4bba9c695e5ull));
    CHECK(registry.GetSchemaFingerprint()
        == SchemaFingerprint(0x83ad627a3f38a605ull, 0xed9d5412a7ad46f0ull));
}
