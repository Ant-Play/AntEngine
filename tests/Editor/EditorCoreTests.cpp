#include "EditorAssetBrowserModel.h"
#include "EditorContext.h"
#include "EditorDiagnosticsModel.h"
#include "EditorInspectorModel.h"
#include "EditorLogBuffer.h"
#include "EditorSceneModel.h"
#include "EditorSelection.h"
#include "AntEditorDemoScene.h"

#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetReference.h"
#include "AssetReflection.h"
#include "AssetRegistry.h"
#include "AssetSerializer.h"
#include "Actor.h"
#include "ActorComponent.h"
#include "ActorTypeCatalog.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "Logging/LogVerbosity.h"
#include "Misc/DiagnosticsReport.h"
#include "SceneComponent.h"
#include "SceneDocument.h"
#include "SceneReflection.h"
#include "SceneSerializer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    class UnregisteredInspectorComponent final : public Ant::Scene::ActorComponent
    {
    };

    Ant::Scene::Actor& RequireActor(Ant::Scene::World& world, Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }

    Ant::Reflection::TypeRegistry BuildEditorInspectorTestRegistry()
    {
        Ant::Reflection::TypeRegistry registry;
        REQUIRE(Ant::Asset::RegisterAssetReflection(registry).m_bSuccess);
        REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
        REQUIRE(registry.Freeze().m_bSuccess);
        return registry;
    }

    std::filesystem::path EditorAssetTempRoot()
    {
        const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        return std::filesystem::temp_directory_path() /
            ("EditorAssetBrowserModelTests-" + std::to_string(suffix));
    }

    class ScopedEditorAssetTempRoot final
    {
    public:
        ScopedEditorAssetTempRoot()
            : m_Path(EditorAssetTempRoot())
        {
            std::error_code cleanupError;
            std::filesystem::remove_all(m_Path, cleanupError);
            REQUIRE_FALSE(cleanupError);

            std::error_code createError;
            std::filesystem::create_directories(m_Path, createError);
            REQUIRE_FALSE(createError);
        }

        ~ScopedEditorAssetTempRoot()
        {
            if (m_bCleaned)
            {
                return;
            }

            std::error_code cleanupError;
            std::filesystem::remove_all(m_Path, cleanupError);
        }

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept
        {
            return m_Path;
        }

        void CleanupAndRequire()
        {
            std::error_code cleanupError;
            std::filesystem::remove_all(m_Path, cleanupError);
            CHECK_FALSE(cleanupError);
            m_bCleaned = true;
        }

    private:
        std::filesystem::path m_Path;
        bool m_bCleaned = false;
    };

    std::filesystem::path CopySampleProjectToEditorTemp()
    {
        const std::filesystem::path tempRoot = EditorAssetTempRoot();
        const std::filesystem::path destination = tempRoot / "SampleProject";
        std::error_code cleanupError;
        std::filesystem::remove_all(tempRoot, cleanupError);
        REQUIRE_FALSE(cleanupError);
        std::error_code createError;
        std::filesystem::create_directories(tempRoot, createError);
        REQUIRE_FALSE(createError);
        std::filesystem::copy(
            std::filesystem::path(ANT_SAMPLE_PROJECT_DIR),
            destination,
            std::filesystem::copy_options::recursive |
                std::filesystem::copy_options::overwrite_existing);
        return destination;
    }

    const Ant::Editor::EditorAssetEntry* FindAssetEntry(
        const std::vector<Ant::Editor::EditorAssetEntry>& entries,
        const std::string& fileName)
    {
        for (const Ant::Editor::EditorAssetEntry& entry : entries)
        {
            if (entry.m_Path.filename().string() == fileName)
            {
                return &entry;
            }
        }

        return nullptr;
    }

    const Ant::Serialization::ScenePropertyRecord* FindSceneProperty(
        const Ant::Serialization::SceneComponentRecord& component,
        const std::string& name)
    {
        for (const Ant::Serialization::ScenePropertyRecord& property : component.m_Properties)
        {
            if (property.m_Name == name)
            {
                return &property;
            }
        }
        return nullptr;
    }

    std::string ReadEditorImGuiSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_EDITOR_IMGUI_PRIVATE_DIR) / fileName;
        std::ifstream input(filePath);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + filePath.string());
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadEditorCorePrivateSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_EDITOR_CORE_PRIVATE_DIR) / fileName;
        std::ifstream input(filePath);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + filePath.string());
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    Ant::Core::DiagnosticsReport MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind kind,
        std::string expression,
        std::uint_least32_t line)
    {
        return Ant::Core::DiagnosticsReport{
            .m_Kind = kind,
            .m_Expression = std::move(expression),
            .m_Message = "diagnostic captured",
            .m_Source = Ant::SourceLocation("EditorDiagnostics.cpp", line, "RunEditorDiagnostics"),
            .m_ThreadIdText = "editor-thread",
        };
    }
}

TEST_CASE("Editor asset tests use the system temporary directory", "[Editor][Asset]")
{
    const std::filesystem::path root = EditorAssetTempRoot();
    std::error_code equivalentError;
    CHECK(std::filesystem::equivalent(root.parent_path(), std::filesystem::temp_directory_path(), equivalentError));
    CHECK_FALSE(equivalentError);
}

TEST_CASE("EditorSelection stores actor handles and clears invalid selection", "[Editor]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actor = world.SpawnActor("EditableActor");

    Ant::Editor::EditorSelection selection;
    CHECK_FALSE(selection.HasSelectedActor());

    selection.SetSelectedActor(actor);
    CHECK(selection.HasSelectedActor());
    CHECK(selection.GetSelectedActor() == actor);
    CHECK_FALSE(selection.ClearInvalidSelection(world));

    REQUIRE(world.DestroyActor(actor));
    world.EndFrame();

    CHECK(selection.ClearInvalidSelection(world));
    CHECK_FALSE(selection.HasSelectedActor());
}

TEST_CASE("EditorSceneModel snapshots actor rows from World traversal", "[Editor]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("CameraActor");
    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("MeshActor");

    Ant::Scene::Actor& cameraActor = RequireActor(world, cameraHandle);
    cameraActor.SetDebugLabel("Main Camera");
    Ant::Scene::CameraComponent& camera = cameraActor.AddComponent<Ant::Scene::CameraComponent>();
    cameraActor.SetRootComponent(&camera);

    Ant::Scene::Actor& meshActor = RequireActor(world, meshHandle);
    meshActor.SetDebugLabel("Hero Mesh");
    Ant::Scene::StaticMeshComponent& mesh = meshActor.AddComponent<Ant::Scene::StaticMeshComponent>();
    meshActor.SetRootComponent(&mesh);

    Ant::Editor::EditorSceneModel model;
    model.Refresh(world);

    const std::vector<Ant::Editor::EditorSceneRow>& rows = model.GetRows();
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].m_Handle == cameraHandle);
    CHECK(rows[0].m_DisplayLabel == "Main Camera");
    CHECK(rows[0].m_ComponentCount == 1);
    CHECK(rows[0].m_bValid);
    CHECK(rows[0].m_bActive);
    CHECK(rows[1].m_Handle == meshHandle);
    CHECK(rows[1].m_DisplayLabel == "Hero Mesh");
    CHECK(rows[1].m_ComponentCount == 1);
}

TEST_CASE("EditorInspectorModel exposes selected actor data and edits through scene setters", "[Editor]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("InspectableActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::StaticMeshComponent& mesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&mesh);

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorHandle);

    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Editor::EditorInspectorSnapshot snapshot = inspector.BuildSnapshot(world, selection);
    REQUIRE(snapshot.m_bHasActor);
    CHECK(snapshot.m_ActorHandle == actorHandle);
    CHECK(snapshot.m_DisplayLabel == "InspectableActor");
    REQUIRE(snapshot.m_Components.size() == 1);
    CHECK(snapshot.m_Components[0].m_TypeName == "StaticMeshComponent");

    REQUIRE(inspector.SetSelectedActorLabel(world, selection, "RenamedActor"));
    CHECK(actor.GetDebugLabel() == "RenamedActor");

    Ant::Math::Transform editedTransform = Ant::Math::Transform::Identity();
    editedTransform.SetLocation(Ant::Math::Vector3(3.0, 4.0, 5.0));
    REQUIRE(inspector.SetSelectedActorTransform(world, selection, editedTransform));
    CHECK(actor.GetActorLocation().X() == Catch::Approx(3.0));
    CHECK(actor.GetActorLocation().Y() == Catch::Approx(4.0));
    CHECK(actor.GetActorLocation().Z() == Catch::Approx(5.0));
}

TEST_CASE("EditorInspectorModel exposes reflected property rows and edits through metadata", "[Editor][Reflection]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("InspectableActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::StaticMeshComponent& mesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&mesh);

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorHandle);

    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Editor::EditorInspectorSnapshot snapshot = inspector.BuildSnapshot(world, selection);
    REQUIRE(snapshot.m_bHasActor);

    const Ant::Editor::EditorInspectorPropertyRow* labelRow =
        snapshot.FindPropertyRow("Actor.DebugLabel");
    REQUIRE(labelRow != nullptr);
    CHECK(labelRow->m_DisplayName == "Debug Label");
    CHECK(labelRow->m_Value.AsString() == "InspectableActor");
    CHECK(labelRow->m_bEditable);

    const Ant::Editor::EditorInspectorPropertyRow* baseColorRow =
        snapshot.FindPropertyRow("Components[StaticMeshComponent].MaterialBaseColor");
    REQUIRE(baseColorRow != nullptr);
    CHECK(baseColorRow->m_Value.GetType() == Ant::Reflection::PropertyValueType::LinearColor);

    const std::uint64_t revisionBefore = mesh.GetMaterialRevision();
    REQUIRE(inspector.SetSelectedProperty(
        world,
        selection,
        baseColorRow->m_PropertyPath,
        Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.3f, 0.4f, 0.5f, 1.0f))));
    CHECK(mesh.GetMaterialRevision() == revisionBefore + 1);
    CHECK(mesh.GetMaterialBaseColor().G() == Catch::Approx(0.4f));

    REQUIRE(inspector.UndoLastPropertyEdit(world, selection));
    CHECK(mesh.GetMaterialRevision() == revisionBefore + 2);
    CHECK(mesh.GetMaterialBaseColor().G() == Catch::Approx(0.85f));

    REQUIRE(inspector.RedoLastPropertyEdit(world, selection));
    CHECK(mesh.GetMaterialBaseColor().B() == Catch::Approx(0.5f));
}

