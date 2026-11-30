#include <Actor.h>
#include <AssetImporter.h>
#include <AssetManager.h>
#include <AssetPath.h>
#include <AssetRegistry.h>
#include <CameraComponent.h>
#include <DirectionalLightComponent.h>
#include <MaterialAsset.h>
#include <Math/Color.h>
#include <ProjectContext.h>
#include <SandboxDemoScene.h>
#include <ActorTypeCatalog.h>
#include <SceneAssetServices.h>
#include <SceneReflection.h>
#include <SandboxRunMode.h>
#include <SandboxDynamicScene.h>
#include <StaticMeshComponent.h>
#include <TextureAsset.h>
#include <World.h>
#include <RHIDevice.h>

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    char* Arg(char* value)
    {
        return value;
    }

    std::string ReadSandboxSourceFile(const char* fileName)
    {
        std::ifstream input(std::string(ANT_SANDBOX_SOURCE_DIR) + "/" + fileName);
        if (!input)
        {
            throw std::runtime_error(std::string("Failed to open ") + fileName);
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::span<const std::byte> SceneBytes(std::string_view text)
    {
        return std::as_bytes(std::span(text));
    }

    struct SceneScanDirectory
    {
        std::filesystem::path m_Path = std::filesystem::temp_directory_path() /
            ("AntSceneScan-" + Ant::Guid::NewGuid().ToString());

        SceneScanDirectory() { REQUIRE(std::filesystem::create_directory(m_Path)); }
        ~SceneScanDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(m_Path, error);
        }
        void Write(const char* name, std::string_view text) const
        {
            std::ofstream file(m_Path / name, std::ios::binary | std::ios::trunc);
            file << text;
            file.close();
            REQUIRE(file);
        }
    };

    struct SandboxProjectAssetFixture
    {
        SandboxProjectAssetFixture()
            : m_Manager(m_Registry, m_Importer)
        {
            REQUIRE(Ant::Scene::RegisterSceneReflection(m_TypeRegistry).m_bSuccess);
            REQUIRE(m_TypeRegistry.Freeze().m_bSuccess);
            REQUIRE(m_Catalog.Freeze(m_TypeRegistry).m_bSuccess);
            m_Importer = Ant::Serialization::CreateRuntimeAssetImporter(Services());
            REQUIRE(Ant::Serialization::RegisterSceneDependencyExtractor(m_Registry, Services()).IsRegistered());
            Ant::Project::ProjectContextOpenResult projectResult =
                Ant::Project::ProjectContext::Open(ANT_DEFAULT_PROJECT_FILE);
            REQUIRE(projectResult.IsValid());
            m_Context = std::move(projectResult.m_Context);
            REQUIRE(m_Registry.ScanContentRoots(m_Context).m_bPublished);
            m_Manager.Reset(m_Registry, m_Importer);
        }

        Ant::Serialization::SceneValidationServices Services() const
        {
            return { &m_TypeRegistry, &m_Catalog };
        }

        ~SandboxProjectAssetFixture()
        {
            m_Manager.DrainDeferredRetiredReleases();
            m_Manager.RetireLedgerForTeardown(std::move(m_Ledger));
        }

        Ant::Reflection::TypeRegistry m_TypeRegistry;
        Ant::Scene::ActorTypeCatalog m_Catalog;

        Ant::Project::ProjectContext m_Context;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::Asset::AssetImporter m_Importer;
        Ant::Asset::AssetManager m_Manager;
        Ant::Asset::AssetAcquisitionLedger m_Ledger;
    };
}

