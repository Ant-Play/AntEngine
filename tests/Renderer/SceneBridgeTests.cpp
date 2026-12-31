#include "Actor.h"
#include "CameraComponent.h"
#include "MaterialAsset.h"
#include "NullRHI.h"
#include "RHIBackend.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"
#include <catch_amalgamated.hpp>

namespace
{
    class BridgeMesh final : public Ant::Asset::IRenderAssetResolver
    {
      public:
        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> ResolveStaticMesh(
            Ant::Asset::AssetHandle h) const noexcept override
        {
            return h == Ant::Asset::AssetHandle(0, 1) ? payload : nullptr;
        }
        Ant::SharedPtr<Ant::Asset::MaterialAsset> ResolveMaterial(
            Ant::Asset::AssetHandle) const noexcept override
        {
            return {};
        }
        Ant::SharedPtr<Ant::Asset::TextureAsset> ResolveTexture(
            Ant::Asset::AssetHandle) const noexcept override
        {
            return {};
        }
        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1;
        }
        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> payload =
            Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
                std::vector<Ant::Asset::StaticMeshVertex>{
                    {{-.2, -.2, 0}}, {{.2, -.2, 0}}, {{0, .2, 0}}},
                std::vector<std::uint32_t>{0, 1, 2});
    };
} // namespace

TEST_CASE("Viewport isolation resyncs selected actors without mutating the runtime world",
          "[Renderer][Visibility][Editor]")
{
    using namespace Ant;
    NullRHI::RegisterNullBackend();
    auto device=RHI::CreateDevice({.m_Backend=RHI::RHIBackendType::Null});
    REQUIRE(device);
    Scene::World world;
    BridgeMesh assets;
    Render::SceneRenderer view;
    view.SetAssetManager(&assets);
    const auto id=world.SpawnActor("Box");
    auto& part=world.ResolveActor(id)->AddComponent<Scene::StaticMeshComponent>();
    part.SetRelativeLocation({0,0,4});
    part.SetLoadedStaticMeshHandle({0,1});
    const auto revision=world.GetMutationRevision();
    REQUIRE(view.Build(*device,world));
    Render::VisiblePrimitiveList listed;
    const auto projection=Math::Matrix4x4::OrthographicLH(2,2,1,10);
    view.QueryVisibility(projection,listed);
    REQUIRE(listed.m_Ids.size()==1);
    view.SetEditorHiddenActors(std::span(&id,1));
    REQUIRE(view.SyncWorld(*device,world));
    view.QueryVisibility(projection,listed);
    CHECK(listed.m_Ids.empty());
    CHECK(world.GetMutationRevision()==revision);
    CHECK(part.IsActive());
    view.SetEditorHiddenActors({});
    REQUIRE(view.SyncWorld(*device,world));
    view.QueryVisibility(projection,listed);
    CHECK(listed.m_Ids.size()==1);
    CHECK(world.GetMutationRevision()==revision);
    CHECK_FALSE(view.GetLastSyncStats().m_FullScan);
}

TEST_CASE("Transient poses drive mesh bounds through attachment chains and revert without a world write",
          "[Renderer][Visibility][Editor][Preview]")
{
    using namespace Ant;
    NullRHI::RegisterNullBackend();
    auto device=RHI::CreateDevice({.m_Backend=RHI::RHIBackendType::Null});
    REQUIRE(device);
    Scene::World world;
    BridgeMesh assets;
    Render::SceneRenderer renderer;
    renderer.SetAssetManager(&assets);
    const auto id=world.SpawnActor("Group");
    auto& root=world.ResolveActor(id)->AddComponent<Scene::SceneComponent>();
    root.SetRelativeLocation({-1,0,4});
    auto& child=world.ResolveActor(id)->AddComponent<Scene::StaticMeshComponent>();
    child.AttachTo(root);
    child.SetRelativeLocation({1,0,0});
    child.SetLoadedStaticMeshHandle({0,1});
    const auto revision=world.GetMutationRevision();
    REQUIRE(renderer.Build(*device,world));
    const auto projection=Math::Matrix4x4::OrthographicLH(2,2,1,10);
    const auto check=[&](bool visible,std::size_t visited){
        REQUIRE(renderer.SyncWorld(*device,world));
        CHECK_FALSE(renderer.GetLastSyncStats().m_FullScan);
        CHECK(renderer.GetLastSyncStats().m_ActorsVisited==visited);
        Render::VisiblePrimitiveList listed;
        renderer.QueryVisibility(projection,listed);
        CHECK((listed.m_Ids.size()==1)==visible);
        CHECK(world.GetMutationRevision()==revision);
        CHECK(child.GetWorldLocation().Equals({0,0,4},1.e-8));
    };
    check(true,0);
    Render::SceneTransformPreview pose{id,root.GetWorldTransform()};
    pose.m_Transform.SetScale({4,1,1});
    renderer.SetTransformPreview(std::span(&pose,1));
    check(false,1);
    renderer.SetTransformPreview(std::span(&pose,1));
    check(false,0);
    renderer.SetTransformPreview({});
    check(true,1);
    CHECK(renderer.GetLastSyncStats().m_MeshUploads==0);
}