TEST_CASE("EditorInspectorModel exposes validation metadata and rejects read-only reflected edits", "[Editor][Reflection]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("LightActor");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::DirectionalLightComponent& light = actor.AddComponent<Ant::Scene::DirectionalLightComponent>();
    actor.SetRootComponent(&light);

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorHandle);

    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Editor::EditorInspectorSnapshot snapshot = inspector.BuildSnapshot(world, selection);

    const Ant::Editor::EditorInspectorPropertyRow* intensityRow =
        snapshot.FindPropertyRow("Components[DirectionalLightComponent].Intensity");
    REQUIRE(intensityRow != nullptr);
    CHECK(intensityRow->m_Category == "Light");
    REQUIRE(intensityRow->m_MinValue.has_value());
    CHECK(*intensityRow->m_MinValue == Catch::Approx(0.0));
    CHECK_FALSE(intensityRow->m_MaxValue.has_value());
    CHECK(intensityRow->m_bEditable);
    CHECK_FALSE(intensityRow->m_bReadOnly);
    CHECK_FALSE(intensityRow->m_bAdvanced);
    CHECK(intensityRow->m_ValueTypeName == "Float");

    const Ant::Editor::EditorInspectorPropertyRow* directionRow =
        snapshot.FindPropertyRow("Components[DirectionalLightComponent].Direction");
    REQUIRE(directionRow != nullptr);
    CHECK(directionRow->m_Category == "Light");
    CHECK(directionRow->m_bReadOnly);
    CHECK(directionRow->m_bAdvanced);
    CHECK_FALSE(directionRow->m_bEditable);
    CHECK(directionRow->m_ValueTypeName == "Vector3");

    CHECK_FALSE(inspector.SetSelectedProperty(
        world,
        selection,
        directionRow->m_PropertyPath,
        Ant::Reflection::PropertyValue::FromVector3(Ant::Math::Vector3(0.0, 1.0, 0.0))));
}

TEST_CASE("EditorInspectorModel disambiguates same-type component property paths", "[Editor][Reflection]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("TwoMeshes");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::StaticMeshComponent& firstMesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& secondMesh = actor.AddComponent<Ant::Scene::StaticMeshComponent>();
    actor.SetRootComponent(&firstMesh);

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorHandle);

    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Editor::EditorInspectorSnapshot snapshot = inspector.BuildSnapshot(world, selection);

    const std::string secondPath =
        "Components[StaticMeshComponent#"
        + std::to_string(secondMesh.GetHandle().m_Index)
        + "].MaterialBaseColor";
    const Ant::Editor::EditorInspectorPropertyRow* secondColorRow = snapshot.FindPropertyRow(secondPath);
    REQUIRE(secondColorRow != nullptr);

    REQUIRE(inspector.SetSelectedProperty(
        world,
        selection,
        secondColorRow->m_PropertyPath,
        Ant::Reflection::PropertyValue::FromLinearColor(Ant::Math::LinearColor(0.1f, 0.2f, 0.9f, 1.0f))));
    CHECK(secondMesh.GetMaterialBaseColor().B() == Catch::Approx(0.9f));
    CHECK(firstMesh.GetMaterialBaseColor().B() == Catch::Approx(0.25f));
}

TEST_CASE(
    "EditorInspectorModel exposes a placeholder diagnostic for an unregistered dynamic component",
    "[Editor][Inspector][FinalAudit]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("UnregisteredComponentOwner");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::ActorComponent& component =
        actor.AddComponent<UnregisteredInspectorComponent>();

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorHandle);
    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    const Ant::Editor::EditorInspectorSnapshot snapshot =
        inspector.BuildSnapshot(world, selection);

    REQUIRE(snapshot.m_Components.size() == 1);
    const Ant::Editor::EditorInspectorComponentRow& row = snapshot.m_Components.front();
    CHECK(row.m_Handle == component.GetHandle());
    CHECK(row.m_DisplayName == "<Unregistered Component>");
    CHECK(row.m_TypeName.empty());
    CHECK(row.m_Diagnostics == "unregistered dynamic component type");

    const std::string inspectorPanelSource = ReadEditorImGuiSource("InspectorPanel.cpp");
    CHECK(inspectorPanelSource.find("component.m_DisplayName.c_str()") !=
        std::string::npos);
    CHECK(inspectorPanelSource.find("component.m_Diagnostics.empty()") !=
        std::string::npos);
    CHECK(inspectorPanelSource.find("component.m_Diagnostics.c_str()") !=
        std::string::npos);
}

TEST_CASE("EditorInspectorModel undo stays bound to the originally edited actor", "[Editor][Inspector][UndoIdentity]")
{
    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorAHandle = world.SpawnActor("ActorA");
    const Ant::Scene::ActorHandle actorBHandle = world.SpawnActor("ActorB");
    Ant::Scene::Actor& actorA = RequireActor(world, actorAHandle);
    Ant::Scene::Actor& actorB = RequireActor(world, actorBHandle);

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorAHandle);
    REQUIRE(inspector.SetSelectedProperty(
        world,
        selection,
        "Actor.DebugLabel",
        Ant::Reflection::PropertyValue::FromString("ActorAEdited")));
    CHECK(actorA.GetDebugLabel() == "ActorAEdited");
    CHECK(inspector.CanUndoLastPropertyEdit());

    selection.SetSelectedActor(actorBHandle);
    REQUIRE(inspector.UndoLastPropertyEdit(world, selection));
    CHECK(actorA.GetDebugLabel() == "ActorA");
    CHECK(actorB.GetDebugLabel() == "ActorB");
    CHECK(inspector.CanRedoLastPropertyEdit());

    REQUIRE(inspector.RedoLastPropertyEdit(world, selection));
    CHECK(actorA.GetDebugLabel() == "ActorAEdited");
    CHECK(actorB.GetDebugLabel() == "ActorB");
}

TEST_CASE("EditorInspectorModel retains stale undo commands after actor slot reuse", "[Editor][Inspector][UndoIdentity]")
{
    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle originalHandle = world.SpawnActor("OriginalActor");

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(originalHandle);
    REQUIRE(inspector.SetSelectedProperty(
        world,
        selection,
        "Actor.DebugLabel",
        Ant::Reflection::PropertyValue::FromString("EditedOriginal")));
    REQUIRE(world.DestroyActor(originalHandle));
    world.EndFrame();

    const Ant::Scene::ActorHandle replacementHandle = world.SpawnActor("ReplacementActor");
    REQUIRE(replacementHandle.m_Index == originalHandle.m_Index);
    REQUIRE(replacementHandle.m_Generation != originalHandle.m_Generation);
    Ant::Scene::Actor& replacement = RequireActor(world, replacementHandle);
    selection.SetSelectedActor(replacementHandle);

    CHECK(inspector.CanUndoLastPropertyEdit());
    CHECK_FALSE(inspector.UndoLastPropertyEdit(world, selection));
    CHECK(replacement.GetDebugLabel() == "ReplacementActor");
    CHECK(inspector.CanUndoLastPropertyEdit());
    CHECK_FALSE(inspector.CanRedoLastPropertyEdit());
}

TEST_CASE("EditorInspectorModel undo identifies one of two same-type components", "[Editor][Inspector][UndoIdentity]")
{
    Ant::Reflection::TypeRegistry registry = BuildEditorInspectorTestRegistry();
    Ant::Editor::EditorInspectorModel inspector(registry);
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorAHandle = world.SpawnActor("ActorA");
    const Ant::Scene::ActorHandle actorBHandle = world.SpawnActor("ActorB");
    Ant::Scene::Actor& actorA = RequireActor(world, actorAHandle);
    Ant::Scene::Actor& actorB = RequireActor(world, actorBHandle);
    Ant::Scene::StaticMeshComponent& actorAFirst = actorA.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& actorASecond = actorA.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& actorBFirst = actorB.AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& actorBSecond = actorB.AddComponent<Ant::Scene::StaticMeshComponent>();
    actorA.SetRootComponent(&actorAFirst);
    actorB.SetRootComponent(&actorBFirst);
    actorBSecond.SetMaterialBaseColor(Ant::Math::LinearColor(0.7f, 0.6f, 0.5f, 1.0f));

    Ant::Editor::EditorSelection selection;
    selection.SetSelectedActor(actorAHandle);
    const std::string actorASecondPath =
        "Components[StaticMeshComponent#"
        + std::to_string(actorASecond.GetHandle().m_Index)
        + "].MaterialBaseColor";
    REQUIRE(inspector.SetSelectedProperty(
        world,
        selection,
        actorASecondPath,
        Ant::Reflection::PropertyValue::FromLinearColor(
            Ant::Math::LinearColor(0.1f, 0.2f, 0.9f, 1.0f))));

    selection.SetSelectedActor(actorBHandle);
    REQUIRE(inspector.UndoLastPropertyEdit(world, selection));
    CHECK(actorAFirst.GetMaterialBaseColor().B() == Catch::Approx(0.25f));
    CHECK(actorASecond.GetMaterialBaseColor().B() == Catch::Approx(0.25f));
    CHECK(actorBFirst.GetMaterialBaseColor().B() == Catch::Approx(0.25f));
    CHECK(actorBSecond.GetMaterialBaseColor().B() == Catch::Approx(0.5f));

    REQUIRE(inspector.RedoLastPropertyEdit(world, selection));
    CHECK(actorASecond.GetMaterialBaseColor().B() == Catch::Approx(0.9f));
    CHECK(actorBSecond.GetMaterialBaseColor().B() == Catch::Approx(0.5f));
}

TEST_CASE("EditorInspectorModel source no longer owns component dynamic cast chains", "[Editor][Reflection][Source]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_EDITOR_CORE_PRIVATE_DIR) / "EditorInspectorModel.cpp";
    std::ifstream input(sourcePath);
    REQUIRE(input);
    const std::string source{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>() };

    CHECK(source.find("dynamic_cast") == std::string::npos);
    CHECK(source.find("ComponentTypeName") == std::string::npos);
    CHECK(source.find("BuildInspectorRegistry") == std::string::npos);
}