TEST_CASE("Sandbox starts the renderer by default", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char* argv[] = {Arg(executable)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(1, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK_FALSE(mode.m_bEnableDynamicScene);
    CHECK(mode.m_MaxFrames == 0);
    CHECK(mode.m_ProjectFile.find("Sample.antproject") != std::string::npos);
}

TEST_CASE("Sandbox smoke mode stays log-only and bounded", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char smoke[] = "--smoke";
    char* argv[] = {Arg(executable), Arg(smoke)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK_FALSE(mode.m_bEnableDynamicScene);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox render smoke mode renders a bounded frame count", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char* argv[] = {Arg(executable), Arg(smokeRender)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(mode.m_bEnableDynamicScene);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox validates smoke-only renderer failure stages", "[Sandbox][Failure]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char failureSubmit[] = "--smoke-fail-stage=submit";
    char* validArgv[] = {Arg(executable), Arg(smokeRender), Arg(failureSubmit)};
    const Ant::Sandbox::SandboxRunMode validMode =
        Ant::Sandbox::ResolveSandboxRunMode(3, validArgv);

    REQUIRE(validMode.m_SmokeFailureStage.has_value());
    CHECK(*validMode.m_SmokeFailureStage == Ant::Render::FirstLightFrameStage::Submit);
    CHECK(validMode.m_ErrorMessage.empty());

    char failureSyncWorld[] = "--smoke-fail-stage=sync-world";
    char* nonSmokeArgv[] = {Arg(executable), Arg(failureSyncWorld)};
    CHECK_FALSE(
        Ant::Sandbox::ResolveSandboxRunMode(2, nonSmokeArgv).m_ErrorMessage.empty());

    char failureFlag[] = "--smoke-fail-stage";
    char* missingArgv[] = {Arg(executable), Arg(smokeRender), Arg(failureFlag)};
    CHECK_FALSE(
        Ant::Sandbox::ResolveSandboxRunMode(3, missingArgv).m_ErrorMessage.empty());

    char failureEmpty[] = "--smoke-fail-stage=";
    char* emptyArgv[] = {Arg(executable), Arg(smokeRender), Arg(failureEmpty)};
    CHECK_FALSE(
        Ant::Sandbox::ResolveSandboxRunMode(3, emptyArgv).m_ErrorMessage.empty());

    char failureUnknown[] = "--smoke-fail-stage=unknown";
    char* unknownArgv[] = {Arg(executable), Arg(smokeRender), Arg(failureUnknown)};
    CHECK_FALSE(
        Ant::Sandbox::ResolveSandboxRunMode(3, unknownArgv).m_ErrorMessage.empty());
}

TEST_CASE("Sandbox resize smoke suspends and restores across bounded frames", "[Sandbox][Resize]")
{
    char executable[] = "AntSandbox.exe";
    char smokeResize[] = "--smoke-resize";
    char* argv[] = {Arg(executable), Arg(smokeResize)};
    char maxFrames[] = "--max-frames";
    char overrideFrameCount[] = "9";
    char* overrideArgv[] = {
        Arg(executable),
        Arg(smokeResize),
        Arg(maxFrames),
        Arg(overrideFrameCount),
    };

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);
    const Ant::Sandbox::SandboxRunMode overrideMode =
        Ant::Sandbox::ResolveSandboxRunMode(4, overrideArgv);
    const std::string mainSource = ReadSandboxSourceFile("Main.cpp");
    const std::string cmake = ReadSandboxSourceFile("../CMakeLists.txt");

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDynamicScene);
    CHECK(mode.m_bSmokeResize);
    CHECK(mode.m_MaxFrames == 6);
    CHECK(overrideMode.m_MaxFrames == 9);

    const std::size_t firstResize = mainSource.find("Resize(960, 540)");
    const std::size_t suspendedResize = mainSource.find("Resize(0, 0)");
    const std::size_t restoredResize = mainSource.find("Resize(1280, 720)");
    REQUIRE(firstResize != std::string::npos);
    REQUIRE(suspendedResize != std::string::npos);
    REQUIRE(restoredResize != std::string::npos);
    CHECK(firstResize < suspendedResize);
    CHECK(suspendedResize < restoredResize);
    CHECK(mainSource.find("m_ResizeSmokeFrame == 6") != std::string::npos);
    CHECK(mainSource.find("suspendedFrames == 2") != std::string::npos);
    CHECK(mainSource.find("appliedResizes == 2") != std::string::npos);
    CHECK(mainSource.find("presentedFrames == 4") != std::string::npos);
    CHECK(mainSource.find("ResizeRecoveryResult program=AntSandbox") != std::string::npos);

    const std::size_t resizeSmokeTest = cmake.find("NAME AntSandboxNullRHIResizeSmoke");
    REQUIRE(resizeSmokeTest != std::string::npos);
    const std::string resizeSmokeContract = cmake.substr(resizeSmokeTest, 1200);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_MAX_FRAMES=6") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_FRAMES=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PRESENTED=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_DRAWS=8") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_SUSPENDED=2") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_APPLIED=2") != std::string::npos);
}

TEST_CASE("Sandbox normal proof owns a bounded D3D12 capture path", "[Sandbox][NormalProof]")
{
    char executable[] = "AntSandbox.exe";
    char smokeNormal[] = "--smoke-normal-proof";
    char d3d12[] = "--rhi=d3d12";
    char capture[] = "--capture=out/validation/foundation-closure/nonuniform-normal.ppm";
    char* argv[] = {Arg(executable), Arg(smokeNormal), Arg(d3d12), Arg(capture)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(4, argv);

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK(mode.m_bSmokeNormalProof);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 1);
    CHECK(mode.m_CapturePath ==
        "out/validation/foundation-closure/nonuniform-normal.ppm");
}

