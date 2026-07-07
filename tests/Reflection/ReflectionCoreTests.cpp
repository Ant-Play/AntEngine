#include "FunctionCall.h"
#include "FunctionInfo.h"
#include "PropertyInfo.h"
#include "PropertyPath.h"
#include "PropertyValue.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"

#include "Math/Color.h"
#include "Math/Transform.h"
#include "Math/Vector.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
    struct ReflectionFixture
    {
        std::string m_Label = "Original";
        Ant::Math::Vector3 m_Location = Ant::Math::Vector3::Zero();
        std::uint64_t m_Revision = 0;

        void SetLabel(std::string label)
        {
            m_Label = std::move(label);
            ++m_Revision;
        }

        void SetLocation(const Ant::Math::Vector3& location)
        {
            m_Location = location;
            ++m_Revision;
        }
    };

    std::string ReadWholeFile(const std::filesystem::path& filePath)
    {
        std::ifstream input(filePath);
        REQUIRE(input);
        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }
}

TEST_CASE("TypeRegistry registers reflected properties and rejects duplicate names", "[Reflection]")
{
    Ant::Reflection::TypeRegistry registry;

    Ant::Reflection::TypeInfo fixtureType(
        Ant::Reflection::TypeId::For<ReflectionFixture>(),
        "ReflectionFixture",
        "Tests",
        sizeof(ReflectionFixture));
    fixtureType.AddProperty(Ant::Reflection::PropertyInfo::Create<ReflectionFixture, std::string>(
        "Label",
        Ant::Reflection::PropertyValueType::String,
        Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
        [](const ReflectionFixture& fixture) { return fixture.m_Label; },
        [](ReflectionFixture& fixture, const std::string& label) { fixture.SetLabel(label); },
        Ant::Reflection::PropertyEditorMetadata{
            .m_DisplayName = "Label",
            .m_Category = "General",
        }));
    fixtureType.AddProperty(Ant::Reflection::PropertyInfo::Create<ReflectionFixture, Ant::Math::Vector3>(
        "Location",
        Ant::Reflection::PropertyValueType::Vector3,
        Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
        [](const ReflectionFixture& fixture) { return fixture.m_Location; },
        [](ReflectionFixture& fixture, const Ant::Math::Vector3& location) { fixture.SetLocation(location); },
        Ant::Reflection::PropertyEditorMetadata{
            .m_DisplayName = "Location",
            .m_Category = "Transform",
        }));
    fixtureType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<ReflectionFixture, std::uint64_t>(
        "Revision",
        Ant::Reflection::PropertyValueType::UInt64,
        Ant::Reflection::PropertyFlags::Transient | Ant::Reflection::PropertyFlags::ReadOnly,
        [](const ReflectionFixture& fixture) { return fixture.m_Revision; },
        Ant::Reflection::PropertyEditorMetadata{
            .m_DisplayName = "Revision",
            .m_Category = "Debug",
        }));

    const Ant::Reflection::RegistrationResult firstRegistration = registry.RegisterType(std::move(fixtureType));
    REQUIRE(firstRegistration.m_bSuccess);

    Ant::Reflection::TypeInfo duplicateType(
        Ant::Reflection::TypeId::For<ReflectionFixture>(),
        "ReflectionFixture",
        "Tests",
        sizeof(ReflectionFixture));
    const Ant::Reflection::RegistrationResult duplicateRegistration = registry.RegisterType(std::move(duplicateType));
    CHECK_FALSE(duplicateRegistration.m_bSuccess);
    CHECK(duplicateRegistration.m_Message.find("ReflectionFixture") != std::string::npos);

    const Ant::Reflection::TypeInfo* type = registry.FindType("ReflectionFixture");
    REQUIRE(type != nullptr);
    CHECK(type->GetProperties().size() == 3);
    CHECK(type->FindProperty("Label") == &type->GetProperties()[0]);
    CHECK(type->FindProperty("Location") == &type->GetProperties()[1]);
    CHECK(type->FindProperty("Revision") == &type->GetProperties()[2]);

    ReflectionFixture fixture;
    const Ant::Reflection::PropertyInfo* labelProperty = type->FindProperty("Label");
    REQUIRE(labelProperty != nullptr);
    Ant::Reflection::PropertyAccessResult getLabel = labelProperty->GetValue(&fixture);
    REQUIRE(getLabel.m_bSuccess);
    CHECK(getLabel.m_Value.AsString() == "Original");

    Ant::Reflection::PropertyAccessResult setLabel =
        labelProperty->SetValue(&fixture, Ant::Reflection::PropertyValue::FromString("Edited"));
    REQUIRE(setLabel.m_bSuccess);
    CHECK(fixture.m_Label == "Edited");
    CHECK(fixture.m_Revision == 1);

    const Ant::Reflection::PropertyInfo* revisionProperty = type->FindProperty("Revision");
    REQUIRE(revisionProperty != nullptr);
    Ant::Reflection::PropertyAccessResult setRevision =
        revisionProperty->SetValue(&fixture, Ant::Reflection::PropertyValue::FromUInt64(99));
    CHECK_FALSE(setRevision.m_bSuccess);
    CHECK(setRevision.m_Message.find("read-only") != std::string::npos);
}