TEST_CASE("EditorContext composes exact frozen authoring services before borrowers", "[Editor][Reflection][Registry][Lifetime][Task3F][Composition]")
{
    Ant::Editor::EditorContext context;
    STATIC_REQUIRE((std::is_same_v<
        decltype(context.GetTypeRegistry()),
        const Ant::Reflection::TypeRegistry&>));
    STATIC_REQUIRE((std::is_same_v<
        decltype(context.GetActorTypeCatalog()),
        const Ant::Scene::ActorTypeCatalog&>));
    const Ant::Reflection::TypeRegistry& registry = context.GetTypeRegistry();
    const Ant::Scene::ActorTypeCatalog& catalog = context.GetActorTypeCatalog();

    CHECK(registry.IsFrozen());
    CHECK(catalog.IsFrozenAgainst(registry));
    CHECK(registry.FindType("AssetReference") != nullptr);
    CHECK(registry.FindType("Actor") != nullptr);
    CHECK(registry.FindType("ScriptComponent") != nullptr);
    CHECK(context.GetWorld().GetTypeRegistry() == &registry);
    CHECK(context.GetWorld().GetActorTypeCatalog() == &catalog);

    Ant::Editor::EditorInspectorModel inspector(registry);
    CHECK(&inspector.GetTypeRegistry() == &registry);

    const std::string header = ReadEditorCorePrivateSource("../Public/EditorContext.h");
    const std::size_t registryField =
        header.find("Ant::Reflection::TypeRegistry m_TypeRegistry;");
    const std::size_t catalogField =
        header.find("Ant::Scene::ActorTypeCatalog m_ActorTypeCatalog;");
    const std::size_t worldField = header.find("Ant::Scene::World m_World;");
    const std::size_t importerField =
        header.find("Ant::Asset::AssetImporter m_AssetImporter;");
    const std::size_t assetRegistryField =
        header.find("Ant::Asset::AssetRegistry m_AssetRegistry;");
    const std::size_t assetManagerField =
        header.find("Ant::UniquePtr<Ant::Asset::AssetManager> m_AssetManager;");
    REQUIRE(registryField != std::string::npos);
    REQUIRE(catalogField != std::string::npos);
    REQUIRE(worldField != std::string::npos);
    REQUIRE(importerField != std::string::npos);
    REQUIRE(assetRegistryField != std::string::npos);
    REQUIRE(assetManagerField != std::string::npos);
    CHECK(registryField < catalogField);
    CHECK(catalogField < worldField);
    CHECK(worldField < importerField);
    CHECK(importerField < assetRegistryField);
    CHECK(assetRegistryField < assetManagerField);


    Ant::Editor::EditorContext twinContext;
    CHECK(&twinContext.GetTypeRegistry() != &registry);
    CHECK(&twinContext.GetActorTypeCatalog() != &catalog);
    CHECK(twinContext.GetActorTypeCatalog().IsFrozenAgainst(
        twinContext.GetTypeRegistry()));

    Ant::Scene::World exactPairProbe;
    exactPairProbe.SetTypeRegistry(&registry);
    CHECK_FALSE(exactPairProbe.SetActorTypeCatalog(
        &twinContext.GetActorTypeCatalog()));
    CHECK(exactPairProbe.SetActorTypeCatalog(&catalog));
    CHECK(exactPairProbe.GetActorTypeCatalog() == &catalog);

    Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(std::filesystem::path(ANT_SAMPLE_PROJECT_DIR)
            / "Sample.antproject");
    REQUIRE(openResult.IsValid());
    const Ant::Editor::EditorAssetEntry* sceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);
    const Ant::Editor::EditorAssetLoadResult sceneLoad =
        context.GetAssetBrowserModel().LoadAsset(*sceneEntry);
    REQUIRE(sceneLoad.m_bSuccess);
    const auto cached = context.GetAssetManager().ResolveSceneDocument(sceneLoad.m_Handle);
    REQUIRE(cached != nullptr);
    auto checked = Ant::Serialization::ValidateSceneDocument(
        Ant::Serialization::SceneDocument(*cached), { &registry, &catalog });
    REQUIRE(checked.HasValue());
    auto wrongServices = Ant::Serialization::InstantiateSceneDocument(
        std::move(checked.GetValue()), { &twinContext.GetTypeRegistry(), &twinContext.GetActorTypeCatalog() });
    CHECK_FALSE(wrongServices.HasValue());
    REQUIRE(context.GetDocument().OpenStartup());
    REQUIRE_FALSE(cached->m_Actors.empty());
    CHECK(context.GetWorld().GetSceneObjectRegistry().ResolveActor(cached->m_Actors.front().m_Id).IsResolved());
    CHECK(context.GetAssetManager().Release(sceneLoad.m_Handle));
    CHECK(context.GetWorld().GetTypeRegistry() == &registry);
    CHECK(context.GetWorld().GetActorTypeCatalog() == &catalog);
}

TEST_CASE("EditorAssetBrowserModel is backed by the project asset registry", "[Editor][Asset][M9]")
{
    Ant::Editor::EditorContext context;
    Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject");
    REQUIRE(openResult.IsValid());

    Ant::Editor::EditorAssetBrowserModel& model = context.GetAssetBrowserModel();
    const std::vector<Ant::Editor::EditorAssetEntry>& entries = model.GetEntries();
    REQUIRE(entries.size() == 4);

    const Ant::Editor::EditorAssetEntry* triangleEntry = FindAssetEntry(entries, "Triangle.antmesh");
    const Ant::Editor::EditorAssetEntry* materialEntry = FindAssetEntry(entries, "Checker.antmat");
    const Ant::Editor::EditorAssetEntry* sceneEntry = FindAssetEntry(entries, "Startup.antscene");
    const Ant::Editor::EditorAssetEntry* textureEntry = FindAssetEntry(entries, "Checker.anttex");
    REQUIRE(triangleEntry != nullptr);
    REQUIRE(materialEntry != nullptr);
    REQUIRE(sceneEntry != nullptr);
    REQUIRE(textureEntry != nullptr);
    CHECK(triangleEntry->m_DisplayName == "Triangle");
    CHECK(triangleEntry->m_Kind == Ant::Editor::EditorAssetKind::StaticMesh);
    CHECK(triangleEntry->m_AssetPathText == "asset://Game/Meshes/Triangle.antmesh");
    CHECK(triangleEntry->m_IdText == "11111111-2222-3333-4444-555555555555");
    CHECK(triangleEntry->m_bHasPersistentMetadata);

    Ant::Editor::EditorAssetLoadResult triangleResult = model.LoadMesh(*triangleEntry);
    REQUIRE(triangleResult.m_bSuccess);
    CHECK(triangleResult.m_Type == Ant::Asset::AssetType::StaticMesh);
    Ant::SharedPtr<Ant::Asset::StaticMeshAsset> triangleMesh =
        context.GetAssetManager().ResolveStaticMesh(triangleResult.m_Handle);
    REQUIRE(triangleMesh != nullptr);
    CHECK(triangleMesh->GetVertexCount() == 3);
    CHECK(context.GetAssetManager().IsLoaded(triangleResult.m_Handle));

    model.Refresh();
    const Ant::Editor::EditorAssetEntry* loadedTriangle = FindAssetEntry(model.GetEntries(), "Triangle.antmesh");
    REQUIRE(loadedTriangle != nullptr);
    CHECK(loadedTriangle->m_bLoaded);

    Ant::Editor::EditorMaterialAssetLoadResult materialResult = model.LoadMaterial(*materialEntry);
    CHECK(materialResult.m_bSuccess);
    CHECK(materialResult.m_Document.m_AlbedoTexture.GetAssetPath().ToString() ==
        "asset://Game/Textures/Checker.anttex");

    model.Refresh();
    const Ant::Editor::EditorAssetEntry* loadedTexture = FindAssetEntry(model.GetEntries(), "Checker.anttex");
    REQUIRE(loadedTexture != nullptr);
    CHECK(loadedTexture->m_bLoaded);

    Ant::Editor::EditorAssetLoadResult sceneResult = model.LoadAsset(*sceneEntry);
    REQUIRE(sceneResult.m_bSuccess);
    const auto sceneDocument =
        context.GetAssetManager().ResolveSceneDocument(sceneResult.m_Handle);
    REQUIRE(sceneDocument != nullptr);
    REQUIRE(sceneDocument->m_Actors.size() == 1);
    CHECK(sceneDocument->m_Actors[0].m_Label == "Triangle");
    REQUIRE(sceneDocument->m_Actors[0].m_Components.size() == 1);
    CHECK(sceneDocument->m_Actors[0].m_Components[0].m_TypeName == "StaticMeshComponent");
}

TEST_CASE("EditorContext loads scene assets into the editor world", "[Editor][Asset][Scene][M9]")
{
    Ant::Editor::EditorContext context;
    Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject");
    REQUIRE(openResult.IsValid());

    const Ant::Editor::EditorAssetEntry* sceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);

    const Ant::Scene::ActorHandle transientActor =
        context.GetWorld().SpawnActor("TransientEditorActor");
    REQUIRE(context.GetWorld().ResolveActor(transientActor) != nullptr);
    context.GetSelection().SetSelectedActor(transientActor);

    const Ant::Editor::EditorAssetLoadResult sceneResult =
        context.LoadSceneAsset(*sceneEntry);

    REQUIRE(sceneResult.m_bSuccess);
    CHECK(sceneResult.m_Type == Ant::Asset::AssetType::Scene);
    CHECK(context.GetWorld().GetActorCount() == 1);
    REQUIRE(context.GetSelection().HasSelectedActor());

    Ant::Scene::Actor* loadedActor =
        context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(loadedActor != nullptr);
    CHECK(loadedActor->GetDebugLabel() == "Triangle");

    Ant::Scene::StaticMeshComponent* mesh =
        loadedActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(mesh != nullptr);
    CHECK(mesh->GetStaticMeshReference().GetAssetPath().ToString() ==
        "asset://Game/Meshes/Triangle.antmesh");
    CHECK(mesh->GetMaterialReference().GetAssetPath().ToString() ==
        "asset://Game/Materials/Checker.antmat");
    CHECK(mesh->GetLoadedStaticMeshHandle().IsValid());
    CHECK(mesh->GetLoadedMaterialHandle().IsValid());
    REQUIRE(context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle()) != nullptr);
    REQUIRE(context.GetAssetManager().ResolveMaterial(mesh->GetLoadedMaterialHandle()) != nullptr);

    const Ant::Asset::AssetHandle firstMeshHandle = mesh->GetLoadedStaticMeshHandle();
    const Ant::Asset::AssetHandle firstMaterialHandle = mesh->GetLoadedMaterialHandle();
    const std::size_t firstLoadedCount = context.GetAssetManager().GetLoadedCount();
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(sceneResult.m_Handle) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(firstMeshHandle) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(firstMaterialHandle) == 1);

    const Ant::Editor::EditorAssetEntry* reopenedSceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(reopenedSceneEntry != nullptr);
    const Ant::Editor::EditorAssetLoadResult reopened =
        context.LoadSceneAsset(*reopenedSceneEntry);
    REQUIRE(reopened.m_bSuccess);

    REQUIRE(context.GetSelection().HasSelectedActor());
    Ant::Scene::Actor* reopenedActor =
        context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(reopenedActor != nullptr);
    Ant::Scene::StaticMeshComponent* reopenedMesh =
        reopenedActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(reopenedMesh != nullptr);
    CHECK(context.GetAssetManager().GetLoadedCount() == firstLoadedCount);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(reopened.m_Handle) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(
        reopenedMesh->GetLoadedStaticMeshHandle()) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(
        reopenedMesh->GetLoadedMaterialHandle()) == 1);

    const Ant::Scene::ActorHandle reopenedActorHandle =
        context.GetSelection().GetSelectedActor();
    REQUIRE(context.GetWorld().DestroyActor(reopenedActorHandle));
    context.GetWorld().ProcessPendingDestroy();
    REQUIRE(context.GetWorld().GetActorCount() == 0);

    const Ant::Editor::EditorAssetEntry* thirdSceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(thirdSceneEntry != nullptr);
    CHECK_FALSE(context.LoadSceneAsset(*thirdSceneEntry).m_bSuccess);
    const Ant::Editor::EditorAssetLoadResult thirdLoad =
        context.LoadSceneAsset(*thirdSceneEntry, true);
    REQUIRE(thirdLoad.m_bSuccess);
    REQUIRE(context.GetSelection().HasSelectedActor());
    Ant::Scene::Actor* thirdActor =
        context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(thirdActor != nullptr);
    Ant::Scene::StaticMeshComponent* thirdMesh =
        thirdActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(thirdMesh != nullptr);
    CHECK(context.GetAssetManager().GetLoadedCount() == firstLoadedCount);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(thirdLoad.m_Handle) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(
        thirdMesh->GetLoadedStaticMeshHandle()) == 1);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(
        thirdMesh->GetLoadedMaterialHandle()) == 1);
}