TEST_CASE("Sandbox debug UI render smoke opts into DebugUI", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char debugUI[] = "--debug-ui";
    char* argv[] = {Arg(executable), Arg(smokeRender), Arg(debugUI)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(3, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_bEnableDynamicScene);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox render smoke can select NullRHI", "[Sandbox][RHI]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char nullRhi[] = "--rhi=null";
    char* argv[] = {Arg(executable), Arg(smokeRender), Arg(nullRhi)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(3, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDynamicScene);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Null);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox required validation mode is explicit and render bounded", "[Sandbox][RHI][Validation]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char d3d12[] = "--rhi=d3d12";
    char validation[] = "--rhi-validation=required";
    char* argv[] = {Arg(executable), Arg(smokeRender), Arg(d3d12), Arg(validation)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(4, argv);

    CHECK(mode.m_bSmokeRender);
    CHECK(mode.m_bRequireRHIValidation);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox render stress mode runs enough frames to reuse frame resources", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char stressRender[] = "--stress-render";
    char* argv[] = {Arg(executable), Arg(stressRender)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(mode.m_bEnableDynamicScene);
    CHECK(mode.m_MaxFrames > 3);
}

TEST_CASE("Sandbox captures startup log command arguments", "[Sandbox][Log]")
{
    char executable[] = "AntSandbox.exe";
    char logCmds[] = "--log-cmds";
    char separatedCommand[] = "LogCore Verbose";
    char equalsCommand[] = "--log-cmds=LogSandbox VeryVerbose";
    char* separatedArgv[] = {Arg(executable), Arg(logCmds), Arg(separatedCommand)};
    char* equalsArgv[] = {Arg(executable), Arg(equalsCommand)};

    const Ant::Sandbox::SandboxRunMode separatedMode =
        Ant::Sandbox::ResolveSandboxRunMode(3, separatedArgv);
    const Ant::Sandbox::SandboxRunMode equalsMode =
        Ant::Sandbox::ResolveSandboxRunMode(2, equalsArgv);

    CHECK(separatedMode.m_LogCommands == "LogCore Verbose");
    CHECK(equalsMode.m_LogCommands == "LogSandbox VeryVerbose");
}

TEST_CASE("Sandbox captures explicit project path arguments", "[Sandbox][Project]")
{
    char executable[] = "AntSandbox.exe";
    char project[] = "--project=Custom.antproject";
    char projectFlag[] = "--project";
    char projectValue[] = "Other.antproject";
    char* equalsArgv[] = {Arg(executable), Arg(project)};
    char* separatedArgv[] = {Arg(executable), Arg(projectFlag), Arg(projectValue)};

    CHECK(Ant::Sandbox::ResolveSandboxRunMode(2, equalsArgv).m_ProjectFile == "Custom.antproject");
    CHECK(Ant::Sandbox::ResolveSandboxRunMode(3, separatedArgv).m_ProjectFile == "Other.antproject");
}

TEST_CASE("Sandbox rejects a project flag without a value", "[Sandbox][Project]")
{
    char executable[] = "AntSandbox.exe";
    char projectFlag[] = "--project";
    char smoke[] = "--smoke";
    char* terminalArgv[] = {Arg(executable), Arg(projectFlag)};
    char* optionArgv[] = {Arg(executable), Arg(projectFlag), Arg(smoke)};

    CHECK(Ant::Sandbox::ResolveSandboxRunMode(2, terminalArgv).m_ProjectFile.empty());
    CHECK(Ant::Sandbox::ResolveSandboxRunMode(3, optionArgv).m_ProjectFile.empty());
}

TEST_CASE("Sandbox installs diagnostics report writer during startup", "[Sandbox][Diagnostics]")
{
    const std::string mainSource = ReadSandboxSourceFile("Main.cpp");

    CHECK(mainSource.find("SetDiagnosticsReportHandler") != std::string::npos);
    CHECK(mainSource.find("WriteDiagnosticsReport") != std::string::npos);
    CHECK(mainSource.find("Saved/Diagnostics") != std::string::npos);
}

TEST_CASE("Sandbox composition root binds exact authoring services before borrowers", "[Sandbox][Task3F][Composition]")
{
    const std::string mainSource = ReadSandboxSourceFile("Main.cpp");

    const std::size_t registryField =
        mainSource.find("Ant::Reflection::TypeRegistry m_TypeRegistry;");
    const std::size_t catalogField =
        mainSource.find("Ant::Scene::ActorTypeCatalog m_ActorTypeCatalog;");
    const std::size_t worldField = mainSource.find("Ant::Scene::World m_World;");
    const std::size_t importerField =
        mainSource.find("Ant::Asset::AssetImporter m_AssetImporter;");
    const std::size_t assetRegistryField =
        mainSource.find("Ant::Asset::AssetRegistry m_AssetRegistry;");
    const std::size_t assetManagerField =
        mainSource.find("Ant::UniquePtr<Ant::Asset::AssetManager> m_AssetManager;");
    const std::size_t rendererField =
        mainSource.find("Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;");
    REQUIRE(registryField != std::string::npos);
    REQUIRE(catalogField != std::string::npos);
    REQUIRE(worldField != std::string::npos);
    REQUIRE(importerField != std::string::npos);
    REQUIRE(assetRegistryField != std::string::npos);
    REQUIRE(assetManagerField != std::string::npos);
    REQUIRE(rendererField != std::string::npos);
    CHECK(registryField < catalogField);
    CHECK(catalogField < worldField);
    CHECK(worldField < importerField);
    CHECK(importerField < assetRegistryField);
    CHECK(assetRegistryField < assetManagerField);
    CHECK(assetManagerField < rendererField);

    const std::size_t registryBinding =
        mainSource.find("m_World.SetTypeRegistry(&m_TypeRegistry);");
    const std::size_t catalogBinding =
        mainSource.find("m_World.SetActorTypeCatalog(&m_ActorTypeCatalog)");
    const std::size_t services = mainSource.find("services{ &m_TypeRegistry, &m_ActorTypeCatalog }");
    const std::size_t importerWiring = mainSource.find("CreateRuntimeAssetImporter(services)");
    const std::size_t extractorWiring = mainSource.find("RegisterSceneDependencyExtractor(m_AssetRegistry, services)");
    const std::size_t managerActivation =
        mainSource.find("m_AssetManager = Ant::MakeUnique<Ant::Asset::AssetManager>");
    REQUIRE(registryBinding != std::string::npos);
    REQUIRE(catalogBinding != std::string::npos);
    REQUIRE(importerWiring != std::string::npos);
    REQUIRE(managerActivation != std::string::npos);
    CHECK(registryBinding < catalogBinding);
    REQUIRE(services != std::string::npos);
    REQUIRE(extractorWiring != std::string::npos);
    CHECK(catalogBinding < services);
    CHECK(services < importerWiring);
    CHECK(services < extractorWiring);
    CHECK(importerWiring < managerActivation);
    CHECK(extractorWiring < managerActivation);
    CHECK(extractorWiring < mainSource.find("m_AssetRegistry.ScanContentRoots(m_ProjectContext)"));
    CHECK(mainSource.find("static Ant::Scene::ActorTypeCatalog") == std::string::npos);
}

TEST_CASE("Sandbox demo scene starts with the mesh inside the default camera frustum", "[Sandbox]")
{
    Ant::Scene::World world;
    Ant::Sandbox::SandboxDynamicSceneState dynamicState;
    SandboxProjectAssetFixture fixture;

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoSceneFromProjectAssets(
            world,
            dynamicState,
            fixture.m_Manager);

    REQUIRE(demoMeshAsset != nullptr);

    Ant::Scene::Actor* cameraActor = world.ResolveActor(dynamicState.m_CameraActor);
    Ant::Scene::Actor* meshActor = world.ResolveActor(dynamicState.m_MeshActor);
    REQUIRE(cameraActor != nullptr);
    REQUIRE(meshActor != nullptr);

    const auto* camera = cameraActor->GetComponent<Ant::Scene::CameraComponent>();
    const auto* staticMesh = meshActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(camera != nullptr);
    REQUIRE(staticMesh != nullptr);
    REQUIRE(staticMesh->GetLoadedStaticMeshHandle().IsValid());
    REQUIRE(staticMesh->GetStaticMeshReference().IsPersistent());
    CHECK(staticMesh->GetStaticMeshReference().GetId().ToString() ==
        "11111111-2222-3333-4444-555555555555");
    REQUIRE(staticMesh->GetMaterialReference().IsPersistent());
    CHECK(staticMesh->GetMaterialReference().GetId().ToString() ==
        "22222222-3333-4444-5555-666666666666");

    CHECK(cameraActor->GetActorLocation().Z() == Catch::Approx(Ant::Sandbox::SandboxDemoCameraZ));
    CHECK(meshActor->GetActorLocation().Z() == Catch::Approx(0.0));

    const Ant::Math::Vector3 cameraSpaceMeshOrigin =
        camera->BuildViewMatrix().TransformPoint(meshActor->GetActorLocation());

    CHECK(cameraSpaceMeshOrigin.Z() > camera->GetNearClipPlane());
}

TEST_CASE("Sandbox demo scene releases partial asset loads when a later load fails", "[Sandbox][Asset][Atomic]")
{
    SandboxProjectAssetFixture fixture;
    fixture.m_Importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest&)
        {
            return Ant::Asset::AssetImportResult{
                .m_ErrorMessage = "injected material import failure",
            };
        });
    Ant::Scene::World world;
    Ant::Sandbox::SandboxDynamicSceneState dynamicState;

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoSceneFromProjectAssets(
            world,
            dynamicState,
            fixture.m_Manager);

    CHECK(demoMeshAsset == nullptr);
    CHECK(fixture.m_Manager.GetLoadedCount() == 0);
    CHECK(fixture.m_Manager.GetPathCacheEntryCountForTesting() == 0);
    CHECK(fixture.m_Manager.GetIdCacheEntryCountForTesting() == 0);
    CHECK(world.GetActorCount() == 0);
}

TEST_CASE("Sandbox imports validated scene bytes with persistent legacy identities", "[Sandbox][Asset][Scene]")
{
    SandboxProjectAssetFixture fixture;
    const auto* data = fixture.m_Registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Scenes/Startup.antscene").GetValue());
    REQUIRE(data != nullptr);
    const auto loaded = fixture.m_Manager.Load(data->m_Path);
    REQUIRE(loaded.IsValid());
    const auto diskDocument = fixture.m_Manager.ResolveSceneDocument(loaded.m_Handle);
    REQUIRE(diskDocument != nullptr);
    REQUIRE(diskDocument->m_Actors.size() == 1);
    CHECK(diskDocument->m_Actors[0].m_Label == "Triangle");

    constexpr std::string_view legacy =
        "AntScene 0\n"
        "Actor 41 type=Actor label=\"LegacyActor\"\n"
        "  Component 99 type=MeshComponent\n"
        "    BaseColor = Color(0.25, 0.5, 0.75, 1)\n";
    const auto fromBytes = fixture.m_Importer.Import(*data, SceneBytes(legacy));
    REQUIRE(fromBytes.IsValid());
    REQUIRE(fromBytes.m_LoadedAsset.m_SceneDocument != nullptr);
    const auto& document = *fromBytes.m_LoadedAsset.m_SceneDocument;
    CHECK(document.m_FileVersion == 2);
    CHECK(document.m_bMigratedFromLegacy);
    CHECK(document.m_bRequiresV2Save);
    CHECK(document.m_SceneId == diskDocument->m_SceneId);
    REQUIRE(document.m_Actors.size() == 1);
    const auto& actor = document.m_Actors[0];
    CHECK(actor.m_Label == "LegacyActor");
    CHECK(actor.m_Id != diskDocument->m_Actors[0].m_Id);
    REQUIRE(actor.m_Components.size() == 1);
    const auto& component = actor.m_Components[0];
    CHECK(component.m_TypeName == "StaticMeshComponent");
    CHECK(component.m_OwnerId == actor.m_Id);
    CHECK(actor.m_RootComponentId == component.m_Id);
    const auto color = std::find_if(component.m_Properties.begin(), component.m_Properties.end(),
        [](const auto& property) { return property.m_Name == "MaterialBaseColor"; });
    REQUIRE(color != component.m_Properties.end());
    CHECK(color->m_Value.AsLinearColor().R() == 0.25f);
    CHECK(color->m_Value.AsLinearColor().G() == 0.5f);
    CHECK(color->m_Value.AsLinearColor().B() == 0.75f);

    const auto repeated = fixture.m_Importer.Import(*data, SceneBytes(legacy));
    REQUIRE(repeated.IsValid());
    const auto& repeatedActor = repeated.m_LoadedAsset.m_SceneDocument->m_Actors.front();
    CHECK(repeatedActor.m_Id == actor.m_Id);
    CHECK(repeatedActor.m_Components.front().m_Id == component.m_Id);

    auto migrated = Ant::Serialization::PrepareSceneAssetDocument(SceneBytes(legacy), data->m_Id, fixture.Services());
    REQUIRE(migrated.HasValue());
    auto written = Ant::Serialization::WriteSceneDocument(migrated.GetValue());
    REQUIRE(written.HasValue());
    auto reopened = Ant::Serialization::PrepareSceneAssetDocument(
        SceneBytes(written.GetValue()), data->m_Id, fixture.Services());
    REQUIRE(reopened.HasValue());
    CHECK_FALSE(reopened.GetValue().GetDocument().m_bMigratedFromLegacy);
    auto staging = Ant::Serialization::InstantiateSceneDocument(std::move(reopened.GetValue()), fixture.Services());
    REQUIRE(staging.HasValue());
    REQUIRE(Ant::Serialization::ValidateResolvedStagingScene(staging.GetValue(), fixture.Services()).HasValue());
    CHECK(fixture.m_Manager.Release(loaded.m_Handle));
}

TEST_CASE("Sandbox rejects failed validation and missing migration identity without publishing", "[Sandbox][Asset][Scene]")
{
    SandboxProjectAssetFixture fixture;
    const auto* data = fixture.m_Registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Scenes/Startup.antscene").GetValue());
    REQUIRE(data != nullptr);
    const auto invalid = fixture.m_Importer.Import(*data, SceneBytes(""));
    CHECK_FALSE(invalid.IsValid());
    CHECK(invalid.m_LoadedAsset.m_SceneDocument == nullptr);
    Ant::Asset::AssetData transient = *data;
    transient.m_Id = {};
    const auto noIdentity = fixture.m_Importer.Import(transient, SceneBytes("AntScene 1\n"));
    REQUIRE_FALSE(noIdentity.IsValid());
    CHECK(noIdentity.m_ErrorMessage.find("persistent") != std::string::npos);
    CHECK(noIdentity.m_LoadedAsset.m_SceneDocument == nullptr);
}

TEST_CASE("Scene content updates publish the new snapshot and dependencies on the original handle",
    "[Sandbox][Asset][Scene][Publication]")
{
    using namespace Ant::Asset;
    SandboxProjectAssetFixture fixture;
    const auto path = AssetPath::Parse("asset://Game/Scenes/Startup.antscene").GetValue();
    const auto cached = fixture.m_Manager.Load(path);
    REQUIRE(cached.IsValid());
    const auto initial = fixture.m_Manager.ResolveSceneDocument(cached.m_Handle);
    REQUIRE(initial != nullptr);
    const auto reference = fixture.m_Manager.GetAssetReference(cached.m_Handle);
    const auto oldDependencies = fixture.m_Registry.GetDependencies(path);
    REQUIRE(oldDependencies.size() == 2);
    constexpr std::string_view updated =
        "AntScene 1\n"
        "Actor 1 type=Actor label=\"Updated\"\n"
        "  Component 2 type=StaticMeshComponent\n"
        "    StaticMesh = asset://Game/Meshes/Triangle.antmesh\n";
    const AssetAcquisitionBatchRequest request{ reference, SceneBytes(updated), &fixture.m_Ledger };

    auto discarded = fixture.m_Manager.PrepareSceneContentUpdate(fixture.m_Registry, request);
    REQUIRE(discarded.HasValue());
    REQUIRE(discarded.GetValue().GetPreparedScene() != nullptr);
    REQUIRE(discarded.GetValue().GetPreparedScene()->m_Handle == cached.m_Handle);
    discarded.GetValue().Abort();
    CHECK(fixture.m_Manager.ResolveSceneDocument(cached.m_Handle).Get() == initial.Get());
    CHECK(fixture.m_Registry.GetDependencies(path) == oldDependencies);
    CHECK(fixture.m_Manager.GetReferenceCountForTesting(cached.m_Handle) == 1);

    auto update = fixture.m_Manager.PrepareSceneContentUpdate(fixture.m_Registry, request);
    REQUIRE(update.HasValue());
    REQUIRE(update.GetValue().GetPreparedDependencies().size() == 1);
    auto permit = fixture.m_Manager.AcquirePreparedAcquisitionCommitPermit(std::move(update.GetValue()));
    REQUIRE(permit.IsValid());
    permit.m_Permit.PublishLedgerReplacementAtCommitHook(fixture.m_Ledger);
    permit.m_Permit.CompleteAfterActivation();
    const auto current = fixture.m_Manager.ResolveSceneDocument(cached.m_Handle);
    REQUIRE(current != nullptr);
    REQUIRE(current->m_Actors.size() == 1);
    CHECK(current->m_Actors[0].m_Label == "Updated");
    CHECK(initial->m_Actors[0].m_Label == "Triangle");
    REQUIRE(fixture.m_Ledger.GetDependencies().size() == 1);
    CHECK(fixture.m_Ledger.GetDependencies()[0].m_Reference.IsPersistent());
    REQUIRE(fixture.m_Registry.GetDependencies(path).size() == 1);
    CHECK(fixture.m_Registry.GetDependencies(path)[0].GetAssetPath().ToString() ==
        "asset://Game/Meshes/Triangle.antmesh");

    auto removed = fixture.m_Manager.PrepareSceneContentUpdate(fixture.m_Registry,
        { reference, SceneBytes("AntScene 1\nActor 1 type=Actor label=\"Reloaded\"\n"), &fixture.m_Ledger });
    REQUIRE(removed.HasValue());
    auto reload = fixture.m_Manager.AcquirePreparedAcquisitionCommitPermit(std::move(removed.GetValue()));
    REQUIRE(reload.IsValid());
    reload.m_Permit.PublishLedgerReplacementAtCommitHook(fixture.m_Ledger);
    reload.m_Permit.CompleteAfterActivation();
    fixture.m_Manager.DrainDeferredRetiredReleases();
    CHECK(fixture.m_Manager.GetLoadedCount() == 1);
    CHECK(fixture.m_Manager.GetReferenceCountForTesting(cached.m_Handle) == 2);
    CHECK(fixture.m_Manager.ResolveSceneDocument(cached.m_Handle)->m_Actors[0].m_Label == "Reloaded");
    CHECK(fixture.m_Registry.GetDependencies(path).empty());
    CHECK(fixture.m_Manager.Release(cached.m_Handle));
}

TEST_CASE("Additive scene publication adopts the registry entry and root ledger together",
    "[Sandbox][Asset][Scene][Publication]")
{
    using namespace Ant::Asset;
    SandboxProjectAssetFixture fixture;
    constexpr std::string_view content = R"({"FileVersion":2,"SceneId":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Actors":[],"ComponentOrder":[]})";
    AssetData entry;
    entry.m_Id = AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee").GetValue();
    entry.m_Type = AssetType::Scene;
    entry.m_Path = AssetPath::Parse("asset://Game/Scenes/Fork.antscene").GetValue();
    entry.m_SourceFile = "Fork.antscene";
    const AssetReference reference = AssetReference::FromIdAndPath(entry.m_Id, entry.m_Path, entry.m_Type);
    const AssetAcquisitionBatchRequest batch{ .m_Scene = reference, .m_CurrentLedger = &fixture.m_Ledger };
    const auto oldRevision = fixture.m_Registry.GetRevision();

    for (bool publish : { false, true })
    {
        auto candidate = fixture.m_Registry.PrepareAdditivePublication(entry, SceneBytes(content));
        REQUIRE(candidate.HasValue());
        auto rebind = fixture.m_Manager.PrepareCompatibleRebind(candidate.GetValue(), { &batch });
        REQUIRE(rebind.HasValue());
        REQUIRE(rebind.GetValue().GetPreparedScene() != nullptr);
        const auto handle = rebind.GetValue().GetPreparedScene()->m_Handle;
        CHECK_FALSE(fixture.m_Manager.IsLoaded(handle));
        CHECK(fixture.m_Registry.FindById(entry.m_Id) == nullptr);
        auto permit = fixture.m_Manager.AcquirePreparedRebindCommitPermit(fixture.m_Registry,
            std::move(candidate.GetValue()), std::move(rebind.GetValue()));
        REQUIRE(permit.IsValid());
        REQUIRE(permit.m_Permit.HasLedgerReplacement());
        if (!publish)
        {
            permit.m_Permit.AbortBeforePublication();
            CHECK(fixture.m_Ledger.IsEmpty());
            CHECK(fixture.m_Registry.GetRevision() == oldRevision);
            CHECK(fixture.m_Manager.GetLoadedCount() == 0);
            continue;
        }
        permit.m_Permit.PublishLedgerReplacementAtCommitHook(fixture.m_Ledger);
        permit.m_Permit.CompleteAfterActivation();
        REQUIRE(fixture.m_Registry.FindById(entry.m_Id) != nullptr);
        REQUIRE(fixture.m_Ledger.GetScene() != nullptr);
        CHECK(fixture.m_Ledger.GetScene()->m_Handle == handle);
        REQUIRE(fixture.m_Manager.ResolveSceneDocument(handle) != nullptr);
        CHECK(fixture.m_Manager.ResolveSceneDocument(handle)->m_SceneId == entry.m_Id.m_Guid);
        CHECK(fixture.m_Manager.FindLoadedHandle(entry.m_Path) == handle);
    }
}

