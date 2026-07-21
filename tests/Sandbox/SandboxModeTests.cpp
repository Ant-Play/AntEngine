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
#include <SandboxAssetImporter.h>
#include <SandboxRunMode.h>
#include <SandboxDynamicScene.h>
#include <StaticMeshComponent.h>
#include <TextureAsset.h>
#include <World.h>
#include <RHIDevice.h>

#include <catch_amalgamated.hpp>

#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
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

    Ant::Asset::AssetImporter CreateSandboxTestAssetImporter()
    {
        Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
        importer.Register(
            Ant::Asset::AssetType::Material,
            ".antmat",
            [](const Ant::Asset::AssetImportRequest& request)
            {
                Ant::Asset::LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = Ant::Asset::AssetType::Material;
                loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                    Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                    Ant::Asset::AssetReference("asset://Game/Textures/Checker.anttex"),
                    Ant::Asset::AssetHandle{},
                    request.m_Data.m_DisplayName);
                return Ant::Asset::AssetImportResult{
                    .m_bSuccess = true,
                    .m_LoadedAsset = std::move(loaded),
                };
            });
        return importer;
    }

    struct SandboxProjectAssetFixture
    {
        SandboxProjectAssetFixture()
            : m_Importer(CreateSandboxTestAssetImporter())
            , m_Manager(m_Registry, m_Importer)
        {
            Ant::Project::ProjectContextOpenResult projectResult =
                Ant::Project::ProjectContext::Open(ANT_DEFAULT_PROJECT_FILE);
            REQUIRE(projectResult.IsValid());
            m_Context = std::move(projectResult.m_Context);
            m_Registry.ScanContentRoots(m_Context);
            m_Manager.Reset(m_Registry, m_Importer);
        }

        Ant::Project::ProjectContext m_Context;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::Asset::AssetImporter m_Importer;
        Ant::Asset::AssetManager m_Manager;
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

TEST_CASE("Sandbox scene imports retain the exact parsed document", "[Sandbox][Asset][Scene][M9]")
{
    Ant::Serialization::SceneLoadResult loadResult;
    loadResult.m_bPublished = true;
    loadResult.m_Document.m_Version = 0;
    Ant::Serialization::SceneActorRecord actor;
    actor.m_Id = Ant::Serialization::SceneObjectId(41);
    actor.m_TypeName = "Actor";
    actor.m_Label = "LegacyActor";
    Ant::Serialization::SceneComponentRecord component;
    component.m_Id = Ant::Serialization::SceneObjectId(99);
    component.m_TypeName = "StaticMeshComponent";
    component.m_Properties.push_back(Ant::Serialization::ScenePropertyRecord{
        .m_Name = "MeshComponent.BaseColor",
        .m_Value = Ant::Reflection::PropertyValue::FromString("0.1,0.2,0.3,1.0"),
    });
    actor.m_Components.push_back(std::move(component));
    loadResult.m_Document.m_Actors.push_back(std::move(actor));

    Ant::Asset::AssetData data;
    data.m_Path = Ant::Asset::AssetPath::Parse(
        "asset://Game/Scenes/Legacy.antscene").GetValue();
    data.m_Type = Ant::Asset::AssetType::Scene;
    const Ant::Asset::AssetImportResult result =
        Ant::Sandbox::MakeSandboxSceneImportResult(data, std::move(loadResult));

    REQUIRE(result.IsValid());
    REQUIRE(result.m_LoadedAsset.m_SceneDocument != nullptr);
    const Ant::Serialization::SceneDocument& document =
        *result.m_LoadedAsset.m_SceneDocument;
    CHECK(document.m_Version == 0);
    REQUIRE(document.m_Actors.size() == 1);
    CHECK(document.m_Actors[0].m_Id == Ant::Serialization::SceneObjectId(41));
    CHECK(document.m_Actors[0].m_Label == "LegacyActor");
    REQUIRE(document.m_Actors[0].m_Components.size() == 1);
    CHECK(document.m_Actors[0].m_Components[0].m_Id ==
        Ant::Serialization::SceneObjectId(99));
    CHECK(document.m_Actors[0].m_Components[0].m_Properties.size() == 1);
    CHECK(document.m_Actors[0].m_Components[0].m_Properties[0].m_Name ==
        "MeshComponent.BaseColor");
}

TEST_CASE("Sandbox rejects an unpublished scene result without relying on diagnostics", "[Sandbox][Asset][Scene][M9]")
{
    Ant::Serialization::SceneLoadResult loadResult;
    CHECK_FALSE(loadResult.m_Diagnostics.HasErrors());

    Ant::Asset::AssetData data;
    data.m_Path = Ant::Asset::AssetPath::Parse(
        "asset://Game/Scenes/Rejected.antscene").GetValue();
    data.m_Type = Ant::Asset::AssetType::Scene;

    const Ant::Asset::AssetImportResult result =
        Ant::Sandbox::MakeSandboxSceneImportResult(data, std::move(loadResult));
    CHECK_FALSE(result.IsValid());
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