TEST_CASE("AntEditor demo scene reports asset-load failures before mutating the world", "[Editor][Asset][Startup][M9]")
{
    Ant::Asset::AssetRegistry registry;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    Ant::Scene::World world;
    std::vector<Ant::Asset::AssetHandle> acquisitions;

    const Ant::Status status =
        Ant::Editor::BuildAntEditorDemoScene(world, manager, acquisitions);

    CHECK_FALSE(status);
    CHECK(status.GetError().find("editor demo mesh") != std::string::npos);
    CHECK(world.GetActorCount() == 0);
    CHECK(manager.GetLoadedCount() == 0);
    CHECK(acquisitions.empty());
}

TEST_CASE("AntEditor demo scene balances one mesh acquisition per component", "[Editor][Asset][Startup][M9]")
{
    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject").IsValid());

    std::vector<Ant::Asset::AssetHandle> acquisitions;
    const Ant::Status status = Ant::Editor::BuildAntEditorDemoScene(
        context.GetWorld(),
        context.GetAssetManager(),
        acquisitions);

    REQUIRE(status);
    REQUIRE(acquisitions.size() == 3);
    context.AdoptWorldAssetAcquisitions(std::move(acquisitions));
    CHECK(context.GetWorld().GetActorCount() == 4);
    const Ant::Asset::AssetPath meshPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();
    const Ant::Asset::AssetPath materialPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue();
    const Ant::Asset::AssetHandle meshHandle =
        context.GetAssetManager().FindLoadedHandle(meshPath);
    const Ant::Asset::AssetHandle materialHandle =
        context.GetAssetManager().FindLoadedHandle(materialPath);
    REQUIRE(meshHandle.IsValid());
    REQUIRE(materialHandle.IsValid());
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(meshHandle) == 2);
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(materialHandle) == 1);

    int meshReferenceCount = 0;
    int materialReferenceCount = 0;
    context.GetWorld().ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            const auto* component = actor.GetComponent<Ant::Scene::StaticMeshComponent>();
            if (component == nullptr)
            {
                return;
            }

            const Ant::Asset::AssetReference& meshReference =
                component->GetStaticMeshReference();
            REQUIRE(meshReference.IsPersistent());
            CHECK(meshReference.GetId().ToString() ==
                "11111111-2222-3333-4444-555555555555");
            ++meshReferenceCount;

            const Ant::Asset::AssetReference& materialReference =
                component->GetMaterialReference();
            if (materialReference.IsValid())
            {
                REQUIRE(materialReference.IsPersistent());
                CHECK(materialReference.GetId().ToString() ==
                    "22222222-3333-4444-5555-666666666666");
                ++materialReferenceCount;
            }
        });
    CHECK(meshReferenceCount == 2);
    CHECK(materialReferenceCount == 1);
}