TEST_CASE("Registry reads embedded v2 identity and ignores obsolete sidecar dependencies",
    "[Sandbox][Asset][Scene][Registry]")
{
    using namespace Ant::Asset;
    SandboxProjectAssetFixture fixture;
    SceneScanDirectory directory;
    const auto& root = directory.m_Path;
    const auto sceneId = AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee").GetValue();
    const auto sidecarId = AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-ffffffffffff").GetValue();
    {
        std::ofstream scene(root / "Embedded.antscene");
        REQUIRE(scene);
        scene << R"({"FileVersion":2,"SceneId":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Actors":[],"ComponentOrder":[]})";
    }
    AssetRegistry registry;
    REQUIRE(Ant::Serialization::RegisterSceneDependencyExtractor(registry, fixture.Services()).IsRegistered());
    const std::vector<AssetContentRoot> roots{ { .m_Name = "Game", .m_Path = root } };
    REQUIRE(registry.ScanContentRoots("Embedded", roots).m_bPublished);
    REQUIRE(registry.FindById(sceneId) != nullptr);
    CHECK_FALSE(registry.FindById(sceneId)->m_bHasPersistentMetadata);
    CHECK(registry.GetDiagnostics().empty());
    {
        std::ofstream sidecar(root / "Embedded.antmeta");
        REQUIRE(sidecar);
        sidecar << R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-ffffffffffff","Type":"Scene","Dependencies":7})";
    }
    REQUIRE(registry.ScanContentRoots("Embedded", roots).m_bPublished);
    CHECK(registry.FindById(sceneId) == nullptr);
    REQUIRE(registry.FindById(sidecarId) != nullptr);
    CHECK(registry.FindById(sidecarId)->m_bHasPersistentMetadata);
    CHECK(registry.FindById(sidecarId)->m_Dependencies.empty());
}