TEST_CASE("Changing active cameras starts a new view history", "[Renderer][Visibility][Camera]")
{
    using namespace Ant;
    NullRHI::RegisterNullBackend();
    auto device = RHI::CreateDevice({.m_Backend = RHI::RHIBackendType::Null});
    REQUIRE(device);
    Scene::World world;
    auto first = world.SpawnActor("First");
    world.ResolveActor(first)->AddComponent<Scene::CameraComponent>().SetRelativeLocation(
        {4, 0, 0});
    auto second = world.SpawnActor("Second");
    auto& camera = world.ResolveActor(second)->AddComponent<Scene::CameraComponent>();
    camera.SetRelativeLocation({-8, 0, 0});
    Render::SceneRenderer renderer;
    REQUIRE(renderer.Build(*device, world));
    REQUIRE(world.DestroyActor(first));
    world.ProcessPendingDestroy();
    REQUIRE(renderer.SyncWorld(*device, world));
    REQUIRE(renderer.GetCamera());
    CHECK(renderer.GetCamera()->m_PreviousViewProjectionMatrix.IsNearlyEqual(
        camera.BuildViewProjectionMatrix()));
}

TEST_CASE("Independent scene cursors recover from overflow and bulk replacement",
          "[Renderer][Visibility][Journal]")
{
    Ant::Scene::World world;
    auto& actor = *world.ResolveActor(world.SpawnActor("Journal"));
    auto& part = actor.AddComponent<Ant::Scene::SceneComponent>();
    const auto& changes = world.GetChangeJournal();
    const auto oldest = changes.GetCursor();
    part.SetRelativeLocation({1, 0, 0});
    unsigned visits = 0;
    REQUIRE(changes.VisitSince(oldest, [&](auto id) {
        REQUIRE(id == actor.GetHandle());
        ++visits;
    }));
    REQUIRE(changes.VisitSince(oldest, [&](auto) { ++visits; }));
    CHECK(visits == 2);
    for (unsigned i = 0; i < 4098; ++i)
        part.SetRelativeLocation({static_cast<double>(i + 2), 0, 0});
    CHECK_FALSE(
        changes.VisitSince(oldest, [&](auto) { FAIL("overflow must request a full snapshot"); }));
    const auto latest = changes.GetCursor();
    unsigned nothing = 0;
    CHECK(changes.VisitSince(latest, [&](auto) { ++nothing; }));
    CHECK(nothing == 0);
    Ant::Scene::World other;
    CHECK_FALSE(other.GetChangeJournal().VisitSince(latest, [](auto) {}));
}

TEST_CASE("Two views retain their own packets and can execute after renderer teardown",
          "[Renderer][Visibility][Graph]")
{
    using namespace Ant;
    using namespace Ant::Render;
    using namespace Ant::RHI;
    NullRHI::RegisterNullBackend();
    auto device = CreateDevice({.m_Backend = RHIBackendType::Null});
    REQUIRE(device);
    auto target = [&](const char* name) {
        return device->CreateTexture(
            {.m_Width = 32,
             .m_Height = 32,
             .m_Format = Format::B8G8R8A8Unorm,
             .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
             .m_DebugName = name});
    };
    auto first = target("FirstView");
    auto second = target("SecondView");
    RenderGraphBuilder graph("IndependentViews");
    auto firstImage = graph.ImportTexture(
        {"First", first.Get(), first->GetCurrentAccess(), ResourceAccess::ShaderResource});
    auto secondImage = graph.ImportTexture(
        {"Second", second.Get(), second->GetCurrentAccess(), ResourceAccess::ShaderResource});
    {
        BridgeMesh assets;
        Scene::World world;
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        for (double x : {-4., 4.})
        {
            auto& part = world.ResolveActor(world.SpawnActor("Object"))
                             ->AddComponent<Scene::StaticMeshComponent>();
            part.SetRelativeLocation({x, 0, 8});
            part.SetLoadedStaticMeshHandle({0, 1});
        }
        REQUIRE(renderer.Build(*device, world));
        RenderCamera view;
        VisiblePrimitiveList visible;
        RenderPrimitiveId old;
        for (unsigned index = 0; index < 2; ++index)
        {
            const double center = index ? 4. : -4.;
            view.m_ViewMatrix = Math::Matrix4x4::Translation({-center, 0, 0});
            view.m_ProjectionMatrix = Math::Matrix4x4::OrthographicLH(2, 2, 1, 10);
            view.m_ViewProjectionMatrix = view.m_ViewMatrix * view.m_ProjectionMatrix;
            renderer.QueryVisibility(view.m_ViewProjectionMatrix, visible);
            REQUIRE(visible.m_Ids.size() == 1);
            if (!index)
                old = visible.m_Ids[0];
            else
                CHECK(old != visible.m_Ids[0]);
            SceneBasePassGraphDesc pass;
            pass.m_ColorTarget = index ? secondImage : firstImage;
            pass.m_DebugName = index ? "RightView" : "LeftView";
            pass.m_DepthAttachment.m_bEnabled = true;
            pass.m_ViewOverride = &view;
            pass.m_Viewport = ViewportDesc(32, 32);
            renderer.AddBasePass(graph, pass);
        }
        renderer.Reset();
        CHECK(renderer.ResolveProxy(old) == nullptr);
        REQUIRE(renderer.Build(*device, world));
        CHECK(renderer.ResolveProxy(old) == nullptr);
    }
    REQUIRE(graph.GetPassCount() == 2);
    auto commands = device->CreateCommandList();
    commands->Begin();
    REQUIRE_NOTHROW(graph.Execute(*device, *commands));
    commands->End();
    REQUIRE_NOTHROW(device->GetGraphicsQueue().Execute(*commands));
}