TEST_CASE("AntEditor generated scene preserves persistent asset identity across rename and reopen", "[Editor][Asset][Scene][Startup][M9]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();
    const std::filesystem::path sceneFile =
        tempProjectRoot / "Content" / "Scenes" / "Startup.antscene";

    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(tempProjectRoot / "Sample.antproject").IsValid());

    std::vector<Ant::Asset::AssetHandle> acquisitions;
    REQUIRE(Ant::Editor::BuildAntEditorDemoScene(
        context.GetWorld(),
        context.GetAssetManager(),
        acquisitions));
    context.AdoptWorldAssetAcquisitions(std::move(acquisitions));

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    const Ant::Serialization::SceneSaveResult saved =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(
            context.GetWorld(), registry);
    REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
    {
        std::ofstream scene(sceneFile, std::ios::binary | std::ios::trunc);
        REQUIRE(scene);
        scene << saved.m_Text;
    }

    const std::filesystem::path oldMeshFile =
        tempProjectRoot / "Content" / "Meshes" / "Triangle.antmesh";
    const std::filesystem::path oldMeshMetadata =
        tempProjectRoot / "Content" / "Meshes" / "Triangle.antmeta";
    const std::filesystem::path renamedMeshFile =
        tempProjectRoot / "Content" / "Meshes" / "RenamedTriangle.antmesh";
    const std::filesystem::path renamedMeshMetadata =
        tempProjectRoot / "Content" / "Meshes" / "RenamedTriangle.antmeta";
    std::filesystem::rename(oldMeshFile, renamedMeshFile);
    std::filesystem::rename(oldMeshMetadata, renamedMeshMetadata);
    const Ant::Asset::AssetPath renamedMeshPath = Ant::Asset::AssetPath::Parse(
        "asset://Game/Meshes/RenamedTriangle.antmesh").GetValue();

    REQUIRE(context.RescanProject().IsValid());
    const Ant::Editor::EditorAssetEntry* sceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);
    const Ant::Editor::EditorAssetLoadResult reopened = context.LoadSceneAsset(*sceneEntry);
    REQUIRE(reopened.m_bSuccess);

    int meshComponentCount = 0;
    int materialReferenceCount = 0;
    context.GetWorld().ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            const auto* component = actor.GetComponent<Ant::Scene::StaticMeshComponent>();
            if (component == nullptr)
            {
                return;
            }

            ++meshComponentCount;
            const Ant::Asset::AssetReference& meshReference =
                component->GetStaticMeshReference();
            REQUIRE(meshReference.IsPersistent());
            CHECK(meshReference.GetId().ToString() ==
                "11111111-2222-3333-4444-555555555555");
            const Ant::Asset::AssetHandle meshHandle =
                component->GetLoadedStaticMeshHandle();
            REQUIRE(meshHandle.IsValid());
            CHECK(context.GetAssetManager().GetAssetReference(meshHandle).GetAssetPath() ==
                renamedMeshPath);
            REQUIRE(context.GetAssetManager().ResolveStaticMesh(meshHandle) != nullptr);

            const Ant::Asset::AssetReference& materialReference =
                component->GetMaterialReference();
            if (!materialReference.IsValid())
            {
                return;
            }

            ++materialReferenceCount;
            REQUIRE(materialReference.IsPersistent());
            CHECK(materialReference.GetId().ToString() ==
                "22222222-3333-4444-5555-666666666666");
            const Ant::Asset::AssetHandle materialHandle =
                component->GetLoadedMaterialHandle();
            REQUIRE(materialHandle.IsValid());
            REQUIRE(context.GetAssetManager().ResolveMaterial(materialHandle) != nullptr);
        });
    CHECK(meshComponentCount == 2);
    CHECK(materialReferenceCount == 1);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot.parent_path(), cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("EditorContext rolls back scene dependency loads when validation fails", "[Editor][Asset][Scene][M9][Atomic]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();
    const std::filesystem::path materialFile =
        tempProjectRoot / "Content" / "Materials" / "Checker.antmat";
    {
        std::ofstream material(materialFile, std::ios::binary | std::ios::trunc);
        REQUIRE(material);
        material << "not a material document\n";
    }

    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(tempProjectRoot / "Sample.antproject").IsValid());
    const Ant::Editor::EditorAssetEntry* sceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);

    const Ant::Scene::ActorHandle existingActor = context.GetWorld().SpawnActor("ExistingActor");
    Ant::Scene::Actor* existingActorPtr = context.GetWorld().ResolveActor(existingActor);
    REQUIRE(existingActorPtr != nullptr);
    existingActorPtr->SetDebugLabel("Keep Me");
    context.GetSelection().SetSelectedActor(existingActor);

    const Ant::Asset::AssetPath scenePath = sceneEntry->m_Data.m_Path;
    const Ant::Asset::AssetPath meshPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();
    const Ant::Asset::AssetPath materialPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue();
    const std::size_t loadedCountBefore = context.GetAssetManager().GetLoadedCount();

    const Ant::Editor::EditorAssetLoadResult result = context.LoadSceneAsset(*sceneEntry);

    CHECK_FALSE(result.m_bSuccess);
    CHECK(context.GetAssetManager().GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(context.GetAssetManager().FindLoadedHandle(scenePath).IsValid());
    CHECK_FALSE(context.GetAssetManager().FindLoadedHandle(meshPath).IsValid());
    CHECK_FALSE(context.GetAssetManager().FindLoadedHandle(materialPath).IsValid());
    CHECK(context.GetWorld().GetActorCount() == 1);
    CHECK(context.GetWorld().ResolveActor(existingActor) == existingActorPtr);
    CHECK(existingActorPtr->GetDebugLabel() == "Keep Me");
    CHECK(context.GetSelection().GetSelectedActor() == existingActor);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot.parent_path(), cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("EditorContext preserves scene identity across asset rename and reopen", "[Editor][Asset][Scene][M9]")
{
    const std::string expectedMeshReference =
        "AssetRef(Id=11111111-2222-3333-4444-555555555555, Path=asset://Game/Meshes/Triangle.antmesh, Type=StaticMesh)";
    const std::string expectedMaterialReference =
        "AssetRef(Id=22222222-3333-4444-5555-666666666666, Path=asset://Game/Materials/Checker.antmat, Type=Material)";
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();
    const std::filesystem::path sceneFile =
        tempProjectRoot / "Content" / "Scenes" / "Startup.antscene";
    {
        std::ofstream scene(sceneFile, std::ios::binary | std::ios::trunc);
        REQUIRE(scene);
        scene <<
            "AntScene 1\n"
            "Actor 41 type=Actor label=\"PersistentTriangle\"\n"
            "  Component 99 type=StaticMeshComponent\n"
            "    StaticMesh = " << expectedMeshReference << "\n"
            "    Material = " << expectedMaterialReference << "\n";
    }

    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(tempProjectRoot / "Sample.antproject").IsValid());
    const Ant::Editor::EditorAssetEntry* sceneEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);

    const Ant::Editor::EditorAssetLoadResult firstLoad = context.LoadSceneAsset(*sceneEntry);
    REQUIRE(firstLoad.m_bSuccess);
    const auto sourceDocument =
        context.GetAssetManager().ResolveSceneDocument(firstLoad.m_Handle);
    REQUIRE(sourceDocument != nullptr);
    CHECK(sourceDocument->m_FileVersion == 2);
    CHECK(sourceDocument->m_bMigratedFromLegacy);
    REQUIRE(sourceDocument->m_Actors.size() == 1);
    const Ant::Serialization::SceneActorRecord& sourceActor = sourceDocument->m_Actors[0];
    CHECK(sourceActor.m_Id.IsValid());
    CHECK(sourceActor.m_Id == context.GetDocument().GetSelectedActorId());
    CHECK(sourceActor.m_TypeName == "Actor");
    CHECK(sourceActor.m_Label == "PersistentTriangle");
    REQUIRE(sourceActor.m_Components.size() == 1);
    const Ant::Serialization::SceneComponentRecord& sourceComponent =
        sourceActor.m_Components[0];
    CHECK(sourceComponent.m_Id.IsValid());
    CHECK(sourceComponent.m_Id != sourceActor.m_Id);
    CHECK(sourceComponent.m_OwnerId == sourceActor.m_Id);
    CHECK(sourceComponent.m_TypeName == "StaticMeshComponent");
    REQUIRE(FindSceneProperty(sourceComponent, "RelativeTransform") != nullptr);
    const Ant::Serialization::ScenePropertyRecord* meshProperty =
        FindSceneProperty(sourceComponent, "StaticMesh");
    const Ant::Serialization::ScenePropertyRecord* materialProperty =
        FindSceneProperty(sourceComponent, "Material");
    REQUIRE(meshProperty != nullptr);
    REQUIRE(materialProperty != nullptr);
    const std::string& documentMeshReference =
        meshProperty->m_Value.AsAssetReference().m_Path;
    const std::string& documentMaterialReference =
        materialProperty->m_Value.AsAssetReference().m_Path;
    CHECK(documentMeshReference == expectedMeshReference);
    CHECK(documentMaterialReference == expectedMaterialReference);

    const auto parsedDocumentMeshReference =
        Ant::Asset::AssetReference::Parse(documentMeshReference);
    const auto parsedDocumentMaterialReference =
        Ant::Asset::AssetReference::Parse(documentMaterialReference);
    REQUIRE(parsedDocumentMeshReference.HasValue());
    REQUIRE(parsedDocumentMaterialReference.HasValue());
    CHECK(parsedDocumentMeshReference.GetValue().GetId().ToString() ==
        "11111111-2222-3333-4444-555555555555");
    CHECK(parsedDocumentMeshReference.GetValue().GetAssetPath().ToString() ==
        "asset://Game/Meshes/Triangle.antmesh");
    CHECK(parsedDocumentMeshReference.GetValue().GetTypeHint() ==
        Ant::Asset::AssetType::StaticMesh);
    CHECK(parsedDocumentMaterialReference.GetValue().GetId().ToString() ==
        "22222222-3333-4444-5555-666666666666");
    CHECK(parsedDocumentMaterialReference.GetValue().GetAssetPath().ToString() ==
        "asset://Game/Materials/Checker.antmat");
    CHECK(parsedDocumentMaterialReference.GetValue().GetTypeHint() ==
        Ant::Asset::AssetType::Material);

    REQUIRE(context.GetSelection().HasSelectedActor());
    Ant::Scene::Actor* firstActor =
        context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(firstActor != nullptr);
    Ant::Scene::StaticMeshComponent* firstMesh =
        firstActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(firstMesh != nullptr);
    const Ant::Asset::AssetReference meshReference = firstMesh->GetStaticMeshReference();
    const Ant::Asset::AssetReference materialReference = firstMesh->GetMaterialReference();
    const Ant::Asset::AssetHandle firstMeshHandle = firstMesh->GetLoadedStaticMeshHandle();
    const Ant::Asset::AssetHandle firstMaterialHandle = firstMesh->GetLoadedMaterialHandle();
    CHECK(meshReference.GetId().ToString() == "11111111-2222-3333-4444-555555555555");
    CHECK(meshReference.GetTypeHint() == Ant::Asset::AssetType::StaticMesh);
    CHECK(materialReference.GetId().ToString() == "22222222-3333-4444-5555-666666666666");
    CHECK(materialReference.GetTypeHint() == Ant::Asset::AssetType::Material);
    REQUIRE(context.GetAssetManager().ResolveStaticMesh(firstMeshHandle) != nullptr);
    REQUIRE(context.GetAssetManager().ResolveMaterial(firstMaterialHandle) != nullptr);

    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(registry).m_bSuccess);
    const Ant::Serialization::SceneSaveResult saved =
        Ant::Serialization::SceneSerializer::SaveLegacyWorldForTesting(
            context.GetWorld(), registry);
    REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
    {
        std::ofstream scene(sceneFile, std::ios::binary | std::ios::trunc);
        REQUIRE(scene);
        scene << saved.m_Text;
    }

    const std::filesystem::path oldMeshFile =
        tempProjectRoot / "Content" / "Meshes" / "Triangle.antmesh";
    const std::filesystem::path oldMeshMetadata =
        tempProjectRoot / "Content" / "Meshes" / "Triangle.antmeta";
    const std::filesystem::path renamedMeshFile =
        tempProjectRoot / "Content" / "Meshes" / "RenamedTriangle.antmesh";
    const std::filesystem::path renamedMeshMetadata =
        tempProjectRoot / "Content" / "Meshes" / "RenamedTriangle.antmeta";
    std::filesystem::rename(oldMeshFile, renamedMeshFile);
    std::filesystem::rename(oldMeshMetadata, renamedMeshMetadata);
    const Ant::Asset::AssetPath renamedMeshPath = Ant::Asset::AssetPath::Parse(
        "asset://Game/Meshes/RenamedTriangle.antmesh").GetValue();

    REQUIRE(context.RescanProject().IsValid());
    CHECK(context.GetAssetManager().ResolveStaticMesh(firstMeshHandle) != nullptr);
    CHECK(context.GetAssetManager().ResolveMaterial(firstMaterialHandle) != nullptr);
    CHECK(firstMesh->GetStaticMeshReference() == meshReference);
    CHECK(firstMesh->GetMaterialReference() == materialReference);

    sceneEntry = FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Startup.antscene");
    REQUIRE(sceneEntry != nullptr);
    const Ant::Editor::EditorAssetLoadResult reopened = context.LoadSceneAsset(*sceneEntry);
    REQUIRE(reopened.m_bSuccess);
    REQUIRE(context.GetSelection().HasSelectedActor());
    Ant::Scene::Actor* reopenedActor =
        context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(reopenedActor != nullptr);
    Ant::Scene::StaticMeshComponent* reopenedMesh =
        reopenedActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(reopenedMesh != nullptr);
    CHECK(reopenedMesh->GetStaticMeshReference() == meshReference);
    CHECK(reopenedMesh->GetMaterialReference() == materialReference);
    CHECK(reopenedMesh->GetLoadedStaticMeshHandle().IsValid());
    CHECK(reopenedMesh->GetLoadedMaterialHandle().IsValid());
    CHECK(reopenedMesh->GetLoadedStaticMeshHandle() ==
        context.GetAssetManager().FindLoadedHandle(renamedMeshPath));
    CHECK(context.GetAssetManager().GetAssetReference(
        reopenedMesh->GetLoadedStaticMeshHandle()).GetAssetPath() == renamedMeshPath);
    CHECK(reopenedMesh->GetLoadedMaterialHandle() ==
        context.GetAssetManager().FindLoadedHandle(
            reopenedMesh->GetMaterialReference().GetAssetPath()));
    REQUIRE(context.GetAssetManager().ResolveStaticMesh(
        reopenedMesh->GetLoadedStaticMeshHandle()) != nullptr);
    REQUIRE(context.GetAssetManager().ResolveMaterial(
        reopenedMesh->GetLoadedMaterialHandle()) != nullptr);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetBrowserPanel routes authored changes through the document", "[Editor][Asset][Scene][Source]")
{
    const std::string source = ReadEditorImGuiSource("AssetBrowserPanel.cpp");

    CHECK(source.find("m_Dialogs.Open") != std::string::npos);
    CHECK(source.find("CreateMeshActor") != std::string::npos);
    CHECK(source.find("FromIdAndPath") != std::string::npos);
    CHECK(source.find("SpawnActor") == std::string::npos);
    CHECK(source.find("AssetReference(entry.m_AssetPathText)") == std::string::npos);
}