TEST_CASE("A corrupt scene reports its source error while another project scene remains loadable",
    "[Sandbox][Asset][Scene][Registry][CorruptScene]")
{
    using namespace Ant::Asset;
    SceneScanDirectory directory;
    SandboxProjectAssetFixture fixture;
    constexpr std::string_view goodText =
        R"({"FileVersion":2,"SceneId":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Actors":[],"ComponentOrder":[]})";
    constexpr std::string_view repairedText =
        R"({"FileVersion":2,"SceneId":"bbbbbbbb-cccc-dddd-eeee-ffffffffffff","Actors":[],"ComponentOrder":[]})";
    directory.Write("Demo.antproject",
        R"({"FileVersion":1,"Name":"MixedScenes","ContentRoots":[{"Name":"Game","Path":"."}]})");
    directory.Write("Good.antscene", goodText);
    directory.Write("Other.antscene", repairedText);
    directory.Write("Other.antmeta",
        R"({"FileVersion":1,"Type":"Scene","Id":"aaaaaaaa-bbbb-cccc-dddd-ffffffffffff"})");
    const auto project = Ant::Project::ProjectContext::Open(directory.m_Path / "Demo.antproject");
    REQUIRE(project.IsValid());
    REQUIRE(fixture.m_Registry.ScanContentRoots(project.m_Context).m_bPublished);
    fixture.m_Manager.Reset(fixture.m_Registry, fixture.m_Importer);
    const auto goodPath = AssetPath::Parse("asset://Game/Good.antscene").GetValue();
    const auto otherPath = AssetPath::Parse("asset://Game/Other.antscene").GetValue();
    const auto otherId = AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-ffffffffffff").GetValue();
    const auto cached = fixture.m_Manager.Load(otherPath);
    REQUIRE(cached.IsValid());

    directory.Write("Other.antscene", "{\"FileVersion\":2,\"Actors\":[");
    AssetRegistry fresh;
    REQUIRE(Ant::Serialization::RegisterSceneDependencyExtractor(fresh, fixture.Services()).IsRegistered());
    const auto initialScan = fresh.ScanContentRoots(project.m_Context);
    REQUIRE(initialScan.m_bPublished);
    REQUIRE(initialScan.m_Diagnostics.size() == 1);
    REQUIRE(fresh.FindById(otherId) != nullptr);
    const auto& error = initialScan.m_Diagnostics.front();
    CHECK(error.m_Severity == AssetDiagnosticSeverity::Error);
    CHECK(error.m_AssetPath == otherPath);
    CHECK(error.m_SourceFile == directory.m_Path / "Other.antscene");
    CHECK(error.m_Message == fresh.FindById(otherId)->m_SourceContentError);
    REQUIRE_FALSE(error.m_Message.empty());
    AssetManager freshManager(fresh, fixture.m_Importer);
    const auto good = freshManager.Load(goodPath);
    REQUIRE(good.IsValid());
    const auto goodSnapshot = freshManager.ResolveSceneDocument(good.m_Handle);
    REQUIRE(goodSnapshot != nullptr);
    CHECK_FALSE(freshManager.Load(otherPath).IsValid());
    CHECK(freshManager.GetLoadedCount() == 1);
    CHECK(freshManager.ResolveSceneDocument(good.m_Handle).Get() == goodSnapshot.Get());
    CHECK(freshManager.Release(good.m_Handle));

    auto scanned = fixture.m_Registry.PrepareContentRoots("MixedScenes", { { "Game", directory.m_Path } });
    REQUIRE(scanned.HasValue());
    auto rebind = fixture.m_Manager.PrepareCompatibleRebind(scanned.GetValue());
    REQUIRE(rebind.HasValue());
    auto rebound = fixture.m_Manager.AcquirePreparedRebindCommitPermit(fixture.m_Registry,
        std::move(scanned.GetValue()), std::move(rebind.GetValue()));
    REQUIRE(rebound.IsValid());
    rebound.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
    rebound.m_Permit.CompleteAfterActivation();
    CHECK_FALSE(fixture.m_Manager.Load(otherPath).IsValid());
    CHECK(fixture.m_Manager.GetReferenceCountForTesting(cached.m_Handle) == 1);
    const auto other = fixture.m_Manager.GetAssetReference(cached.m_Handle);
    auto stillBroken = fixture.m_Manager.PrepareSceneContentUpdate(fixture.m_Registry,
        { other, SceneBytes("not a scene"), &fixture.m_Ledger });
    CHECK_FALSE(stillBroken.HasValue());
    CHECK(fixture.m_Ledger.IsEmpty());
    REQUIRE(fixture.m_Registry.GetDiagnostics().size() == 1);
    directory.Write("Other.antscene", repairedText);
    auto repaired = fixture.m_Manager.PrepareSceneContentUpdate(fixture.m_Registry,
        { other, SceneBytes(repairedText), &fixture.m_Ledger });
    REQUIRE(repaired.HasValue());
    auto publish = fixture.m_Manager.AcquirePreparedAcquisitionCommitPermit(std::move(repaired.GetValue()));
    REQUIRE(publish.IsValid());
    publish.m_Permit.PublishLedgerReplacementAtCommitHook(fixture.m_Ledger);
    publish.m_Permit.CompleteAfterActivation();
    CHECK(fixture.m_Registry.GetDiagnostics().empty());
    CHECK(fixture.m_Registry.FindById(otherId)->m_SourceContentError.empty());
    const auto available = fixture.m_Manager.Load(otherPath);
    REQUIRE(available.IsValid());
    CHECK(available.m_Handle == cached.m_Handle);
    CHECK(fixture.m_Manager.Release(available.m_Handle));
    CHECK(fixture.m_Manager.Release(cached.m_Handle));
}

