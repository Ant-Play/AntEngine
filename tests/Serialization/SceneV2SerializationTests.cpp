#include "SceneDocument.h"
#include "SceneMigrationContext.h"
#include "SceneSerializer.h"
#include "AssetId.h"
#include "ActorComponent.h"
#include "ActorTypeCatalog.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "PreparedSceneObjectReferenceAccess.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "Serialization/Json.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <typeindex>
#include <type_traits>
#include <utility>

namespace
{
    struct ValidationFixture final
    {
        ValidationFixture()
        {
            REQUIRE(Ant::Scene::RegisterSceneReflection(m_Registry).m_bSuccess);
            REQUIRE(m_Registry.Freeze().m_bSuccess);
            REQUIRE(m_Catalog.Freeze(m_Registry).m_bSuccess);
        }

        [[nodiscard]] Ant::Serialization::SceneValidationServices Services() const
        {
            return Ant::Serialization::SceneValidationServices{
                .m_TypeRegistry = &m_Registry,
                .m_ActorTypeCatalog = &m_Catalog,
            };
        }

        Ant::Reflection::TypeRegistry m_Registry;
        Ant::Scene::ActorTypeCatalog m_Catalog;
    };

    [[nodiscard]] std::span<const std::byte> AsBytes(std::string_view text)
    {
        return std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(text.data()),
            text.size());
    }

    template <typename TWorld, typename TRegistry>
    concept HasLegacySaveWorld = requires(
        const TWorld& world,
        const TRegistry& registry)
    {
        Ant::Serialization::SceneSerializer::SaveWorld(world, registry);
    };

    template <typename T>
    concept HasLegacyRuntimeRemap = requires(T& value)
    {
        value.m_Remap;
    };

    class StagingInspector final
        : public Ant::Serialization::ISceneStagingEnrichment
    {
    public:
        explicit StagingInspector(Ant::Scene::SceneObjectId expectedActor)
            : m_ExpectedActor(expectedActor)
        {
        }

        Ant::Result<void, Ant::Serialization::SceneOperationFailure> Enrich(
            Ant::Scene::World& stagingWorld) override
        {
            m_bCalled = true;
            m_ActorCount = stagingWorld.GetActorCount();
            const Ant::Scene::SceneObjectResolveResult resolved =
                stagingWorld.GetSceneObjectRegistry().ResolveActor(m_ExpectedActor);
            m_bResolved = resolved.IsResolved();
            if (resolved.m_Actor != nullptr)
            {
                m_Name = resolved.m_Actor->GetName();
                m_DebugLabel = resolved.m_Actor->GetDebugLabel();
            }
            return Ant::Result<
                void,
                Ant::Serialization::SceneOperationFailure>::Success();
        }

        Ant::Scene::SceneObjectId m_ExpectedActor;
        bool m_bCalled = false;
        bool m_bResolved = false;
        std::size_t m_ActorCount = 0;
        std::string m_Name;
        std::string m_DebugLabel;
    };

    class SerializationReferenceComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        Ant::Scene::SceneObjectId m_OptionalActorTarget;
        Ant::Scene::SceneObjectId m_RequiredActorTarget;
        Ant::Scene::SceneObjectId m_OptionalSceneComponentTarget;
    };

    bool CaptureSerializationReferenceAuthorization(
        const void*,
        const Ant::Reflection::FrozenPropertyIdentity&,
        Ant::Scene::SceneObjectId,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        authorizationIdentity = 1;
        contextStamp = 1;
        return true;
    }

    bool ValidateSerializationReference(
        const void*,
        Ant::Scene::SceneObjectId,
        const Ant::Reflection::FrozenPropertyIdentity&,
        std::uint64_t,
        std::uint64_t) noexcept
    {
        return true;
    }

    void ApplySerializationReferencePatch(
        void*,
        Ant::Scene::SceneObjectId,
        const Ant::Reflection::FrozenPropertyIdentity&,
        std::uint64_t,
        std::uint64_t) noexcept
    {
    }

    [[nodiscard]] Ant::Reflection::PropertyInfo
    MakeSerializationReferenceProperty(
        std::string name,
        Ant::Scene::SceneObjectId SerializationReferenceComponent::*member,
        Ant::Reflection::SceneObjectReferenceMetadata metadata,
        bool bPatchable)
    {
        using namespace Ant::Reflection;
        PropertyInfo property = PropertyInfo::Create<
            SerializationReferenceComponent,
            Ant::Scene::SceneObjectId>(
                std::move(name),
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [member](const SerializationReferenceComponent& component)
                    -> const Ant::Scene::SceneObjectId&
                {
                    return component.*member;
                },
                [member](SerializationReferenceComponent& component,
                         Ant::Scene::SceneObjectId value)
                {
                    component.*member = value;
                },
                PropertyEditorMetadata{},
                {},
                {},
                std::move(metadata));
        return PropertyInfo::WithSceneObjectReferenceAccess<
            SerializationReferenceComponent>(
                std::move(property),
                PreparedSceneObjectReferenceAccessRegistration<
                    SerializationReferenceComponent>{
                    .m_CaptureAuthorization =
                        &CaptureSerializationReferenceAuthorization,
                    .m_ValidateExpected = &ValidateSerializationReference,
                    .m_ApplyNull = bPatchable
                        ? &ApplySerializationReferencePatch
                        : nullptr,
                    .m_RestoreExpected = bPatchable
                        ? &ApplySerializationReferencePatch
                        : nullptr,
                });
    }

    [[nodiscard]] Ant::UniquePtr<Ant::Scene::ActorComponent>
    MakeSerializationReferenceComponent()
    {
        return Ant::MakeUnique<SerializationReferenceComponent>();
    }

    Ant::Reflection::RegistrationResult RegisterSerializationReferenceComponent(
        Ant::Reflection::TypeRegistry& registry)
    {
        using namespace Ant::Reflection;
        TypeInfo type(
            TypeId::For<SerializationReferenceComponent>(),
            "SerializationReferenceComponent",
            "Tests",
            sizeof(SerializationReferenceComponent));
        type.SetBaseType(
            TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        type.SetConstructible(true);
        type.AddProperty(MakeSerializationReferenceProperty(
            "OptionalActorTarget",
            &SerializationReferenceComponent::m_OptionalActorTarget,
            SceneObjectReferenceMetadata::Actor(false, "Actor"),
            true));
        type.AddProperty(MakeSerializationReferenceProperty(
            "RequiredActorTarget",
            &SerializationReferenceComponent::m_RequiredActorTarget,
            SceneObjectReferenceMetadata::Actor(true, "Actor"),
            false));
        type.AddProperty(MakeSerializationReferenceProperty(
            "OptionalSceneComponentTarget",
            &SerializationReferenceComponent::m_OptionalSceneComponentTarget,
            SceneObjectReferenceMetadata::Component(false, "SceneComponent"),
            true));
        return Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(type),
                .m_RuntimeType =
                    std::type_index(typeid(SerializationReferenceComponent)),
                .m_Factory = &MakeSerializationReferenceComponent,
            });
    }

    struct ReferenceValidationFixture final
    {
        ReferenceValidationFixture()
        {
            REQUIRE(Ant::Scene::RegisterSceneReflection(m_Registry).m_bSuccess);
            REQUIRE(RegisterSerializationReferenceComponent(m_Registry)
                        .m_bSuccess);
            REQUIRE(m_Registry.Freeze().m_bSuccess);
            REQUIRE(m_Catalog.Freeze(m_Registry).m_bSuccess);
        }

        [[nodiscard]] Ant::Serialization::SceneValidationServices Services() const
        {
            return Ant::Serialization::SceneValidationServices{
                .m_TypeRegistry = &m_Registry,
                .m_ActorTypeCatalog = &m_Catalog,
            };
        }

        Ant::Reflection::TypeRegistry m_Registry;
        Ant::Scene::ActorTypeCatalog m_Catalog;
    };
}