TEST_CASE("EditorContext rescans project content roots for Asset Browser", "[Editor][Asset][M9]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();

    Ant::Editor::EditorContext context;
    Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(tempProjectRoot / "Sample.antproject");
    REQUIRE(openResult.IsValid());
    REQUIRE(FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Checker.anttex") != nullptr);

    std::filesystem::remove(tempProjectRoot / "Content" / "Textures" / "Checker.anttex");
    Ant::Editor::EditorProjectOpenResult rescanResult = context.RescanProject();
    REQUIRE(rescanResult.IsValid());

    CHECK(FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Checker.anttex") == nullptr);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("EditorContext preserves cache and browser state when a rescan is fatal", "[Editor][Asset][M9][Atomic]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();

    Ant::Editor::EditorContext context;
    Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(tempProjectRoot / "Sample.antproject");
    REQUIRE(openResult.IsValid());

    const Ant::Asset::AssetPath texturePath =
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue();
    const Ant::Asset::AssetLoadResult loadResult = context.GetAssetManager().Load(texturePath);
    REQUIRE(loadResult.IsValid());
    const std::size_t publishedEntryCount = context.GetAssetBrowserModel().GetEntries().size();
    const std::size_t publishedLoadedCount = context.GetAssetManager().GetLoadedCount();
    REQUIRE(publishedEntryCount == 4);

    std::error_code renameError;
    std::filesystem::rename(
        tempProjectRoot / "Content",
        tempProjectRoot / "ContentMoved",
        renameError);
    REQUIRE_FALSE(renameError);

    const Ant::Editor::EditorProjectOpenResult rescanResult = context.RescanProject();

    CHECK_FALSE(rescanResult.IsValid());
    CHECK(rescanResult.GetErrorMessage().find("content root does not exist") != std::string::npos);
    REQUIRE(rescanResult.m_Diagnostics.size() == 1);
    CHECK(rescanResult.m_Diagnostics[0].m_SourceFile == tempProjectRoot / "Content");
    CHECK(context.GetAssetRegistry().FindByPath(texturePath) != nullptr);
    CHECK(context.GetAssetBrowserModel().GetEntries().size() == publishedEntryCount);
    CHECK(context.GetAssetManager().GetLoadedCount() == publishedLoadedCount);
    CHECK(context.GetAssetManager().IsLoaded(loadResult.m_Handle));

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("EditorContext preserves project and asset bindings when opening invalid project B", "[Editor][Asset][M9][OpenProjectAtomic]")
{
    const std::filesystem::path sampleProjectFile =
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject";
    const std::filesystem::path invalidProjectFile =
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR).parent_path() /
        "InvalidContentRootProject" /
        "BrokenContentRoot.antproject";

    Ant::Editor::EditorContext context;
    const Ant::Editor::EditorProjectOpenResult openA = context.OpenProject(sampleProjectFile);
    REQUIRE(openA.IsValid());

    const Ant::Asset::AssetPath texturePath =
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue();
    const Ant::Asset::AssetLoadResult textureLoad = context.GetAssetManager().Load(texturePath);
    REQUIRE(textureLoad.IsValid());
    const std::filesystem::path publishedProjectFile = context.GetProjectContext().GetProjectFile();
    const std::string publishedProjectName = context.GetProjectContext().GetProjectName();
    const std::size_t publishedLoadedCount = context.GetAssetManager().GetLoadedCount();
    const std::vector<Ant::Editor::EditorAssetEntry> publishedEntries =
        context.GetAssetBrowserModel().GetEntries();
    REQUIRE(publishedEntries.size() == 4);

    const Ant::Editor::EditorProjectOpenResult openB = context.OpenProject(invalidProjectFile);

    CHECK_FALSE(openB.IsValid());
    CHECK(openB.GetErrorMessage().find("content root does not exist") != std::string::npos);
    CHECK(context.GetProjectContext().GetProjectFile() == publishedProjectFile);
    CHECK(context.GetProjectContext().GetProjectName() == publishedProjectName);
    CHECK(context.GetAssetRegistry().FindByPath(texturePath) != nullptr);
    CHECK(context.GetAssetManager().GetLoadedCount() == publishedLoadedCount);
    CHECK(context.GetAssetManager().IsLoaded(textureLoad.m_Handle));

    const std::vector<Ant::Editor::EditorAssetEntry>& entriesAfterFailure =
        context.GetAssetBrowserModel().GetEntries();
    REQUIRE(entriesAfterFailure.size() == publishedEntries.size());
    for (std::size_t index = 0; index < publishedEntries.size(); ++index)
    {
        CHECK(entriesAfterFailure[index].m_AssetPathText == publishedEntries[index].m_AssetPathText);
        CHECK(entriesAfterFailure[index].m_IdText == publishedEntries[index].m_IdText);
    }
}

TEST_CASE("EditorContext clears the old world and selection after a successful project switch", "[Editor][Asset][M9][OpenProject]")
{
    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject").IsValid());

    const Ant::Scene::ActorHandle oldActor = context.GetWorld().SpawnActor("OldProjectActor");
    REQUIRE(oldActor.IsValid());
    context.GetSelection().SetSelectedActor(oldActor);
    REQUIRE(context.GetSelection().HasSelectedActor());

    const std::filesystem::path nextProject =
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR).parent_path() /
        "MissingDemoAssetsProject" / "MissingDemoAssets.antproject";
    const Ant::Editor::EditorProjectOpenResult switched = context.OpenProject(nextProject);

    REQUIRE(switched.IsValid());
    CHECK(context.GetProjectContext().GetProjectName() == "MissingDemoAssets");
    CHECK(context.GetWorld().GetActorCount() == 0);
    CHECK_FALSE(context.GetSelection().HasSelectedActor());
    CHECK(context.GetWorld().ResolveActor(oldActor) == nullptr);
}

TEST_CASE("EditorContext opens projects with recoverable metadata errors", "[Editor][Asset][M9][Recoverable]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToEditorTemp();
    const std::filesystem::path metadataFile =
        tempProjectRoot / "Content" / "Textures" / "Checker.antmeta";
    {
        std::ofstream metadata(metadataFile);
        metadata << R"({"FileVersion":1,"Id":7,"Type":"Texture"})";
    }

    Ant::Editor::EditorContext context;
    const Ant::Editor::EditorProjectOpenResult openResult =
        context.OpenProject(tempProjectRoot / "Sample.antproject");

    REQUIRE(openResult.IsValid());
    REQUIRE(openResult.m_Diagnostics.size() == 1);
    CHECK(openResult.m_Diagnostics[0].m_Severity == Ant::Asset::AssetDiagnosticSeverity::Error);
    CHECK(openResult.m_Diagnostics[0].m_SourceFile == metadataFile);
    REQUIRE(context.GetAssetRegistry().GetDiagnostics().size() == 1);
    CHECK(context.GetAssetRegistry().GetDiagnostics()[0].m_Severity ==
        Ant::Asset::AssetDiagnosticSeverity::Error);
    CHECK(context.GetAssetRegistry().GetDiagnostics()[0].m_SourceFile == metadataFile);

    const Ant::Editor::EditorAssetEntry* textureEntry =
        FindAssetEntry(context.GetAssetBrowserModel().GetEntries(), "Checker.anttex");
    REQUIRE(textureEntry != nullptr);
    CHECK_FALSE(textureEntry->m_bHasPersistentMetadata);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("EditorAssetBrowserModel source no longer owns recursive root scanning", "[Editor][Asset][M9][Source]")
{
    const std::string source = ReadEditorCorePrivateSource("EditorAssetBrowserModel.cpp");
    CHECK(source.find("recursive_directory_iterator") == std::string::npos);
    CHECK(source.find("SetRoots") == std::string::npos);
    CHECK(source.find("ScanContentRoots") == std::string::npos);
    CHECK(source.find("EnumerateAssets") != std::string::npos);
}

TEST_CASE("EditorLogBuffer keeps a larger bounded history and reports drops", "[Editor]")
{
    Ant::Editor::EditorLogBuffer defaultBuffer;
    CHECK(defaultBuffer.GetCapacity() == 10000);
    CHECK(defaultBuffer.GetDroppedRecordCount() == 0);

    Ant::Editor::EditorLogBuffer smallBuffer(2);
    smallBuffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Core"),
        .m_Verbosity = Ant::Core::LogVerbosity::Error,
        .m_Message = "boot error",
    });
    smallBuffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Renderer"),
        .m_Verbosity = Ant::Core::LogVerbosity::Warning,
        .m_Message = "mesh warning",
    });
    smallBuffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("DebugUI"),
        .m_Verbosity = Ant::Core::LogVerbosity::Display,
        .m_Message = "panel display",
    });

    CHECK(smallBuffer.GetCapacity() == 2);
    CHECK(smallBuffer.GetDroppedRecordCount() == 1);

    const std::vector<Ant::Editor::EditorLogRecord> records = smallBuffer.GetRecords();
    REQUIRE(records.size() == 2);
    CHECK(records[0].m_Category == "Renderer");
    CHECK(records[1].m_Category == "DebugUI");

    smallBuffer.Clear();
    CHECK(smallBuffer.GetRecords().empty());
    CHECK(smallBuffer.GetDroppedRecordCount() == 0);
}

TEST_CASE("EditorLogBuffer ring overwrites in sequence order without relocating records", "[Editor][Log][Snapshot]")
{
    Ant::Editor::EditorLogBuffer buffer(2);
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 1,
        .m_Category = Ant::Name("Core"),
        .m_Message = "first",
    });
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 2,
        .m_Category = Ant::Name("Renderer"),
        .m_Message = "second",
    });

    const Ant::Editor::EditorLogFilter filter;
    const auto beforeOverwrite = buffer.BuildSnapshot(filter, 0);
    REQUIRE(beforeOverwrite);
    REQUIRE(beforeOverwrite->m_VisibleRecords.size() == 2);
    const Ant::Editor::EditorLogRecord* retainedRecord =
        beforeOverwrite->m_VisibleRecords[1].Get();

    Ant::Editor::EditorLogRecord::ResetCopyMoveCountsForTesting();
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 3,
        .m_Category = Ant::Name("DebugUI"),
        .m_Message = "third",
    });

    const auto afterOverwrite = buffer.BuildSnapshot(filter, 0);
    REQUIRE(afterOverwrite);
    REQUIRE(afterOverwrite.Get() != beforeOverwrite.Get());
    REQUIRE(afterOverwrite->m_VisibleRecords.size() == 2);
    CHECK(afterOverwrite->m_VisibleRecords[0]->m_Sequence == 2);
    CHECK(afterOverwrite->m_VisibleRecords[1]->m_Sequence == 3);
    CHECK(afterOverwrite->m_VisibleRecords[0].Get() == retainedRecord);
    CHECK(beforeOverwrite->m_VisibleRecords[0]->m_Sequence == 1);
    CHECK(beforeOverwrite->m_VisibleRecords[1]->m_Sequence == 2);
    CHECK(afterOverwrite->m_Categories == std::vector<std::string>{ "DebugUI", "Renderer" });
    CHECK(buffer.GetDroppedRecordCount() == 1);

    const Ant::Editor::EditorLogRecordCopyMoveCounts copyMoveCounts =
        Ant::Editor::EditorLogRecord::CaptureCopyMoveCountsForTesting();
    CHECK(copyMoveCounts.m_CopyCount == 0);
    CHECK(copyMoveCounts.m_MoveCount == 0);
}