TEST_CASE("Sample project triangle mesh carries visible demo render data", "[Sandbox][M9]")
{
    SandboxProjectAssetFixture fixture;
    const Ant::Asset::AssetPath meshPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();

    const Ant::Asset::AssetLoadResult loadResult = fixture.m_Manager.Load(meshPath);
    REQUIRE(loadResult.IsValid());
    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> mesh =
        fixture.m_Manager.ResolveStaticMesh(loadResult.m_Handle);
    REQUIRE(mesh != nullptr);

    REQUIRE(mesh->GetVertices().size() == 3);
    CHECK(mesh->GetVertices()[0].m_Position.IsNearlyEqual(Ant::Math::Vector3(-0.25, -0.82, 0.0)));
    CHECK(mesh->GetVertices()[1].m_Position.IsNearlyEqual(Ant::Math::Vector3(0.25, -0.82, 0.0)));
    CHECK(mesh->GetVertices()[2].m_Position.IsNearlyEqual(Ant::Math::Vector3(0.0, -0.38, 0.0)));
    CHECK(mesh->GetIndices() == std::vector<std::uint32_t>{ 2u, 1u, 0u });
    CHECK(mesh->GetVertices()[0].m_UV.IsNearlyEqual(Ant::Math::Vector2(0.0, 1.0)));
    CHECK(mesh->GetVertices()[1].m_UV.IsNearlyEqual(Ant::Math::Vector2(1.0, 1.0)));
    CHECK(mesh->GetVertices()[2].m_UV.IsNearlyEqual(Ant::Math::Vector2(0.5, 0.0)));
    CHECK(mesh->GetVertices()[0].m_Normal.IsNearlyEqual(Ant::Math::Vector3::ForwardVector()));
    CHECK(mesh->GetVertices()[1].m_Normal.IsNearlyEqual(Ant::Math::Vector3::ForwardVector()));
    CHECK(mesh->GetVertices()[2].m_Normal.IsNearlyEqual(Ant::Math::Vector3::ForwardVector()));
}