static_assert(std::is_move_constructible_v<Ant::Serialization::ParsedSceneInput>);
static_assert(std::is_move_assignable_v<Ant::Serialization::ParsedSceneInput>);
static_assert(!std::is_copy_constructible_v<Ant::Serialization::ParsedSceneInput>);
static_assert(!std::is_copy_assignable_v<Ant::Serialization::ParsedSceneInput>);

static_assert(std::is_move_constructible_v<Ant::Serialization::ValidatedSceneDocument>);
static_assert(!std::is_copy_constructible_v<Ant::Serialization::ValidatedSceneDocument>);

static_assert(std::is_move_constructible_v<Ant::Serialization::InstantiatedSceneLoad>);
static_assert(std::is_move_assignable_v<Ant::Serialization::InstantiatedSceneLoad>);
static_assert(!std::is_copy_constructible_v<Ant::Serialization::InstantiatedSceneLoad>);
static_assert(!std::is_copy_assignable_v<Ant::Serialization::InstantiatedSceneLoad>);

static_assert(!HasLegacySaveWorld<
    Ant::Scene::World,
    Ant::Reflection::TypeRegistry>);
static_assert(!HasLegacyRuntimeRemap<Ant::Serialization::SceneParseResult>);
static_assert(!HasLegacyRuntimeRemap<Ant::Serialization::SceneValidationResult>);
static_assert(!HasLegacyRuntimeRemap<Ant::Serialization::SceneSaveResult>);

using SceneParseCallResult = decltype(Ant::Serialization::ParseSceneInput(
    std::declval<std::span<const std::byte>>(),
    std::declval<std::string>()));
static_assert(std::same_as<
    SceneParseCallResult,
    Ant::Serialization::SceneParseResult>);