TEST_CASE("PropertyValue supports M8 primitive math reference values and rejects mismatches", "[Reflection]")
{
    const Ant::Reflection::PropertyValue boolValue = Ant::Reflection::PropertyValue::FromBool(true);
    CHECK(boolValue.GetType() == Ant::Reflection::PropertyValueType::Bool);
    CHECK(boolValue.AsBool());

    const Ant::Reflection::PropertyValue colorValue =
        Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.25f, 0.5f, 0.75f, 1.0f));
    REQUIRE(colorValue.GetType() == Ant::Reflection::PropertyValueType::LinearColor);
    CHECK(colorValue.AsLinearColor().G() == Catch::Approx(0.5f));

    Ant::Math::Transform transform = Ant::Math::Transform::Identity();
    transform.SetLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    const Ant::Reflection::PropertyValue transformValue = Ant::Reflection::PropertyValue::FromTransform(transform);
    REQUIRE(transformValue.GetType() == Ant::Reflection::PropertyValueType::Transform);
    CHECK(transformValue.AsTransform().GetLocation().Z() == Catch::Approx(3.0));

    const Ant::Reflection::PropertyValue assetReference =
        Ant::Reflection::PropertyValue::FromAssetReference("asset://Materials/Checker.antmat");
    CHECK(assetReference.GetType() == Ant::Reflection::PropertyValueType::AssetReference);
    CHECK(assetReference.AsAssetReference().m_Path == "asset://Materials/Checker.antmat");

    const Ant::Reflection::PropertyValue objectReference =
        Ant::Reflection::PropertyValue::FromSceneObjectReference(7, "StaticMeshComponent");
    CHECK(objectReference.GetType() == Ant::Reflection::PropertyValueType::SceneObjectReference);
    CHECK(objectReference.AsSceneObjectReference().m_Id == 7);

    CHECK_THROWS_AS(boolValue.AsString(), std::bad_variant_access);
}

TEST_CASE("FunctionInfo invokes native reflected callbacks with typed arguments", "[Reflection]")
{
    ReflectionFixture fixture;

    Ant::Reflection::FunctionInfo setLabel(
        "SetLabel",
        Ant::Reflection::FunctionFlags::ScriptCallable,
        { Ant::Reflection::FunctionArgumentInfo{ "Label", Ant::Reflection::PropertyValueType::String } },
        Ant::Reflection::PropertyValueType::None,
        [](void* object, std::span<const Ant::Reflection::PropertyValue> arguments)
        {
            auto& typedFixture = *static_cast<ReflectionFixture*>(object);
            typedFixture.SetLabel(arguments[0].AsString());
            return Ant::Reflection::FunctionCallResult::Success();
        });

    Ant::Reflection::FunctionCallResult result =
        setLabel.Invoke(&fixture, { Ant::Reflection::PropertyValue::FromString("FromFunction") });
    REQUIRE(result.m_bSuccess);
    CHECK(fixture.m_Label == "FromFunction");
    CHECK(fixture.m_Revision == 1);

    Ant::Reflection::FunctionCallResult wrongCount = setLabel.Invoke(&fixture, {});
    CHECK_FALSE(wrongCount.m_bSuccess);
    CHECK(wrongCount.m_Message.find("argument count") != std::string::npos);

    Ant::Reflection::FunctionCallResult wrongType =
        setLabel.Invoke(&fixture, { Ant::Reflection::PropertyValue::FromBool(true) });
    CHECK_FALSE(wrongType.m_bSuccess);
    CHECK(wrongType.m_Message.find("Label") != std::string::npos);
}

TEST_CASE("PropertyPath parses and formats scene document paths", "[Reflection]")
{
    Ant::Reflection::PropertyPathParseResult parsed =
        Ant::Reflection::PropertyPath::Parse("Actors[0].Components[StaticMeshComponent].Material");
    REQUIRE(parsed.m_bSuccess);
    REQUIRE(parsed.m_Path.GetSegments().size() == 3);
    CHECK(parsed.m_Path.GetSegments()[0].m_Name == "Actors");
    CHECK(parsed.m_Path.GetSegments()[0].m_Selector == "0");
    CHECK(parsed.m_Path.GetSegments()[1].m_Name == "Components");
    CHECK(parsed.m_Path.GetSegments()[1].m_Selector == "StaticMeshComponent");
    CHECK(parsed.m_Path.GetSegments()[2].m_Name == "Material");
    CHECK(parsed.m_Path.ToString() == "Actors[0].Components[StaticMeshComponent].Material");

    Ant::Reflection::PropertyPathParseResult malformed =
        Ant::Reflection::PropertyPath::Parse("Actors[0.Components[StaticMeshComponent]");
    CHECK_FALSE(malformed.m_bSuccess);
    CHECK_FALSE(malformed.m_Message.empty());
}

TEST_CASE("Reflection public headers remain runtime-core only", "[Reflection][Source]")
{
    const std::filesystem::path publicDir = ANT_REFLECTION_PUBLIC_DIR;
    const std::vector<std::string> forbiddenTokens = {
        "Actor.h",
        "World.h",
        "MaterialAsset",
        "TextureAsset",
        "RHI",
        "Renderer",
        "DebugUI",
        "Windows",
        "D3D12",
        "ImGui",
    };

    for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(publicDir))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".h")
        {
            continue;
        }

        const std::string source = ReadWholeFile(entry.path());
        for (const std::string& forbiddenToken : forbiddenTokens)
        {
            INFO(entry.path().string() + " must not contain " + forbiddenToken);
            CHECK(source.find(forbiddenToken) == std::string::npos);
        }
    }
}