TEST_CASE("Sandbox demo scene contains depth-separated material variants", "[Sandbox]")
{
    Ant::Scene::World world;
    Ant::Sandbox::SandboxDynamicSceneState dynamicState;
    SandboxProjectAssetFixture fixture;

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoSceneFromProjectAssets(
            world,
            dynamicState,
            fixture.m_Manager);

    REQUIRE(demoMeshAsset != nullptr);
    REQUIRE(dynamicState.m_MeshActor.IsValid());
    REQUIRE(dynamicState.m_BackMeshActor.IsValid());

    int staticMeshComponentCount = 0;
    int materialAssetCount = 0;
    int texturedMaterialCount = 0;
    int directionalLightCount = 0;
    bool bSawFrontDepth = false;
    bool bSawBackDepth = false;

    world.ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            if (const auto* staticMesh = actor.GetComponent<Ant::Scene::StaticMeshComponent>())
            {
                ++staticMeshComponentCount;
                if (staticMesh->GetLoadedMaterialHandle().IsValid())
                {
                    ++materialAssetCount;
                    if (Ant::SharedPtr<Ant::Asset::MaterialAsset> material =
                            fixture.m_Manager.ResolveMaterial(staticMesh->GetLoadedMaterialHandle()))
                    {
                        if (material->GetLoadedAlbedoTextureHandle().IsValid())
                        {
                            ++texturedMaterialCount;
                            Ant::SharedPtr<Ant::Asset::TextureAsset> texture =
                                fixture.m_Manager.ResolveTexture(
                                    material->GetLoadedAlbedoTextureHandle());
                            REQUIRE(texture != nullptr);
                            CHECK(texture->GetWidth() == 2u);
                            CHECK(texture->GetFormat() ==
                                Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm);
                        }
                    }
                }
                bSawFrontDepth = bSawFrontDepth || actor.GetActorLocation().Z() == Catch::Approx(0.0);
                bSawBackDepth = bSawBackDepth || actor.GetActorLocation().Z() > 0.3;
            }
            if (actor.GetComponent<Ant::Scene::DirectionalLightComponent>() != nullptr)
            {
                ++directionalLightCount;
            }
        });

    CHECK(staticMeshComponentCount >= 2);
    CHECK(materialAssetCount == 1);
    CHECK(texturedMaterialCount == 1);
    CHECK(directionalLightCount == 1);
    CHECK(bSawFrontDepth);
    CHECK(bSawBackDepth);
}

