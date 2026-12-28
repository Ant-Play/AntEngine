#include "GameInstance.h"
#include "GameplayQueries.h"
#include "HeightfieldColliderComponent.h"
#include "RuntimePackage.h"
#include "ResidencyBudget.h"
#include "StaticMeshComponent.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
    void Check(bool ok, const char* message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }
    void Await(Ant::Game::GameInstance& game)
    {
        const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(90);
        while (game.HasPendingScene() && std::chrono::steady_clock::now() < limit)
        {
            auto result = game.PumpStreaming();
            if (!result)
                throw std::runtime_error(result.GetError());
            if (game.HasPendingScene())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        Check(!game.HasPendingScene(), "stream request did not finish");
    }

    void Additive(const std::filesystem::path& root, const Ant::Game::RuntimeManifest& package, bool damaged)
    {
        using namespace Ant;
        Game::GameInstance game(root, package);
        Check(game.BeginPlay().HasValue(), "could not start additive fixture");
        const auto step = [&](double x, bool wait, std::size_t count) {
            game.SetRegionCamera({x, 0, 0}, {});
            Check(game.PumpRegions(wait).HasValue(), "additive pump failed");
            Check(game.GetActiveRegions().size() == count, "unexpected active region count");
        };
        const auto mesh = std::ranges::find_if(package.m_Assets, [](const auto& entry) {
            return entry.m_LogicalPath.ToString() == "asset://Game/Meshes/Crate.antmesh";
        });
        Check(mesh != package.m_Assets.end(), "shared mesh is missing");
        const auto originalReads = game.GetPayloadReadCount(mesh->m_Id);
        const auto regionGround = std::ranges::find_if(package.m_Assets, [](const auto& entry) {
            return entry.m_LogicalPath.ToString() == "asset://Game/Collision/RegionGround.antheight";
        });
        Check(regionGround != package.m_Assets.end() && game.GetPayloadReadCount(regionGround->m_Id) == 0,
              "optional heightfield was missing or read with the base scene");
        Game::GameplayQueries queries(game.GetWorld(), &game.GetAssets());
        const auto ray = [&](const Math::Vector3& point) {
            return queries.Raycast(point + Math::Vector3(0, 0, 5), {0, 0, -1}, 10,
                static_cast<std::uint8_t>(Game::CollisionKind::Block));
        };
        const auto checkHeightfield = [&](const Scene::Actor& actor) {
            const auto* collider = actor.GetComponent<Scene::HeightfieldColliderComponent>();
            Check(collider && collider->GetLoadedHeightfieldHandle().IsValid() &&
                  game.GetAssets().ResolveHeightfield(collider->GetLoadedHeightfieldHandle()),
                  "heightfield dependency was not bound");
            const auto point = collider->GetWorldTransform().TransformPosition({1, 7, 0.125});
            const auto hit = ray(point);
            Check(hit && hit->m_Component == collider->GetHandle() && hit->m_Point.Equals(point, 1e-7),
                  "cooked heightfield ray missed the transformed surface");
            return std::pair{point, collider->GetLoadedHeightfieldHandle()};
        };
        bool foundBaseGround = false;
        game.GetWorld().ForEachActor([&](const Scene::Actor& actor) {
            if (actor.GetComponent<Scene::HeightfieldColliderComponent>())
            {
                (void)checkHeightfield(actor);
                foundBaseGround = true;
            }
        });
        Check(foundBaseGround, "cooked base scene omitted its heightfield");
        const auto getRegionalActor = [&](std::string_view label) {
            Scene::ActorHandle result;
            game.GetWorld().ForEachActor([&](const Scene::Actor& actor) {
                if (actor.GetDebugLabel() == label) result = actor.GetHandle();
            });
            const auto* actor = game.GetWorld().ResolveActor(result);
            Check(actor && game.GetActorRegion(result).has_value(), "region actor owner is missing");
            return actor;
        };
        bool allowMeshPublication = false;
        bool allowPipelinePublication = false;
        bool offeredMeshes = false;
        bool offeredPipelines = false;
        std::vector<Asset::ScenePipelineMesh> pipelineMeshes;
        std::vector<Ant::SharedPtr<const Asset::StaticMeshAsset>> publishedMeshes;
        const Game::RegionMeshPreparation prepareMeshes = [&](auto meshes) {
            offeredMeshes |= !meshes.empty();
            return allowMeshPublication;
        };
        const Game::RegionRenderPublication renderPublished = [&](auto, auto meshes) {
            publishedMeshes.assign(meshes.begin(), meshes.end());
        };
        const Game::RegionPipelinePreparation preparePipelines = [&](auto ticket, const auto& inputs) {
            offeredPipelines = ticket && !inputs.m_Meshes.empty();
            pipelineMeshes = inputs.m_Meshes;
            return allowPipelinePublication;
        };
        const auto pumpPrepared = [&] {
            Check(game.PumpRegions(false, {}, prepareMeshes, renderPublished, preparePipelines).HasValue(),
                "prepared additive pump failed");
        };
        game.SetRegionCamera({0, 0, 0}, {});
        Check(game.PrefetchRegions().HasValue() && game.PrefetchRegions(Math::Vector3{0, 0, 0}).HasValue(),
            "region prefetch failed");
        Check(game.GetActiveRegions().empty() && game.GetPendingRegionCount() == 1,
            "prefetch must share leases without publishing");
        pumpPrepared();
        const auto prepareDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        for (;;)
        {
            const auto stream = game.GetStreamStats();
            if (offeredMeshes && !stream.m_QueuedJobs && !stream.m_InFlightJobs)
                break;
            Check(std::chrono::steady_clock::now() < prepareDeadline, "region mesh payload was not offered for warmup");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            pumpPrepared();
        }
        pumpPrepared();
        Check(game.GetActiveRegions().empty() && game.GetPendingRegionCount() == 1 && publishedMeshes.empty(),
              "region published while the render mesh preparation was pending");
        allowMeshPublication = true;
        pumpPrepared();
        Check(offeredPipelines && game.GetActiveRegions().empty() && publishedMeshes.empty(),
            "region published while scene pipelines were pending");
        allowPipelinePublication = true;
        pumpPrepared();
        Check(game.GetActiveRegions().size() == 1, "region did not publish after mesh preparation completed");
        const auto a = getRegionalActor("RegionA");
        {
            const auto meshHandle = a->GetComponent<Scene::StaticMeshComponent>()->GetLoadedStaticMeshHandle();
            const auto boundMesh = game.GetAssets().ResolveStaticMesh(meshHandle);
            Check(boundMesh && std::ranges::any_of(publishedMeshes, [&](const auto& warmed) {
                return warmed.Get() == boundMesh.Get();
            }), "region did not bind the mesh payload prepared before publication");
            Check(std::ranges::any_of(pipelineMeshes, [&](const auto& prepared) { return prepared.m_Mesh == meshHandle; }),
                "scene pipeline preparation did not use the published component's exact mesh handle");
        }
        publishedMeshes.clear();
        const auto aHandle = a->GetHandle();
        step(20, true, 2);
        const auto b = getRegionalActor("RegionB");
        Check(b->GetActorLocation().X() - a->GetActorLocation().X() > 39,
              "region origin was not applied to its authored local transform");
        Check(a->GetComponent<Scene::StaticMeshComponent>()->GetLoadedStaticMeshHandle() ==
              b->GetComponent<Scene::StaticMeshComponent>()->GetLoadedStaticMeshHandle(),
              "shared staged mesh acquired different live handles");
        const auto [regionalPoint, regionalHandle] = checkHeightfield(*b);
        Check(game.GetPayloadReadCount(regionGround->m_Id) == 1,
              "region heightfield did not decode lazily");
        Check(game.GetWorld().GetActorCount() == 9 && game.Tick(1.0 / 60.0).HasValue(),
              "co-resident region actors did not tick");
        const auto summaries = game.GetScriptSummaries();
        for (const auto& summary : summaries)
            Check(summary.m_Execution.m_Events[1] == 1, "co-resident world ticked a script multiple times");
        step(0, true, 1);
        Check(game.GetWorld().ResolveActor(aHandle) == a, "unloading neighbor replaced the original region");
        Check(!ray(regionalPoint) && !game.GetAssets().ResolveHeightfield(regionalHandle),
              "unloading region retained its heightfield collider or asset handle");

        step(80, false, 0);
        step(0, true, 1);
        Check(game.GetRegionStats().m_Cancellations > 0, "outdated request was not canceled before publication");
        if (damaged)
        {
            step(20, true, 2);
            const auto beforeFailure = getRegionalActor("RegionB")->GetHandle();
            step(60, false, 1);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (game.GetRegionStats().m_Failures == 0 && std::chrono::steady_clock::now() < deadline)
            {
                Check(game.PumpRegions().HasValue() && game.Tick(1.0 / 60.0).HasValue(), "a damaged optional region stopped play");
                std::this_thread::yield();
            }
            Check(game.GetRegionStats().m_LastError.find("hash mismatch") != std::string::npos,
                  "optional region hash failure was not reported");
            Check(getRegionalActor("RegionB")->GetHandle() == beforeFailure && game.GetActiveRegions().size() == 1,
                  "a damaged optional region replaced its co-resident neighbor");
        }
        else
        {
            step(60, true, 2);
            Check(getRegionalActor("RegionC") != nullptr, "third region did not publish after cancellation");
        }
        step(0, true, 1);
        Check(game.GetPayloadReadCount(mesh->m_Id) == originalReads, "world released a mesh still shared with the shell");
        Check(game.GetActiveScene() == package.m_StartupScene, "additive publication changed the replacement scene identity");

        Asset::ResidencyBudget budget(100, 30);
        Check(budget.TryReserve(80) && !budget.TryReserve(21) && budget.TryTransfer(30) && !budget.TryTransfer(1),
              "resident capacity or upload budget permitted an overrun");
        budget.BeginFrame();
        budget.Release(30);
        Check(budget.TryReserve(50) && budget.TryTransfer(2), "budget did not make retired bytes or a new frame available");
        const auto& stats = budget.GetStats();
        Check(stats.m_PeakResidentBytes == 100 && stats.m_PeakFrameUploadBytes == 30 && stats.m_TotalUploadBytes == 32,
              "budget byte accounting is incorrect");
        std::cout << "AntAdditiveProbe {\"peakActive\":" << game.GetRegionStats().m_PeakActive
                  << ",\"cancellations\":" << game.GetRegionStats().m_Cancellations
                  << ",\"failures\":" << game.GetRegionStats().m_Failures
                  << ",\"regionalHeightfieldReleased\":true"
                  << ",\"budgetPeakBytes\":" << stats.m_PeakResidentBytes << "}\n";
    }

    void OffsetStreamingCenter(const std::filesystem::path& root, const Ant::Game::RuntimeManifest& package)
    {
        using namespace Ant;
        const auto region = std::ranges::find_if(package.m_Assets, [](const auto& entry) {
            return entry.m_LogicalPath.ToString() == "asset://Game/Scenes/RegionC.antscene";
        });
        Check(region != package.m_Assets.end(), "offset-center fixture region missing");
        Game::GameInstance game(root, package);
        Check(game.BeginPlay().HasValue(), "could not start offset-center fixture");
        const auto view = [&](Math::Vector3 position) {
            game.SetRegionCamera(position, {});
            Check(game.PumpRegions(true).HasValue(), "offset-center fixture failed to pump");
            return game.GetActiveRegions();
        };

        Check(view({80, 0, 0}).empty() && game.GetPayloadReadCount(region->m_Id) == 0,
              "placement origin incorrectly triggered the offset region");
        const auto loaded = view({142, 20, 38});
        Check(loaded.size() == 1 && loaded.front() == region->m_Id && game.GetPayloadReadCount(region->m_Id) == 1,
              "a cold jump directly to the offset streaming center did not publish its region");
        Scene::ActorHandle placed;
        game.GetWorld().ForEachActor([&](const Scene::Actor& actor) {
            if (actor.GetDebugLabel() != "RegionC") return;
            const auto position = actor.GetActorLocation();
            Check(std::abs(position.X() - 80) < 2 && std::abs(position.Y()) < 2 && std::abs(position.Z()) < 2,
                  "offset streaming center displaced the authored actor");
            placed = actor.GetHandle();
        });
        Check(placed.IsValid() && game.GetActorRegion(placed) == region->m_Id, "offset region had no owned actor");
        Check(view({175, 20, 38}) == loaded && game.GetWorld().ResolveActor(placed),
              "offset region unloaded inside its hysteresis band");
        Check(view({181, 20, 38}).empty() && !game.GetWorld().ResolveActor(placed),
              "offset region survived beyond its unload radius");
        Check(view({175, 20, 38}).empty() && game.GetPayloadReadCount(region->m_Id) == 1,
              "cold offset region loaded inside the hysteresis band outside its load radius");
        std::cout << "AntOffsetCenterProbe {\"coldReads\":1,\"originPreserved\":true,\"hysteresis\":true}\n";
    }
} // namespace
int main(int argc, char** argv)
try
{
    const bool reject = argc == 3 && std::string_view(argv[2]) == "--reject-broken-region";
    const bool additive = argc == 3 && std::string_view(argv[2]).starts_with("--additive");
    if (argc != 2 && !reject && !additive)
        throw std::runtime_error("AntStreamProbe <stage> [--reject-broken-region|--additive|--additive-damaged|--additive-offset-center]");
    const auto root = std::filesystem::absolute(argv[1]);
    const auto package = Ant::Game::ReadRuntimePackage(root);
    if (argc == 3 && std::string_view(argv[2]) == "--additive-offset-center")
    {
        OffsetStreamingCenter(root, package);
        return 0;
    }
    if (additive)
    {
        Additive(root, package, std::string_view(argv[2]) == "--additive-damaged");
        return 0;
    }
    Check(package.m_Assets.size() == 1000 && package.m_DeferredScenes.size() == 1,
          "unexpected two-region fixture");
    Ant::Game::GameInstance game(root, package);
    const auto startup = game.GetStreamStats();
    Check(startup.m_PayloadReads == 9 && startup.m_ResidentAssets == 9,
          "startup read a deferred asset");
    const auto other = package.m_DeferredScenes.front();
    std::uint64_t deferredReads = 0;
    for (const auto& entry : package.m_Assets)
        if (entry.m_LogicalPath.ToString().starts_with("asset://Game/Archive/") || entry.m_Id == other)
            deferredReads += game.GetPayloadReadCount(entry.m_Id);
    Check(deferredReads == 0, "a background region payload was read before gameplay");
    if (reject)
    {
        Check(game.BeginPlay().HasValue() && game.RequestScene(other).HasValue(), "could not start rejection fixture");
        bool refused = false;
        try { Await(game); }
        catch (const std::runtime_error& e) { refused = std::string_view(e.what()).find("hash mismatch") != std::string_view::npos; }
        Check(refused && game.GetActiveScene() == package.m_StartupScene && game.GetWorld().GetActorCount() == 7 &&
              !game.HasPendingScene() && game.GetStreamStats().m_ResidentAssets == 9 &&
              game.Tick(1.0 / 60.0).HasValue(), "failed region modified active play");
        std::cout << "AntStreamRejection {\"originalSceneStillPlaying\":true,\"residentAssets\":"
                  << game.GetStreamStats().m_ResidentAssets << "}\n";
        return 0;
    }
    Check(game.PrefetchScene(other).HasValue(), "prefetch failed");
    game.CancelPrefetch();
    Check(game.GetActiveScene() == package.m_StartupScene &&
              game.GetStreamStats().m_ResidentAssets == 9,
          "cancellation retained an expired region");
    Check(game.PrefetchScene(other).HasValue() && game.RequestScene(other).HasValue(),
          "coalesced request failed");
    Await(game);
    auto state = game.GetStreamStats();
    Check(game.GetActiveScene() == other && game.GetWorld().GetActorCount() == 495 &&
              state.m_Coalesced >= 990,
          "wrong world or duplicate work on coalesced request");
    Check(game.RequestScene(package.m_StartupScene).HasValue(), "return request failed");
    Await(game);
    Check(game.GetActiveScene() == package.m_StartupScene && game.GetWorld().GetActorCount() == 7 &&
              game.GetStreamStats().m_ResidentAssets == 9,
          "previous closure did not retire");
    std::cout << "AntStreamProbe {\"startupPayloadReads\":" << startup.m_PayloadReads
              << ",\"startupPayloadBytes\":" << startup.m_PayloadBytes
              << ",\"deferredReadsBeforePlay\":" << deferredReads << ",\"coalesced\":" << state.m_Coalesced
              << ",\"canceled\":" << state.m_Canceled << ",\"publishedScenes\":3}\n";
    return 0;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