using SceneMigrateCallResult = decltype(Ant::Serialization::MigrateSceneInputToV2(
    std::declval<Ant::Serialization::ParsedSceneInput&&>(),
    std::declval<const Ant::Serialization::SceneMigrationContext*>(),
    std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneMigrateCallResult,
    Ant::Serialization::SceneMigrationResult>);

using SceneValidateCallResult = decltype(Ant::Serialization::ValidateSceneDocument(
    std::declval<Ant::Serialization::SceneDocument&&>(),
    std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneValidateCallResult,
    Ant::Serialization::SceneValidationResult>);

using SceneInstantiateCallResult = decltype(Ant::Serialization::InstantiateSceneDocument(
    std::declval<Ant::Serialization::ValidatedSceneDocument&&>(),
    std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneInstantiateCallResult,
    Ant::Serialization::SceneInstantiationResult>);

using SceneResolvedValidateCallResult = decltype(
    Ant::Serialization::ValidateResolvedStagingScene(
        std::declval<const Ant::Serialization::InstantiatedSceneLoad&>(),
        std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneResolvedValidateCallResult,
    Ant::Serialization::SceneResolvedValidationResult>);

using ScenePrepareReplacementCallResult = decltype(
    Ant::Serialization::PrepareSceneReplacement(
        std::declval<Ant::Serialization::InstantiatedSceneLoad&&>(),
        std::declval<Ant::Scene::World&>()));
static_assert(std::same_as<
    ScenePrepareReplacementCallResult,
    Ant::Serialization::SceneReplacementPreparationResult>);

using SceneCaptureCallResult = decltype(Ant::Serialization::CaptureSceneDocument(
    std::declval<const Ant::Scene::World&>(),
    std::declval<Ant::Guid>(),
    std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneCaptureCallResult,
    Ant::Serialization::SceneCaptureResult>);

using SceneWriteCallResult = decltype(Ant::Serialization::WriteSceneDocument(
    std::declval<const Ant::Serialization::ValidatedSceneDocument&>()));
static_assert(std::same_as<
    SceneWriteCallResult,
    Ant::Serialization::SceneWriteResult>);

using SceneSaveCallResult = decltype(Ant::Serialization::SaveWorld(
    std::declval<const Ant::Scene::World&>(),
    std::declval<Ant::Guid>(),
    std::declval<Ant::Serialization::SceneValidationServices>()));
static_assert(std::same_as<
    SceneSaveCallResult,
    Ant::Serialization::SceneSaveResult>);

TEST_CASE(
    "Scene V2 public contract is canonical and explicitly typed",
    "[Serialization][SceneV2][Contract]")
{
    using namespace Ant::Serialization;

    SceneDocument document;
    CHECK(document.m_FileVersion == 2);
    CHECK(document.m_SceneId.IsZero());
    CHECK(document.m_Actors.empty());
    CHECK(document.m_ComponentOrder.empty());
    CHECK_FALSE(document.m_bMigratedFromLegacy);
    CHECK_FALSE(document.m_bNormalized);
    CHECK_FALSE(document.m_bRequiresV2Save);

    ScenePropertyRecord property;
    CHECK(property.m_DeclaredType ==
          Ant::Reflection::PropertyValueType::Unsupported);

    SceneMigrationContext migration;
    CHECK(migration.m_SourceVersion == -1);

    SceneValidationServices services;
    CHECK(services.m_TypeRegistry == nullptr);
    CHECK(services.m_ActorTypeCatalog == nullptr);

    const Ant::Json::Value unsignedValue =
        Ant::Json::Value::FromUInt64(UINT64_MAX);
    CHECK(unsignedValue.IsUnsignedInteger());
    CHECK(unsignedValue.GetUnsignedInteger() == UINT64_MAX);

    const Ant::Json::Value floatValue = Ant::Json::Value::FromFloat(-0.0F);
    const Ant::Json::Value doubleValue = Ant::Json::Value::FromDouble(-0.0);
    CHECK(floatValue.GetNumberPrecision() == Ant::Json::NumberPrecision::Float32);
    CHECK(doubleValue.GetNumberPrecision() == Ant::Json::NumberPrecision::Float64);

    const Ant::Json::SourceSpan& sourceSpan = unsignedValue.GetSourceSpan();
    CHECK(sourceSpan.m_Begin.m_Line == 1);
    CHECK(sourceSpan.m_Begin.m_Column == 1);

    SerializationDiagnostic diagnostic;
    CHECK(diagnostic.m_Code == SerializationDiagnosticCode::Unspecified);
    CHECK(diagnostic.m_Phase == SerializationDiagnosticPhase::None);
    CHECK(diagnostic.m_SourceName.empty());
    CHECK(diagnostic.m_FieldPath.empty());
    CHECK(diagnostic.m_CanonicalObjectId.IsZero());
    CHECK_FALSE(diagnostic.m_LegacyNumericObjectId.has_value());
    CHECK(diagnostic.m_PropertyName.empty());
}

TEST_CASE(
    "Scene V2 diagnostics expose stable code phase source and location",
    "[Serialization][SceneV2][Diagnostics]")
{
    using namespace Ant::Serialization;

    SceneParseResult unsupported = ParseSceneInput(
        AsBytes("AntScene 9\n"),
        "Future.antscene");
    REQUIRE_FALSE(unsupported.HasValue());
    CHECK(unsupported.GetError().m_Status ==
          SceneOperationStatus::UnsupportedVersion);
    REQUIRE(unsupported.GetError().m_Diagnostics.GetRecords().size() == 1);
    const SerializationDiagnostic& diagnostic =
        unsupported.GetError().m_Diagnostics.GetRecords().front();
    CHECK(diagnostic.m_Severity == SerializationDiagnosticSeverity::Error);
    CHECK(diagnostic.m_Code ==
          SerializationDiagnosticCode::UnsupportedVersion);
    CHECK(diagnostic.m_Phase == SerializationDiagnosticPhase::Parse);
    CHECK(diagnostic.m_SourceName == "Future.antscene");
    CHECK(diagnostic.m_FilePath == "Future.antscene");
    CHECK(diagnostic.m_FieldPath == "$.FileVersion");
    CHECK(diagnostic.m_Line == 1);
    CHECK(diagnostic.m_Column == 1);
    CHECK_FALSE(diagnostic.m_Message.empty());
}

TEST_CASE(
    "Scene V2 empty document passes the separate DTO phases and writes canonically",
    "[Serialization][SceneV2][Phases]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    constexpr std::string_view Input =
        "{\n"
        "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\",\n"
        "  \"FileVersion\": 2,\n"
        "  \"ComponentOrder\": [],\n"
        "  \"Actors\": []\n"
        "}";

    SceneParseResult parsed = ParseSceneInput(AsBytes(Input), "Empty.antscene");
    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().GetKind() == SceneInputKind::CurrentV2);
    CHECK(parsed.GetValue().GetSourceVersion() == 2);

    SceneMigrationResult migrated = MigrateSceneInputToV2(
        std::move(parsed.GetValue()),
        nullptr,
        fixture.Services());
    REQUIRE(migrated.HasValue());
    CHECK(migrated.GetValue().m_FileVersion == 2);
    CHECK(migrated.GetValue().m_Actors.empty());
    CHECK(migrated.GetValue().m_ComponentOrder.empty());
    CHECK(migrated.GetValue().m_SourceName == "Empty.antscene");
    CHECK_FALSE(migrated.GetValue().m_bMigratedFromLegacy);
    CHECK_FALSE(migrated.GetValue().m_bRequiresV2Save);

    SceneValidationResult validated = ValidateSceneDocument(
        std::move(migrated.GetValue()),
        fixture.Services());
    REQUIRE(validated.HasValue());
    CHECK(validated.GetValue().GetDocument().m_SceneId.ToString() ==
          "ca61da7a-4e7c-58fa-a213-30a03e5a2fa1");

    SceneWriteResult written = WriteSceneDocument(validated.GetValue());
    REQUIRE(written.HasValue());
    CHECK(written.GetValue() ==
          "{\n"
          "  \"Actors\": [],\n"
          "  \"ComponentOrder\": [],\n"
          "  \"FileVersion\": 2,\n"
          "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
          "}\n");
}

TEST_CASE(
    "Scene V2 Actor record retains identity properties sources and canonical bytes",
    "[Serialization][SceneV2][Actor]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    constexpr std::string_view Input =
        "{\n"
        "  \"Actors\": [\n"
        "    {\n"
        "      \"Components\": [],\n"
        "      \"Id\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
        "      \"Label\": \"Authored\\nActor\",\n"
        "      \"Properties\": [\n"
        "        {\"Value\": \"Visible\", \"Type\": \"String\", \"Name\": \"DebugLabel\"}\n"
        "      ],\n"
        "      \"RootComponent\": null,\n"
        "      \"Type\": \"Actor\"\n"
        "    }\n"
        "  ],\n"
        "  \"ComponentOrder\": [],\n"
        "  \"FileVersion\": 2,\n"
        "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
        "}";

    SceneParseResult parsed = ParseSceneInput(AsBytes(Input), "Actor.antscene");
    REQUIRE(parsed.HasValue());
    SceneMigrationResult migrated = MigrateSceneInputToV2(
        std::move(parsed.GetValue()),
        nullptr,
        fixture.Services());
    REQUIRE(migrated.HasValue());
    REQUIRE(migrated.GetValue().m_Actors.size() == 1);

    const SceneActorRecord& actor = migrated.GetValue().m_Actors.front();
    CHECK(actor.m_Id.ToString() ==
          "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    CHECK(actor.m_TypeName == "Actor");
    CHECK(actor.m_Label == "Authored\nActor");
    CHECK(actor.m_RootComponentId.IsZero());
    CHECK(actor.m_Components.empty());
    REQUIRE(actor.m_Properties.size() == 1);
    CHECK(actor.m_Properties.front().m_Name == "DebugLabel");
    CHECK(actor.m_Properties.front().m_DeclaredType ==
          Ant::Reflection::PropertyValueType::String);
    CHECK(actor.m_Properties.front().m_Value.AsString() == "Visible");
    CHECK(actor.m_Source.m_Fields.at("Label").m_Path == "$.Actors[0].Label");
    CHECK(actor.m_Properties.front().m_Source.m_Fields.at("Value").m_Path ==
          "$.Actors[0].Properties[0].Value");

    SceneValidationResult validated = ValidateSceneDocument(
        std::move(migrated.GetValue()),
        fixture.Services());
    REQUIRE(validated.HasValue());
    SceneWriteResult written = WriteSceneDocument(validated.GetValue());
    REQUIRE(written.HasValue());
    CHECK(written.GetValue() ==
          "{\n"
          "  \"Actors\": [\n"
          "    {\n"
          "      \"Components\": [],\n"
          "      \"Id\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
          "      \"Label\": \"Authored\\nActor\",\n"
          "      \"Properties\": [\n"
          "        {\n"
          "          \"Name\": \"DebugLabel\",\n"
          "          \"Type\": \"String\",\n"
          "          \"Value\": \"Visible\"\n"
          "        }\n"
          "      ],\n"
          "      \"RootComponent\": null,\n"
          "      \"Type\": \"Actor\"\n"
          "    }\n"
          "  ],\n"
          "  \"ComponentOrder\": [],\n"
          "  \"FileVersion\": 2,\n"
          "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
          "}\n");
}

TEST_CASE(
    "Scene V2 Component graph validates ownership root order and canonical inherited properties",
    "[Serialization][SceneV2][Component]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    constexpr std::string_view Input =
        "{\n"
        "  \"Actors\": [\n"
        "    {\n"
        "      \"Components\": [\n"
        "        {\n"
        "          \"Id\": \"d2dbb3ff-4adf-50c2-ace9-6244f2599467\",\n"
        "          \"Owner\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
        "          \"Parent\": null,\n"
        "          \"Properties\": [\n"
        "            {\"Name\": \"RelativeTransform\", \"Type\": \"Transform\", \"Value\": {\"Matrix\": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]}},\n"
        "            {\"Name\": \"Active\", \"Type\": \"Bool\", \"Value\": true}\n"
        "          ],\n"
        "          \"SiblingOrder\": 0,\n"
        "          \"Type\": \"SceneComponent\"\n"
        "        }\n"
        "      ],\n"
        "      \"Id\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
        "      \"Label\": \"Rooted\",\n"
        "      \"Properties\": [{\"Name\": \"DebugLabel\", \"Type\": \"String\", \"Value\": \"Shown\"}],\n"
        "      \"RootComponent\": \"d2dbb3ff-4adf-50c2-ace9-6244f2599467\",\n"
        "      \"Type\": \"Actor\"\n"
        "    }\n"
        "  ],\n"
        "  \"ComponentOrder\": [\"d2dbb3ff-4adf-50c2-ace9-6244f2599467\"],\n"
        "  \"FileVersion\": 2,\n"
        "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
        "}";

    SceneDocumentPreparationResult prepared = ParseMigrateValidateSceneDocument(
        AsBytes(Input),
        fixture.Services(),
        nullptr,
        "Component.antscene");
    REQUIRE(prepared.HasValue());
    const SceneDocument& document = prepared.GetValue().GetDocument();
    REQUIRE(document.m_Actors.size() == 1);
    REQUIRE(document.m_Actors.front().m_Components.size() == 1);
    const SceneComponentRecord& component =
        document.m_Actors.front().m_Components.front();
    CHECK(component.m_OwnerId == document.m_Actors.front().m_Id);
    CHECK(component.m_ParentId.IsZero());
    CHECK(component.m_SiblingOrder == 0);
    REQUIRE(component.m_Properties.size() == 2);
    CHECK(component.m_Properties[0].m_Name == "Active");
    CHECK(component.m_Properties[1].m_Name == "RelativeTransform");
    CHECK(document.m_ComponentOrder ==
          std::vector<Ant::Scene::SceneObjectId>{component.m_Id});

    SceneWriteResult written = WriteSceneDocument(prepared.GetValue());
    REQUIRE(written.HasValue());
    CHECK(written.GetValue() ==
          "{\n"
          "  \"Actors\": [\n"
          "    {\n"
          "      \"Components\": [\n"
          "        {\n"
          "          \"Id\": \"d2dbb3ff-4adf-50c2-ace9-6244f2599467\",\n"
          "          \"Owner\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
          "          \"Parent\": null,\n"
          "          \"Properties\": [\n"
          "            {\n"
          "              \"Name\": \"Active\",\n"
          "              \"Type\": \"Bool\",\n"
          "              \"Value\": true\n"
          "            },\n"
          "            {\n"
          "              \"Name\": \"RelativeTransform\",\n"
          "              \"Type\": \"Transform\",\n"
          "              \"Value\": {\n"
          "                \"Matrix\": [\n"
          "                  1.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  1.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  1.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  0.0,\n"
          "                  1.0\n"
          "                ]\n"
          "              }\n"
          "            }\n"
          "          ],\n"
          "          \"SiblingOrder\": 0,\n"
          "          \"Type\": \"SceneComponent\"\n"
          "        }\n"
          "      ],\n"
          "      \"Id\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
          "      \"Label\": \"Rooted\",\n"
          "      \"Properties\": [\n"
          "        {\n"
          "          \"Name\": \"DebugLabel\",\n"
          "          \"Type\": \"String\",\n"
          "          \"Value\": \"Shown\"\n"
          "        }\n"
          "      ],\n"
          "      \"RootComponent\": \"d2dbb3ff-4adf-50c2-ace9-6244f2599467\",\n"
          "      \"Type\": \"Actor\"\n"
          "    }\n"
          "  ],\n"
          "  \"ComponentOrder\": [\n"
          "    \"d2dbb3ff-4adf-50c2-ace9-6244f2599467\"\n"
          "  ],\n"
          "  \"FileVersion\": 2,\n"
          "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
          "}\n");
}

TEST_CASE(
    "Scene V2 references validate requiredness target kind and reflected type before staging",
    "[Serialization][SceneV2][Reference]")
{
    using namespace Ant::Serialization;
    using Ant::Reflection::PropertyValue;
    using Ant::Reflection::PropertyValueType;

    ReferenceValidationFixture fixture;
    const auto sceneId = Ant::Guid::Parse(
        "ca61da7a-4e7c-58fa-a213-30a03e5a2fa1");
    const auto targetActorId = Ant::Scene::SceneObjectId::Parse(
        "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    const auto ownerActorId = Ant::Scene::SceneObjectId::Parse(
        "aaaaaaaa-bbbb-5ccc-8ddd-eeeeeeeeeeee");
    const auto referenceComponentId = Ant::Scene::SceneObjectId::Parse(
        "d2dbb3ff-4adf-50c2-ace9-6244f2599467");
    const auto danglingId = Ant::Scene::SceneObjectId::Parse(
        "11111111-2222-5333-8444-555555555555");
    REQUIRE(sceneId.HasValue());
    REQUIRE(targetActorId.HasValue());
    REQUIRE(ownerActorId.HasValue());
    REQUIRE(referenceComponentId.HasValue());
    REQUIRE(danglingId.HasValue());

    const auto property = [](std::string name, PropertyValue value)
    {
        ScenePropertyRecord record;
        record.m_Name = std::move(name);
        record.m_DeclaredType = value.GetType();
        record.m_Value = value;
        return record;
    };
    const auto makeDocument = [&](Ant::Scene::SceneObjectId optionalActor,
                                  Ant::Scene::SceneObjectId requiredActor,
                                  Ant::Scene::SceneObjectId optionalSceneComponent)
    {
        SceneDocument document;
        document.m_SceneId = sceneId.GetValue();

        SceneActorRecord target;
        target.m_Id = targetActorId.GetValue();
        target.m_TypeName = "Actor";
        target.m_Label = "Target";
        target.m_Properties.push_back(property(
            "DebugLabel",
            PropertyValue::FromString("Target")));

        SceneComponentRecord component;
        component.m_Id = referenceComponentId.GetValue();
        component.m_TypeName = "SerializationReferenceComponent";
        component.m_OwnerId = ownerActorId.GetValue();
        component.m_Properties.push_back(property(
            "Active",
            PropertyValue::FromBool(true)));
        component.m_Properties.push_back(property(
            "OptionalActorTarget",
            PropertyValue::FromSceneObjectReference(optionalActor)));
        component.m_Properties.push_back(property(
            "RequiredActorTarget",
            PropertyValue::FromSceneObjectReference(requiredActor)));
        component.m_Properties.push_back(property(
            "OptionalSceneComponentTarget",
            PropertyValue::FromSceneObjectReference(optionalSceneComponent)));

        SceneActorRecord owner;
        owner.m_Id = ownerActorId.GetValue();
        owner.m_TypeName = "Actor";
        owner.m_Label = "Owner";
        owner.m_Properties.push_back(property(
            "DebugLabel",
            PropertyValue::FromString("Owner")));
        owner.m_Components.push_back(std::move(component));

        document.m_Actors.push_back(std::move(target));
        document.m_Actors.push_back(std::move(owner));
        document.m_ComponentOrder.push_back(referenceComponentId.GetValue());
        return document;
    };

    SECTION("valid non-null and explicit optional null")
    {
        SceneValidationResult valid = ValidateSceneDocument(
            makeDocument(
                targetActorId.GetValue(),
                targetActorId.GetValue(),
                {}),
            fixture.Services());
        REQUIRE(valid.HasValue());
        CHECK_FALSE(valid.GetValue().GetDocument().m_bNormalized);
        CHECK_FALSE(valid.GetValue().GetDocument().m_bRequiresV2Save);

        SceneInstantiationResult instantiated = InstantiateSceneDocument(
            std::move(valid.GetValue()),
            fixture.Services());
        REQUIRE(instantiated.HasValue());
        SceneResolvedValidationResult resolved = ValidateResolvedStagingScene(
            instantiated.GetValue(),
            fixture.Services());
        CHECK(resolved.HasValue());
    }

    SECTION("optional dangling normalizes to explicit null and requires save")
    {
        SceneValidationResult normalized = ValidateSceneDocument(
            makeDocument(
                danglingId.GetValue(),
                targetActorId.GetValue(),
                {}),
            fixture.Services());
        REQUIRE(normalized.HasValue());
        const SceneDocument& document = normalized.GetValue().GetDocument();
        CHECK(document.m_bNormalized);
        CHECK(document.m_bRequiresV2Save);
        const ScenePropertyRecord& optional =
            document.m_Actors[1].m_Components[0].m_Properties[1];
        CHECK(optional.m_Name == "OptionalActorTarget");
        CHECK(optional.m_Value.AsSceneObjectReference().m_Id.IsZero());
        REQUIRE(document.m_Diagnostics.GetRecords().size() == 1);
        const SerializationDiagnostic& warning =
            document.m_Diagnostics.GetRecords().front();
        CHECK(warning.m_Severity ==
              SerializationDiagnosticSeverity::Warning);
        CHECK(warning.m_Code ==
              SerializationDiagnosticCode::ReferenceNotFound);
        CHECK(warning.m_Phase == SerializationDiagnosticPhase::Validate);
        CHECK(warning.m_CanonicalObjectId ==
              referenceComponentId.GetValue());
        CHECK(warning.m_FieldPath ==
              "$.Actors[1].Components[0].Properties[1].Value");
        CHECK(warning.m_TypeName == "SerializationReferenceComponent");
        CHECK(warning.m_PropertyName == "OptionalActorTarget");
    }

    SECTION("required null is rejected")
    {
        SceneValidationResult rejected = ValidateSceneDocument(
            makeDocument({}, {}, {}),
            fixture.Services());
        REQUIRE_FALSE(rejected.HasValue());
        REQUIRE(rejected.GetError().m_Diagnostics.GetRecords().size() == 1);
        const SerializationDiagnostic& diagnostic =
            rejected.GetError().m_Diagnostics.GetRecords().front();
        CHECK(diagnostic.m_Code ==
              SerializationDiagnosticCode::RequiredReferenceNull);
        CHECK(diagnostic.m_Phase == SerializationDiagnosticPhase::Validate);
        CHECK(diagnostic.m_CanonicalObjectId ==
              referenceComponentId.GetValue());
        CHECK(diagnostic.m_FieldPath ==
              "$.Actors[1].Components[0].Properties[2].Value");
    }

    SECTION("optional normalization drops a failed secondary warning")
    {
        SerializationDiagnostics::InjectNextWarningAddFailureForTesting();
        SceneValidationResult normalized = ValidateSceneDocument(
            makeDocument(
                danglingId.GetValue(),
                targetActorId.GetValue(),
                {}),
            fixture.Services());
        SerializationDiagnostics::ClearWarningAddFailureForTesting();
        REQUIRE(normalized.HasValue());
        const SceneDocument& document = normalized.GetValue().GetDocument();
        CHECK(document.m_bNormalized);
        CHECK(document.m_bRequiresV2Save);
        CHECK(document.m_Diagnostics.GetRecords().empty());
        CHECK(document.m_Diagnostics.GetDroppedDiagnosticCount() == 1);
    }

    SECTION("present target of the wrong kind is rejected")
    {
        SceneValidationResult rejected = ValidateSceneDocument(
            makeDocument(
                referenceComponentId.GetValue(),
                targetActorId.GetValue(),
                {}),
            fixture.Services());
        REQUIRE_FALSE(rejected.HasValue());
        REQUIRE(rejected.GetError().m_Diagnostics.GetRecords().size() == 1);
        CHECK(rejected.GetError().m_Diagnostics.GetRecords().front().m_Code ==
              SerializationDiagnosticCode::ReferenceKindMismatch);
    }

    SECTION("present target of an incompatible reflected type is rejected")
    {
        SceneValidationResult rejected = ValidateSceneDocument(
            makeDocument(
                targetActorId.GetValue(),
                targetActorId.GetValue(),
                referenceComponentId.GetValue()),
            fixture.Services());
        REQUIRE_FALSE(rejected.HasValue());
        REQUIRE(rejected.GetError().m_Diagnostics.GetRecords().size() == 1);
        CHECK(rejected.GetError().m_Diagnostics.GetRecords().front().m_Code ==
              SerializationDiagnosticCode::ReferenceTypeMismatch);
    }

    SECTION("required dangling target is rejected")
    {
        SceneValidationResult rejected = ValidateSceneDocument(
            makeDocument(
                {},
                danglingId.GetValue(),
                {}),
            fixture.Services());
        REQUIRE_FALSE(rejected.HasValue());
        REQUIRE(rejected.GetError().m_Diagnostics.GetRecords().size() == 1);
        CHECK(rejected.GetError().m_Diagnostics.GetRecords().front().m_Code ==
              SerializationDiagnosticCode::ReferenceNotFound);
    }
}

TEST_CASE(
    "Scene V2 instantiation remains private until a prepared replacement is produced",
    "[Serialization][SceneV2][Instantiation]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    constexpr std::string_view Input =
        "{\n"
        "  \"Actors\": [{\n"
        "    \"Components\": [],\n"
        "    \"Id\": \"384046f6-75a9-5cc8-a5b1-50f564e1b897\",\n"
        "    \"Label\": \"Factory Name\",\n"
        "    \"Properties\": [{\"Name\": \"DebugLabel\", \"Type\": \"String\", \"Value\": \"Display Name\"}],\n"
        "    \"RootComponent\": null,\n"
        "    \"Type\": \"Actor\"\n"
        "  }],\n"
        "  \"ComponentOrder\": [],\n"
        "  \"FileVersion\": 2,\n"
        "  \"SceneId\": \"ca61da7a-4e7c-58fa-a213-30a03e5a2fa1\"\n"
        "}";

    SceneDocumentPreparationResult document =
        ParseMigrateValidateSceneDocument(
            AsBytes(Input),
            fixture.Services(),
            nullptr,
            "Instantiate.antscene");
    REQUIRE(document.HasValue());

    SceneInstantiationResult instantiated = InstantiateSceneDocument(
        std::move(document.GetValue()),
        fixture.Services());
    REQUIRE(instantiated.HasValue());

    const auto actorId = Ant::Scene::SceneObjectId::Parse(
        "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    REQUIRE(actorId.HasValue());
    StagingInspector inspector(actorId.GetValue());
    const auto enriched = instantiated.GetValue().Enrich(inspector);
    REQUIRE(enriched.HasValue());
    CHECK(inspector.m_bCalled);
    CHECK(inspector.m_ActorCount == 1);
    CHECK(inspector.m_bResolved);
    CHECK(inspector.m_Name == "Factory Name");
    CHECK(inspector.m_DebugLabel == "Display Name");

    SceneResolvedValidationResult resolved = ValidateResolvedStagingScene(
        instantiated.GetValue(),
        fixture.Services());
    REQUIRE(resolved.HasValue());

    Ant::Scene::World destination;
    destination.SetTypeRegistry(fixture.Services().m_TypeRegistry);
    REQUIRE(destination.SetActorTypeCatalog(
        fixture.Services().m_ActorTypeCatalog));
    CHECK(destination.GetActorCount() == 0);

    SceneReplacementPreparationResult replacement = PrepareSceneReplacement(
        std::move(instantiated.GetValue()),
        destination);
    REQUIRE(replacement.HasValue());
    CHECK(replacement.GetValue().IsPrepared());
    CHECK(destination.GetActorCount() == 0);
}

TEST_CASE(
    "Scene V2 capture and save use the stable authoring snapshot and explicit SceneId",
    "[Serialization][SceneV2][Capture]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    Ant::Scene::World world;
    world.SetTypeRegistry(fixture.Services().m_TypeRegistry);
    REQUIRE(world.SetActorTypeCatalog(fixture.Services().m_ActorTypeCatalog));
    const auto actorId = Ant::Scene::SceneObjectId::Parse(
        "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    REQUIRE(actorId.HasValue());
    const Ant::Scene::ActorHandle handle = world.SpawnActorByTypeWithId(
        "Actor",
        "Captured Factory",
        actorId.GetValue());
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    actor->SetDebugLabel("Captured Display");

    const auto sceneId = Ant::Guid::Parse(
        "ca61da7a-4e7c-58fa-a213-30a03e5a2fa1");
    REQUIRE(sceneId.HasValue());
    SceneCaptureResult captured = CaptureSceneDocument(
        world,
        sceneId.GetValue(),
        fixture.Services());
    REQUIRE(captured.HasValue());
    REQUIRE(captured.GetValue().GetDocument().m_Actors.size() == 1);
    CHECK(captured.GetValue().GetDocument().m_Actors.front().m_Label ==
          "Captured Factory");
    CHECK(captured.GetValue().GetDocument().m_Actors.front()
              .m_Properties.front().m_Value.AsString() ==
          "Captured Display");

    SceneWriteResult written = WriteSceneDocument(captured.GetValue());
    REQUIRE(written.HasValue());
    SceneSaveResult saved = SaveWorld(
        world,
        sceneId.GetValue(),
        fixture.Services());
    REQUIRE(saved.HasValue());
    CHECK(saved.m_Status == SceneSaveStatus::Saved);
    CHECK(saved.m_Text == written.GetValue());
    CHECK(saved.m_Text.find("\"Label\": \"Captured Factory\"") !=
          std::string::npos);
    CHECK(saved.m_Text.find("\"Value\": \"Captured Display\"") !=
          std::string::npos);
}

TEST_CASE(
    "Legacy Scene IDs migrate through the frozen SHA256 UUID mapping into a complete v2 draft",
    "[Serialization][SceneV2][Legacy][Migration]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    constexpr std::string_view Input =
        "\n\tAntScene +01  \n"
        "Actor 1 type=Actor label=\"Legacy Label\"\n"
        "  Component 2 type=SceneComponent\n";
    SceneParseResult parsed = ParseSceneInput(AsBytes(Input), "Legacy.antscene");
    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().GetKind() == SceneInputKind::Legacy);
    CHECK(parsed.GetValue().GetSourceVersion() == 1);

    const auto assetGuid = Ant::Guid::Parse(
        "44444444-5555-6666-7777-888888888888");
    REQUIRE(assetGuid.HasValue());
    const auto assetId = Ant::Asset::AssetId::Persistent(assetGuid.GetValue());
    REQUIRE(assetId.HasValue());
    SceneMigrationContext context{
        .m_SceneAssetId = assetId.GetValue(),
        .m_SourceVersion = 1,
    };
    SceneMigrationResult migrated = MigrateSceneInputToV2(
        std::move(parsed.GetValue()),
        &context,
        fixture.Services());
    REQUIRE(migrated.HasValue());
    const SceneDocument& draft = migrated.GetValue();
    CHECK(draft.m_SceneId.ToString() ==
          "ca61da7a-4e7c-58fa-a213-30a03e5a2fa1");
    CHECK(draft.m_bMigratedFromLegacy);
    CHECK(draft.m_bRequiresV2Save);
    REQUIRE(draft.m_Actors.size() == 1);
    CHECK(draft.m_Actors.front().m_Id.ToString() ==
          "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    CHECK(draft.m_Actors.front().m_Label == "Legacy Label");
    REQUIRE(draft.m_Actors.front().m_Properties.size() == 1);
    CHECK(draft.m_Actors.front().m_Properties.front().m_Name == "DebugLabel");
    CHECK(draft.m_Actors.front().m_Properties.front().m_Value.AsString() ==
          "Legacy Label");
    REQUIRE(draft.m_Actors.front().m_Components.size() == 1);
    CHECK(draft.m_Actors.front().m_Components.front().m_Id.ToString() ==
          "d2dbb3ff-4adf-50c2-ace9-6244f2599467");
    CHECK(draft.m_Actors.front().m_RootComponentId ==
          draft.m_Actors.front().m_Components.front().m_Id);
    REQUIRE(draft.m_Actors.front().m_Components.front().m_Properties.size() == 2);
    CHECK(draft.m_Actors.front().m_Components.front().m_Properties[0].m_Name ==
          "Active");
    CHECK(draft.m_Actors.front().m_Components.front().m_Properties[1].m_Name ==
          "RelativeTransform");
    CHECK(draft.m_ComponentOrder ==
          std::vector<Ant::Scene::SceneObjectId>{
              draft.m_Actors.front().m_Components.front().m_Id});

    const auto& warnings = draft.m_Diagnostics.GetRecords();
    REQUIRE(warnings.size() == 6);
    const std::array<std::string_view, 6> expectedPaths{
        "$.Actors[0].Components[0].Owner",
        "$.Actors[0].Components[0].Parent",
        "$.Actors[0].Components[0].SiblingOrder",
        "$.Actors[0].Components[0].Properties.Active",
        "$.Actors[0].Components[0].Properties.RelativeTransform",
        "$.Actors[0].RootComponent",
    };
    for (std::size_t index = 0; index < warnings.size(); ++index)
    {
        CHECK(warnings[index].m_Severity ==
              SerializationDiagnosticSeverity::Warning);
        CHECK(warnings[index].m_Code ==
              SerializationDiagnosticCode::DefaultedField);
        CHECK(warnings[index].m_Phase ==
              SerializationDiagnosticPhase::Migrate);
        CHECK(warnings[index].m_SourceName == "Legacy.antscene");
        CHECK(warnings[index].m_FieldPath == expectedPaths[index]);
    }
    CHECK(warnings.front().m_CanonicalObjectId ==
          draft.m_Actors.front().m_Components.front().m_Id);
    REQUIRE(warnings.front().m_LegacyNumericObjectId.has_value());
    CHECK(*warnings.front().m_LegacyNumericObjectId == 2);
    CHECK(warnings.back().m_CanonicalObjectId == draft.m_Actors.front().m_Id);
    REQUIRE(warnings.back().m_LegacyNumericObjectId.has_value());
    CHECK(*warnings.back().m_LegacyNumericObjectId == 1);

    SceneValidationResult validated = ValidateSceneDocument(
        std::move(migrated.GetValue()),
        fixture.Services());
    REQUIRE(validated.HasValue());
}

TEST_CASE(
    "Scene V2 full runtime round trip preserves interleaved global order hierarchy and canonical bytes",
    "[Serialization][SceneV2][RoundTrip]")
{
    using namespace Ant::Serialization;

    ValidationFixture fixture;
    const auto sceneId = Ant::Guid::Parse(
        "ca61da7a-4e7c-58fa-a213-30a03e5a2fa1");
    const auto actorAId = Ant::Scene::SceneObjectId::Parse(
        "384046f6-75a9-5cc8-a5b1-50f564e1b897");
    const auto actorBId = Ant::Scene::SceneObjectId::Parse(
        "aaaaaaaa-bbbb-5ccc-8ddd-eeeeeeeeeeee");
    const auto rootAId = Ant::Scene::SceneObjectId::Parse(
        "d2dbb3ff-4adf-50c2-ace9-6244f2599467");
    const auto rootBId = Ant::Scene::SceneObjectId::Parse(
        "11111111-2222-5333-8444-555555555555");
    const auto meshId = Ant::Scene::SceneObjectId::Parse(
        "21111111-2222-5333-8444-555555555555");
    const auto cameraId = Ant::Scene::SceneObjectId::Parse(
        "31111111-2222-5333-8444-555555555555");
    const auto lightId = Ant::Scene::SceneObjectId::Parse(
        "41111111-2222-5333-8444-555555555555");
    REQUIRE(sceneId.HasValue());
    REQUIRE(actorAId.HasValue());
    REQUIRE(actorBId.HasValue());
    REQUIRE(rootAId.HasValue());
    REQUIRE(rootBId.HasValue());
    REQUIRE(meshId.HasValue());
    REQUIRE(cameraId.HasValue());
    REQUIRE(lightId.HasValue());

    Ant::Scene::World source;
    source.SetTypeRegistry(fixture.Services().m_TypeRegistry);
    REQUIRE(source.SetActorTypeCatalog(fixture.Services().m_ActorTypeCatalog));
    Ant::Scene::Actor* actorA = source.ResolveActor(
        source.SpawnActorByTypeWithId("Actor", "A Factory", actorAId.GetValue()));
    Ant::Scene::Actor* actorB = source.ResolveActor(
        source.SpawnActorByTypeWithId("Actor", "B Factory", actorBId.GetValue()));
    REQUIRE(actorA != nullptr);
    REQUIRE(actorB != nullptr);
    actorA->SetDebugLabel("A Display");
    actorB->SetDebugLabel("B Display");

    Ant::Scene::ActorComponent* rootABase = actorA->AddComponentWithId(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            *fixture.Services().m_TypeRegistry,
            "SceneComponent"),
        rootAId.GetValue());
    Ant::Scene::ActorComponent* rootBBase = actorB->AddComponentWithId(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            *fixture.Services().m_TypeRegistry,
            "SceneComponent"),
        rootBId.GetValue());
    Ant::Scene::ActorComponent* meshBase = actorA->AddComponentWithId(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            *fixture.Services().m_TypeRegistry,
            "StaticMeshComponent"),
        meshId.GetValue());
    Ant::Scene::ActorComponent* cameraBase = actorB->AddComponentWithId(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            *fixture.Services().m_TypeRegistry,
            "CameraComponent"),
        cameraId.GetValue());
    Ant::Scene::ActorComponent* lightBase = actorA->AddComponentWithId(
        Ant::Scene::CreateDetachedComponentForSceneLoad(
            *fixture.Services().m_TypeRegistry,
            "DirectionalLightComponent"),
        lightId.GetValue());
    auto* rootA = dynamic_cast<Ant::Scene::SceneComponent*>(rootABase);
    auto* rootB = dynamic_cast<Ant::Scene::SceneComponent*>(rootBBase);
    auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(meshBase);
    auto* camera = dynamic_cast<Ant::Scene::CameraComponent*>(cameraBase);
    auto* light = dynamic_cast<Ant::Scene::DirectionalLightComponent*>(lightBase);
    REQUIRE(rootA != nullptr);
    REQUIRE(rootB != nullptr);
    REQUIRE(mesh != nullptr);
    REQUIRE(camera != nullptr);
    REQUIRE(light != nullptr);
    actorA->SetRootComponent(rootA);
    actorB->SetRootComponent(rootB);
    const Ant::Math::Vector3 rootPosition(1.0, 2.0, 3.0);
    const Ant::Math::Vector3 mirroredScale(-2.0, 3.0, 4.0);
    rootA->SetRelativeTransform(Ant::Math::Transform(
        rootPosition, Ant::Math::Quaternion::Identity(), mirroredScale));
    mesh->AttachTo(*rootA);
    light->AttachTo(*rootA);
    camera->AttachTo(*rootB);
    mesh->SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    camera->SetPerspective(70.0, 1.5, 0.25, 500.0);
    light->SetLightEnabled(false);
    light->SetLightColor(Ant::Math::LinearColor(0.25f, 0.5f, 1.0f, 1.0f));
    light->SetIntensity(3.5f);
    const auto meshReference = Ant::Asset::AssetReference::Parse(
        "asset://Meshes/Triangle.antmesh");
    const auto materialReference = Ant::Asset::AssetReference::Parse(
        "asset://Materials/Default.antmat");
    REQUIRE(meshReference.HasValue());
    REQUIRE(materialReference.HasValue());
    mesh->SetStaticMeshReference(meshReference.GetValue());
    mesh->SetMaterialReference(materialReference.GetValue());
    mesh->SetMaterialBaseColor(
        Ant::Math::LinearColor(0.8f, 0.4f, 0.2f, 1.0f));

    SceneCaptureResult firstCapture = CaptureSceneDocument(
        source,
        sceneId.GetValue(),
        fixture.Services());
    REQUIRE(firstCapture.HasValue());
    const SceneDocument& firstDocument = firstCapture.GetValue().GetDocument();
    REQUIRE(firstDocument.m_Actors.size() == 2);
    CHECK(firstDocument.m_Actors[0].m_Components.size() == 3);
    CHECK(firstDocument.m_Actors[1].m_Components.size() == 2);
    CHECK(firstDocument.m_ComponentOrder ==
          std::vector<Ant::Scene::SceneObjectId>{
              rootAId.GetValue(),
              rootBId.GetValue(),
              meshId.GetValue(),
              cameraId.GetValue(),
              lightId.GetValue(),
          });
    CHECK(firstDocument.m_Actors[0].m_Components[1].m_ParentId ==
          rootAId.GetValue());
    CHECK(firstDocument.m_Actors[0].m_Components[1].m_SiblingOrder == 0);
    CHECK(firstDocument.m_Actors[0].m_Components[2].m_SiblingOrder == 1);

    SceneWriteResult firstBytes = WriteSceneDocument(firstCapture.GetValue());
    REQUIRE(firstBytes.HasValue());
    SceneDocumentPreparationResult reopened = ParseMigrateValidateSceneDocument(
        AsBytes(firstBytes.GetValue()),
        fixture.Services(),
        nullptr,
        "RoundTrip.antscene");
    REQUIRE(reopened.HasValue());
    SceneInstantiationResult staging = InstantiateSceneDocument(
        std::move(reopened.GetValue()),
        fixture.Services());
    REQUIRE(staging.HasValue());
    REQUIRE(ValidateResolvedStagingScene(
        staging.GetValue(),
        fixture.Services()).HasValue());

    Ant::Scene::World destination;
    destination.SetTypeRegistry(fixture.Services().m_TypeRegistry);
    REQUIRE(destination.SetActorTypeCatalog(
        fixture.Services().m_ActorTypeCatalog));
    SceneReplacementPreparationResult replacement = PrepareSceneReplacement(
        std::move(staging.GetValue()),
        destination);
    REQUIRE(replacement.HasValue());
    const Ant::Scene::WorldReplacementResult committed =
        destination.CommitPreparedReplacement(std::move(replacement.GetValue()));
    REQUIRE(committed.m_bPublished);
    CHECK(committed.m_Status ==
          Ant::Scene::WorldReplacementCommitStatus::Published);

    SceneCaptureResult secondCapture = CaptureSceneDocument(
        destination,
        sceneId.GetValue(),
        fixture.Services());
    REQUIRE(secondCapture.HasValue());
    SceneWriteResult secondBytes = WriteSceneDocument(secondCapture.GetValue());
    REQUIRE(secondBytes.HasValue());
    CHECK(secondBytes.GetValue() == firstBytes.GetValue());

    const auto loadedActor = destination.GetSceneObjectRegistry().ResolveActor(actorAId.GetValue());
    REQUIRE(loadedActor.m_Actor != nullptr);
    auto* editableActor = destination.ResolveActor(loadedActor.m_Actor->GetHandle());
    REQUIRE(editableActor != nullptr);
    auto* editableRoot = editableActor->GetRootComponent();
    REQUIRE(editableRoot != nullptr);
    auto edited = editableRoot->GetRelativeTransform();
    const auto newRotation = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 37.0);
    edited.SetRotation(newRotation);
    editableRoot->SetRelativeTransform(edited);
    auto editedBytes = SaveWorld(destination, sceneId.GetValue(), fixture.Services());
    REQUIRE(editedBytes.m_Status == SceneSaveStatus::Saved);
    auto editedDocument = ParseMigrateValidateSceneDocument(
        AsBytes(editedBytes.m_Text), fixture.Services(), nullptr, "Edited.antscene");
    REQUIRE(editedDocument.HasValue());
    const auto& components = editedDocument.GetValue().GetDocument().m_Actors.front().m_Components;
    const auto root = std::ranges::find(components, rootAId.GetValue(), &SceneComponentRecord::m_Id);
    REQUIRE(root != components.end());
    const auto property = std::ranges::find(root->m_Properties, "RelativeTransform", &ScenePropertyRecord::m_Name);
    REQUIRE(property != root->m_Properties.end());
    const auto& reloaded = property->m_Value.AsTransform();
    CHECK(reloaded.ToMatrix().RotDeterminant() == Catch::Approx(-24.0));
    CHECK(reloaded.ToMatrix().IsNearlyEqual(Ant::Math::Transform(rootPosition, newRotation, mirroredScale).ToMatrix()));
}