TEST_CASE("Sandbox debug UI path keeps the textured material enabled", "[Sandbox]")
{
    const std::string mainSource = ReadSandboxSourceFile("Main.cpp");
    Ant::Scene::World world;
    Ant::Sandbox::SandboxDynamicSceneState dynamicState;
    SandboxProjectAssetFixture fixture;

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoSceneFromProjectAssets(
            world,
            dynamicState,
            fixture.m_Manager);

    REQUIRE(demoMeshAsset != nullptr);
    CHECK(mainSource.find("!m_bEnableDebugUI") == std::string::npos);

    int materialAssetCount = 0;
    int texturedMaterialCount = 0;
    world.ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            if (const auto* staticMesh = actor.GetComponent<Ant::Scene::StaticMeshComponent>())
            {
                if (staticMesh->GetLoadedMaterialHandle().IsValid())
                {
                    ++materialAssetCount;
                    if (Ant::SharedPtr<Ant::Asset::MaterialAsset> material =
                            fixture.m_Manager.ResolveMaterial(staticMesh->GetLoadedMaterialHandle());
                        material != nullptr && material->GetLoadedAlbedoTextureHandle().IsValid())
                    {
                        ++texturedMaterialCount;
                    }
                }
            }
        });

    CHECK(materialAssetCount == 1);
    CHECK(texturedMaterialCount == 1);
}

TEST_CASE("Sandbox dynamic scene tick moves stored camera and mesh actors", "[Sandbox]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("Camera");
    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("Mesh");
    Ant::Scene::Actor* cameraActor = world.ResolveActor(cameraHandle);
    Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle);
    REQUIRE(cameraActor != nullptr);
    REQUIRE(meshActor != nullptr);

    Ant::Scene::CameraComponent& camera = cameraActor->AddComponent<Ant::Scene::CameraComponent>();
    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    cameraActor->SetRootComponent(&camera);
    meshActor->SetRootComponent(&staticMesh);

    Ant::Sandbox::SandboxDynamicSceneState dynamicState{
        .m_CameraActor = cameraHandle,
        .m_MeshActor = meshHandle,
    };
    const std::uint64_t cameraRevision = camera.GetTransformRevision();
    const std::uint64_t meshRevision = staticMesh.GetTransformRevision();

    Ant::Sandbox::TickSandboxDynamicScene(world, dynamicState, 1.0 / 60.0);
    const Ant::Math::Vector3 firstMeshLocation = meshActor->GetActorLocation();

    CHECK(dynamicState.m_FrameIndex == 1u);
    CHECK(camera.GetTransformRevision() > cameraRevision);
    CHECK(staticMesh.GetTransformRevision() > meshRevision);
    CHECK_FALSE(cameraActor->GetActorLocation().IsNearlyZero());
    CHECK_FALSE(firstMeshLocation.IsNearlyZero());

    Ant::Sandbox::TickSandboxDynamicScene(world, dynamicState, 1.0 / 60.0);

    CHECK(dynamicState.m_FrameIndex == 2u);
    CHECK_FALSE(meshActor->GetActorLocation().IsNearlyEqual(firstMeshLocation));
}

TEST_CASE("Sandbox dynamic scene uses accumulated time for smooth movement", "[Sandbox]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("Mesh");
    Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle);
    REQUIRE(meshActor != nullptr);

    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    meshActor->SetRootComponent(&staticMesh);

    Ant::Sandbox::SandboxDynamicSceneState dynamicState{
        .m_MeshActor = meshHandle,
    };

    Ant::Sandbox::TickSandboxDynamicScene(world, dynamicState, 1.0 / 60.0);
    const double firstX = meshActor->GetActorLocation().X();

    Ant::Sandbox::TickSandboxDynamicScene(world, dynamicState, 1.0 / 1000.0);
    const double secondX = meshActor->GetActorLocation().X();

    CHECK(secondX > firstX);
    CHECK((secondX - firstX) == Catch::Approx(0.25 / 1000.0));
}