TEST_CASE("EditorLogBuffer caches revisioned immutable snapshots", "[Editor][Log][Snapshot]")
{
    Ant::Editor::EditorLogBuffer buffer(4);
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 10,
        .m_Category = Ant::Name("Core"),
        .m_Message = "boot ready",
    });
    Ant::Editor::EditorLogRecord::ResetCopyMoveCountsForTesting();

    Ant::Editor::EditorLogFilter filter;
    const auto first = buffer.BuildSnapshot(filter, 7);
    const std::size_t firstBuildCount = buffer.GetSnapshotBuildCountForTesting();
    const auto unchanged = buffer.BuildSnapshot(filter, 7);
    REQUIRE(first);
    CHECK(unchanged.Get() == first.Get());
    CHECK(buffer.GetSnapshotBuildCountForTesting() == firstBuildCount);

    filter.m_TextSubstring = "boot";
    const auto refiltered = buffer.BuildSnapshot(filter, 8);
    REQUIRE(refiltered);
    CHECK(refiltered.Get() != first.Get());
    CHECK(buffer.GetSnapshotBuildCountForTesting() == firstBuildCount + 1);
    CHECK(buffer.BuildSnapshot(filter, 8).Get() == refiltered.Get());
    CHECK(buffer.GetSnapshotBuildCountForTesting() == firstBuildCount + 1);

    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 11,
        .m_Category = Ant::Name("Renderer"),
        .m_Message = "boot frame",
    });
    const auto appended = buffer.BuildSnapshot(filter, 8);
    REQUIRE(appended);
    CHECK(appended.Get() != refiltered.Get());
    CHECK(appended->m_DataRevision != refiltered->m_DataRevision);
    CHECK(appended->m_FilterRevision == 8);
    CHECK(appended->m_VisibleRecords.size() == 2);
    CHECK(buffer.GetSnapshotBuildCountForTesting() == firstBuildCount + 2);
    CHECK(buffer.BuildSnapshot(filter, 8).Get() == appended.Get());
    CHECK(buffer.GetSnapshotBuildCountForTesting() == firstBuildCount + 2);

    const Ant::Editor::EditorLogRecordCopyMoveCounts copyMoveCounts =
        Ant::Editor::EditorLogRecord::CaptureCopyMoveCountsForTesting();
    CHECK(copyMoveCounts.m_CopyCount == 0);
    CHECK(copyMoveCounts.m_MoveCount == 0);
}

TEST_CASE("EditorLogBuffer category allocation failure preserves ring and snapshot", "[Editor][Log][Snapshot]")
{
    const Ant::Editor::EditorLogFilter filter;

    SECTION("before an unfilled append")
    {
        Ant::Editor::EditorLogBuffer buffer(3);
        buffer.Serialize(Ant::Core::LogRecord{
            .m_Sequence = 1,
            .m_Category = Ant::Name("Core"),
            .m_Message = "first",
        });
        const auto beforeFailure = buffer.BuildSnapshot(filter, 0);

        buffer.InjectCategoryAllocationFailureForTesting();
        CHECK_THROWS_AS(
            buffer.Serialize(Ant::Core::LogRecord{
                .m_Sequence = 2,
                .m_Category = Ant::Name("Renderer"),
                .m_Message = "second",
            }),
            std::bad_alloc);

        const auto afterFailure = buffer.BuildSnapshot(filter, 0);
        CHECK(afterFailure.Get() == beforeFailure.Get());
        CHECK(buffer.GetRecordCount() == 1);
        CHECK(buffer.GetDroppedRecordCount() == 0);
        CHECK(buffer.GetCategories() == std::vector<std::string>{ "Core" });
    }

    SECTION("before a full-ring overwrite")
    {
        Ant::Editor::EditorLogBuffer buffer(2);
        buffer.Serialize(Ant::Core::LogRecord{
            .m_Sequence = 1,
            .m_Category = Ant::Name("Core"),
            .m_Message = "first",
        });
        buffer.Serialize(Ant::Core::LogRecord{
            .m_Sequence = 2,
            .m_Category = Ant::Name("Renderer"),
            .m_Message = "second",
        });
        const auto beforeFailure = buffer.BuildSnapshot(filter, 0);

        buffer.InjectCategoryAllocationFailureForTesting();
        CHECK_THROWS_AS(
            buffer.Serialize(Ant::Core::LogRecord{
                .m_Sequence = 3,
                .m_Category = Ant::Name("DebugUI"),
                .m_Message = "third",
            }),
            std::bad_alloc);

        const auto afterFailure = buffer.BuildSnapshot(filter, 0);
        CHECK(afterFailure.Get() == beforeFailure.Get());
        CHECK(buffer.GetRecordCount() == 2);
        CHECK(buffer.GetDroppedRecordCount() == 0);
        CHECK(buffer.GetCategories() == std::vector<std::string>{ "Core", "Renderer" });
        REQUIRE(afterFailure->m_VisibleRecords.size() == 2);
        CHECK(afterFailure->m_VisibleRecords[0]->m_Sequence == 1);
        CHECK(afterFailure->m_VisibleRecords[1]->m_Sequence == 2);
    }
}

TEST_CASE("EditorLogBuffer filters text categories and severity groups", "[Editor]")
{
    Ant::Editor::EditorLogBuffer buffer(8);
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Core"),
        .m_Verbosity = Ant::Core::LogVerbosity::Error,
        .m_Message = "boot error",
    });
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Renderer"),
        .m_Verbosity = Ant::Core::LogVerbosity::Warning,
        .m_Message = "mesh warning",
    });
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Renderer"),
        .m_Verbosity = Ant::Core::LogVerbosity::Display,
        .m_Message = "mesh display",
    });
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Renderer"),
        .m_Verbosity = Ant::Core::LogVerbosity::VeryVerbose,
        .m_Message = "mesh verbose",
    });

    const std::vector<std::string> categories = buffer.GetCategories();
    REQUIRE(categories.size() == 2);
    CHECK(categories[0] == "Core");
    CHECK(categories[1] == "Renderer");

    Ant::Editor::EditorLogFilter filter;
    filter.m_DisabledCategories.push_back("Core");
    filter.m_TextSubstring = "mesh";
    filter.m_bShowErrors = false;
    filter.m_bShowWarnings = true;
    filter.m_bShowMessages = false;
    filter.m_bShowVerbose = false;

    const std::vector<Ant::Editor::EditorLogRecord> filtered = buffer.GetFilteredRecords(filter);
    REQUIRE(filtered.size() == 1);
    CHECK(filtered[0].m_Message == "mesh warning");
}

TEST_CASE("EditorLogBuffer preserves structured metadata and filters fields", "[Editor][Log]")
{
    Ant::Editor::EditorLogBuffer buffer(4);
    buffer.Serialize(Ant::Core::LogRecord{
        .m_Sequence = 42,
        .m_TimeSeconds = 12.5,
        .m_ThreadIdText = "worker-thread",
        .m_Category = Ant::Name("Renderer"),
        .m_Verbosity = Ant::Core::LogVerbosity::Display,
        .m_Source = Ant::SourceLocation("Renderer.cpp", 77, "RenderFrame"),
        .m_Message = "draw submitted",
        .m_Fields = {
            Ant::Core::LogField{ .m_Name = "pass", .m_Value = "base" },
            Ant::Core::LogField{ .m_Name = "mesh", .m_Value = "ship" },
        },
    });

    const std::vector<Ant::Editor::EditorLogRecord> records = buffer.GetRecords();
    REQUIRE(records.size() == 1);
    CHECK(records[0].m_Sequence == 42);
    CHECK(records[0].m_ThreadIdText == "worker-thread");
    CHECK(records[0].m_Function == "RenderFrame");
    REQUIRE(records[0].m_Fields.size() == 2);
    CHECK(records[0].m_Fields[0].m_Name == "pass");
    CHECK(records[0].m_Fields[1].m_Value == "ship");

    Ant::Editor::EditorLogFilter fieldFilter;
    fieldFilter.m_FieldSubstring = "ship";
    CHECK(buffer.GetFilteredRecords(fieldFilter).size() == 1);

    fieldFilter.m_FieldSubstring = "shadow";
    CHECK(buffer.GetFilteredRecords(fieldFilter).empty());
}

TEST_CASE("EditorDiagnosticsModel stores bounded reports and groups ensure callsites", "[Editor][Diagnostics]")
{
    Ant::Editor::EditorDiagnosticsModel model(2);
    model.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "first",
        10));
    model.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "second",
        20));
    model.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Fatal,
        "fatal",
        30));

    CHECK(model.GetDroppedReportCount() == 1);
    const std::vector<Ant::Core::DiagnosticsReport> reports = model.GetReports();
    REQUIRE(reports.size() == 2);
    CHECK(reports[0].m_Expression == "second");
    CHECK(reports[1].m_Expression == "fatal");

    Ant::Editor::EditorDiagnosticsModel groupingModel(4);
    groupingModel.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "repeat",
        44));
    groupingModel.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "repeat",
        44));
    groupingModel.AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "other",
        45));

    const std::vector<Ant::Editor::EditorEnsureSummary> summaries =
        groupingModel.GetEnsureSummaries();
    REQUIRE(summaries.size() == 2);
    CHECK(summaries[0].m_Expression == "repeat");
    CHECK(summaries[0].m_HitCount == 2);
    CHECK(summaries[1].m_Expression == "other");
    CHECK(summaries[1].m_HitCount == 1);
}

TEST_CASE("EditorContext owns world selection asset browser and log buffer", "[Editor]")
{
    Ant::Editor::EditorContext context;

    const Ant::Scene::ActorHandle actor = context.GetWorld().SpawnActor("ContextActor");
    context.GetSelection().SetSelectedActor(actor);
    context.GetLogBuffer().Serialize(Ant::Core::LogRecord{
        .m_Category = Ant::Name("Editor"),
        .m_Verbosity = Ant::Core::LogVerbosity::Display,
        .m_Message = "context ready",
    });
    context.GetDiagnosticsModel().AddReport(MakeEditorDiagnosticsReport(
        Ant::Core::DiagnosticsReportKind::Ensure,
        "context ensure",
        90));

    CHECK(context.GetWorld().GetActorCount() == 1);
    CHECK(context.GetSelection().GetSelectedActor() == actor);
    CHECK(context.GetLogBuffer().GetRecords().size() == 1);
    CHECK(context.GetDiagnosticsModel().GetReports().size() == 1);
}

