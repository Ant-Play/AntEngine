#include "GameInstance.h"
#include "RuntimePackage.h"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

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
} // namespace
int main(int argc, char** argv)
try
{
    const bool reject = argc == 3 && std::string_view(argv[2]) == "--reject-broken-region";
    if (argc != 2 && !reject) throw std::runtime_error("AntStreamProbe <stage> [--reject-broken-region]");
    const auto root = std::filesystem::absolute(argv[1]);
    const auto package = Ant::Game::ReadRuntimePackage(root);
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
