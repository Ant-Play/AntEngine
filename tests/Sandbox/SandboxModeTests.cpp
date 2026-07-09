#include <Actor.h>
#include <CameraComponent.h>
#include <DirectionalLightComponent.h>
#include <MaterialAsset.h>
#include <SandboxDemoScene.h>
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

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoScene(world, dynamicState);

    REQUIRE(demoMeshAsset != nullptr);

    Ant::Scene::Actor* cameraActor = world.ResolveActor(dynamicState.m_CameraActor);
    Ant::Scene::Actor* meshActor = world.ResolveActor(dynamicState.m_MeshActor);
    REQUIRE(cameraActor != nullptr);
    REQUIRE(meshActor != nullptr);

    const auto* camera = cameraActor->GetComponent<Ant::Scene::CameraComponent>();
    const auto* staticMesh = meshActor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(camera != nullptr);
    REQUIRE(staticMesh != nullptr);
    REQUIRE(staticMesh->HasStaticMesh());

    CHECK(cameraActor->GetActorLocation().Z() == Catch::Approx(Ant::Sandbox::SandboxDemoCameraZ));
    CHECK(meshActor->GetActorLocation().Z() == Catch::Approx(0.0));

    const Ant::Math::Vector3 cameraSpaceMeshOrigin =
        camera->BuildViewMatrix().TransformPoint(meshActor->GetActorLocation());

    CHECK(cameraSpaceMeshOrigin.Z() > camera->GetNearClipPlane());
}

TEST_CASE("Sandbox demo scene contains depth-separated material variants", "[Sandbox]")
{
    Ant::Scene::World world;
    Ant::Sandbox::SandboxDynamicSceneState dynamicState;

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoScene(world, dynamicState);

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
                if (Ant::SharedPtr<const Ant::Asset::MaterialAsset> material =
                        staticMesh->GetMaterial())
                {
                    ++materialAssetCount;
                    if (material->GetAlbedoTexture() != nullptr)
                    {
                        ++texturedMaterialCount;
                        CHECK(material->GetAlbedoTexture()->GetWidth() == 2u);
                        CHECK(material->GetAlbedoTexture()->GetFormat() ==
                            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm);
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
    CHECK(materialAssetCount >= 2);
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

    const Ant::SharedPtr<Ant::Asset::StaticMeshAsset> demoMeshAsset =
        Ant::Sandbox::BuildSandboxDemoScene(world, dynamicState);

    REQUIRE(demoMeshAsset != nullptr);
    CHECK(mainSource.find("!m_bEnableDebugUI") == std::string::npos);

    int materialAssetCount = 0;
    int texturedMaterialCount = 0;
    world.ForEachActor(
        [&](const Ant::Scene::Actor& actor)
        {
            if (const auto* staticMesh = actor.GetComponent<Ant::Scene::StaticMeshComponent>())
            {
                if (Ant::SharedPtr<const Ant::Asset::MaterialAsset> material =
                        staticMesh->GetMaterial())
                {
                    ++materialAssetCount;
                    if (material->GetAlbedoTexture() != nullptr)
                    {
                        ++texturedMaterialCount;
                    }
                }
            }
        });

    CHECK(materialAssetCount >= 2);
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