TEST_CASE("Editor log console colors rows by verbosity", "[Editor][Log]")
{
    const std::string logConsoleSource = ReadEditorImGuiSource("LogConsolePanel.cpp");

    CHECK(logConsoleSource.find("GetLogVerbosityColor") != std::string::npos);
    CHECK(logConsoleSource.find("ImGui::TextColored(") != std::string::npos);
    CHECK(logConsoleSource.find("LogVerbosity::Fatal") != std::string::npos);
    CHECK(logConsoleSource.find("LogVerbosity::Error") != std::string::npos);
    CHECK(logConsoleSource.find("LogVerbosity::Warning") != std::string::npos);
    CHECK(logConsoleSource.find("LogVerbosity::Verbose") != std::string::npos);
    CHECK(logConsoleSource.find("LogVerbosity::VeryVerbose") != std::string::npos);
    CHECK(logConsoleSource.find("ImGui::GetStyleColorVec4(ImGuiCol_Text)") !=
        std::string::npos);
}

TEST_CASE("Editor log console exposes toolbar category severity and count controls", "[Editor][Log]")
{
    const std::string logConsoleSource = ReadEditorImGuiSource("LogConsolePanel.cpp");

    CHECK(logConsoleSource.find("InputText(\"##LogSearch\"") != std::string::npos);
    CHECK(logConsoleSource.find("InputText(\"##LogFieldSearch\"") != std::string::npos);
    CHECK(logConsoleSource.find("InputText(\"Category\"") == std::string::npos);
    CHECK(logConsoleSource.find("Checkbox(\"Errors\"") != std::string::npos);
    CHECK(logConsoleSource.find("Checkbox(\"Warnings\"") != std::string::npos);
    CHECK(logConsoleSource.find("Checkbox(\"Logs\"") != std::string::npos);
    CHECK(logConsoleSource.find("Checkbox(\"Verbose\"") != std::string::npos);
    CHECK(logConsoleSource.find("BeginPopup(\"LogCategoryFilter\"") != std::string::npos);
    CHECK(logConsoleSource.find("BuildSnapshot") != std::string::npos);
    CHECK(logConsoleSource.find("m_Categories") != std::string::npos);
    CHECK(logConsoleSource.find("GetCategories()") == std::string::npos);
    CHECK(logConsoleSource.find("GetDroppedRecordCount()") != std::string::npos);
    CHECK(logConsoleSource.find("GetCapacity()") != std::string::npos);
    CHECK(logConsoleSource.find("ImGui::BeginTable(\"LogRecordsTable\"") != std::string::npos);
    CHECK(logConsoleSource.find("ImGuiListClipper") != std::string::npos);
    CHECK(logConsoleSource.find("m_FieldSubstring") != std::string::npos);
    CHECK(logConsoleSource.find("m_ThreadIdText") != std::string::npos);
    CHECK(logConsoleSource.find("m_Function") != std::string::npos);
    CHECK(logConsoleSource.find("m_Fields") != std::string::npos);
}

TEST_CASE("Editor log console table uses explicit non-persisted column sizing", "[Editor][Log]")
{
    const std::string logConsoleSource = ReadEditorImGuiSource("LogConsolePanel.cpp");

    CHECK(logConsoleSource.find("ImGuiTableFlags_NoSavedSettings") != std::string::npos);
    CHECK(logConsoleSource.find("ImGuiTableFlags_SizingStretchSame") != std::string::npos);
    CHECK(logConsoleSource.find("ImGuiTableFlags_SizingStretchProp") == std::string::npos);
    CHECK(logConsoleSource.find(
              "ImGui::TableSetupColumn(\n                                \"Message\",\n                                ImGuiTableColumnFlags_WidthStretch,\n                                1.0f)") !=
        std::string::npos);
    CHECK(logConsoleSource.find(
              "ImGui::TableSetupColumn(\n                                \"Context\",\n                                ImGuiTableColumnFlags_WidthFixed") !=
        std::string::npos);
}

TEST_CASE("Editor diagnostics panels expose log categories ensures and reports", "[Editor][Diagnostics]")
{
    const std::string logCategorySource = ReadEditorImGuiSource("LogCategoryPanel.cpp");
    const std::string ensureSource = ReadEditorImGuiSource("EnsurePanel.cpp");
    const std::string reportSource = ReadEditorImGuiSource("DiagnosticsReportPanel.cpp");
    const std::string panelHeader = ReadEditorImGuiSource("EditorImGuiPanels.h");
    const std::string registrySource = ReadEditorCorePrivateSource("EditorPanelRegistry.cpp");
    const std::string cmakeSource = ReadEditorCorePrivateSource("../CMakeLists.txt");

    CHECK(cmakeSource.find("Private/ImGui/LogCategoryPanel.cpp") != std::string::npos);
    CHECK(cmakeSource.find("Private/ImGui/EnsurePanel.cpp") != std::string::npos);
    CHECK(cmakeSource.find("Private/ImGui/DiagnosticsReportPanel.cpp") != std::string::npos);

    CHECK(logCategorySource.find("Logging/LogRegistry.h") != std::string::npos);
    CHECK(logCategorySource.find("GetCategorySnapshots") != std::string::npos);
    CHECK(logCategorySource.find("ResetCategoryVerbosity") != std::string::npos);
    CHECK(logCategorySource.find("SetBreakOnLog") != std::string::npos);

    CHECK(ensureSource.find("DiagnosticsReportKind::Ensure") != std::string::npos);
    CHECK(ensureSource.find("GetEnsureSummaries") != std::string::npos);
    CHECK(ensureSource.find("m_HitCount") != std::string::npos);

    CHECK(reportSource.find("Diagnostics Reports") != std::string::npos);
    CHECK(reportSource.find("FormatDiagnosticsReport") != std::string::npos);
    CHECK(reportSource.find("GetReports") != std::string::npos);

    CHECK(panelHeader.find("CreateLogCategoryPanel") != std::string::npos);
    CHECK(panelHeader.find("CreateEnsurePanel") != std::string::npos);
    CHECK(panelHeader.find("CreateDiagnosticsReportPanel") != std::string::npos);
    CHECK(registrySource.find("CreateLogCategoryPanel") != std::string::npos);
    CHECK(registrySource.find("CreateEnsurePanel") != std::string::npos);
    CHECK(registrySource.find("CreateDiagnosticsReportPanel") != std::string::npos);
}

TEST_CASE("Editor log category table uses explicit non-persisted column sizing", "[Editor][Diagnostics][Log]")
{
    const std::string logCategorySource = ReadEditorImGuiSource("LogCategoryPanel.cpp");

    CHECK(logCategorySource.find("ImGuiTableFlags_NoSavedSettings") != std::string::npos);
    CHECK(logCategorySource.find("ImGuiTableFlags_SizingStretchSame") != std::string::npos);
    CHECK(logCategorySource.find("ImGuiTableFlags_SizingStretchProp") == std::string::npos);
    CHECK(logCategorySource.find(
              "ImGui::TableSetupColumn(\"Category\", ImGuiTableColumnFlags_WidthStretch, 1.0f)") !=
        std::string::npos);
    CHECK(logCategorySource.find(
              "ImGui::TableSetupColumn(\"Break\", ImGuiTableColumnFlags_WidthFixed") !=
        std::string::npos);
}

TEST_CASE("Editor ensure summary table uses explicit non-persisted column sizing", "[Editor][Diagnostics]")
{
    const std::string ensureSource = ReadEditorImGuiSource("EnsurePanel.cpp");

    CHECK(ensureSource.find("ImGuiTableFlags_NoSavedSettings") != std::string::npos);
    CHECK(ensureSource.find("ImGuiTableFlags_SizingStretchSame") != std::string::npos);
    CHECK(ensureSource.find("ImGuiTableFlags_SizingStretchProp") == std::string::npos);
    CHECK(ensureSource.find("ImGui::TableSetupColumn(\"Hits\", ImGuiTableColumnFlags_WidthFixed, 64.0f)") !=
        std::string::npos);
    CHECK(ensureSource.find("ImGui::TableSetupColumn(\"Message\", ImGuiTableColumnFlags_WidthStretch, 1.0f)") !=
        std::string::npos);
}

TEST_CASE("Editor viewport panel presents a texture image without scene draw callbacks", "[Editor][Viewport]")
{
    const std::string viewportSource = ReadEditorImGuiSource("EditorViewportPanel.cpp");

    CHECK(viewportSource.find("ImGui::Image") == std::string::npos);
    CHECK(viewportSource.find("ImTextureID") == std::string::npos);
    CHECK(viewportSource.find("m_ImageRenderer->DrawImage") != std::string::npos);
    CHECK(viewportSource.find("m_TextureView") != std::string::npos);
    CHECK(viewportSource.find("m_TextureId") == std::string::npos);
    CHECK(viewportSource.find("DebugUIViewportImage") != std::string::npos);
    CHECK(viewportSource.find("IsViewportImageReadyForPanelSize") != std::string::npos);
    CHECK(viewportSource.find("[DebugUI][ViewportPanel]") != std::string::npos);
    CHECK(viewportSource.find("CursorScreenPos=(") != std::string::npos);
    CHECK(viewportSource.find("ContentRegionAvail=(") != std::string::npos);
    CHECK(viewportSource.find("ImageReady=") != std::string::npos);
    CHECK(viewportSource.find("ItemRect=(") != std::string::npos);
    CHECK(viewportSource.find("AddCallback") == std::string::npos);
    CHECK(viewportSource.find("DrawViewportSceneCallback") == std::string::npos);
    CHECK(viewportSource.find("SetCursorScreenPos") == std::string::npos);
}

TEST_CASE("Editor viewport panel only submits a texture image that matches the panel size", "[Editor][Viewport]")
{
    const std::string viewportSource = ReadEditorImGuiSource("EditorViewportPanel.cpp");

    CHECK(viewportSource.find("ToViewportImageDimension") != std::string::npos);
    CHECK(viewportSource.find(
        "image.m_Width == static_cast<float>(ToViewportImageDimension(viewportSize.x))") !=
        std::string::npos);
    CHECK(viewportSource.find(
        "image.m_Height == static_cast<float>(ToViewportImageDimension(viewportSize.y))") !=
        std::string::npos);
    CHECK(viewportSource.find("std::fabs(image.m_Width") == std::string::npos);
    CHECK(viewportSource.find("std::fabs(image.m_Height") == std::string::npos);

    const std::size_t readinessCall = viewportSource.find(
        "const bool bImageReady = IsViewportImageReadyForPanelSize(");
    const std::size_t imageSubmit = viewportSource.find("m_ImageRenderer->DrawImage(");
    const std::size_t fallbackCanvas = viewportSource.find("ImGui::InvisibleButton(\"SceneViewportCanvas\"");

    REQUIRE(readinessCall != std::string::npos);
    REQUIRE(imageSubmit != std::string::npos);
    REQUIRE(fallbackCanvas != std::string::npos);
    CHECK(readinessCall < imageSubmit);
    CHECK(imageSubmit < fallbackCanvas);
}
