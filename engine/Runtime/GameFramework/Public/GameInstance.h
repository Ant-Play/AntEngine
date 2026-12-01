#pragma once

#include "ActorTypeCatalog.h"
#include "AssetManager.h"
#include "GameplaySession.h"
#include "PackageAssetStream.h"
#include "SceneSerializer.h"
#include "ScriptProgram.h"
#include "Templates/UniquePtr.h"
#include "TypeRegistry.h"
#include "World.h"

#include <filesystem>
#include <map>
#include <set>

namespace Ant::Script
{
    class ScriptComponent;
}

namespace Ant::Game
{
    namespace Private { struct GameplayConfiguration; }

    class RuntimeSceneServices final
    {
    public:
        RuntimeSceneServices();
        [[nodiscard]] Ant::Serialization::SceneValidationServices Get() const noexcept;

    private:
        Ant::Reflection::TypeRegistry m_Registry;
        Ant::Scene::ActorTypeCatalog m_Catalog;
    };

    struct GameScriptSummary final
    {
        std::string m_ComponentId;
        std::string m_AssetPath;
        Ant::Script::ScriptExecutionSummary m_Execution;
        Ant::Math::Vector3 m_RootPosition{};
        Ant::Math::Quaternion m_RootRotation = Ant::Math::Quaternion::Identity();
    };

    class GameInstance final
    {
    public:
        GameInstance(const std::filesystem::path& root, const RuntimeManifest& manifest, bool validateAll = false);
        ~GameInstance() noexcept;

        [[nodiscard]] Ant::Status BeginPlay();
        [[nodiscard]] Ant::Status Tick(double deltaSeconds);
        [[nodiscard]] Ant::Status EndPlay();
        [[nodiscard]] Ant::Status EnableGameplay(const std::filesystem::path& root, const GameplayOptions& options);
        [[nodiscard]] Ant::Status ActivateGameplayScene(std::string_view sceneId);
        void DeactivateGameplayScene();
        [[nodiscard]] GameplaySession* GetGameplay() noexcept { return m_Gameplay.Get(); }
        [[nodiscard]] const GameplaySession* GetGameplay() const noexcept { return m_Gameplay.Get(); }

        [[nodiscard]] Ant::Status PrefetchScene(Ant::Asset::AssetId scene);
        void CancelPrefetch() noexcept;
        [[nodiscard]] Ant::Status RequestScene(Ant::Asset::AssetId scene);
        [[nodiscard]] Ant::Status PumpStreaming();
        [[nodiscard]] Ant::Asset::AssetId GetActiveScene() const noexcept { return m_ActiveScene; }
        [[nodiscard]] bool HasPendingScene() const noexcept { return m_PendingTicket != 0; }
        [[nodiscard]] PackageStreamStats GetStreamStats() const noexcept { return m_Stream.GetStats(); }
        [[nodiscard]] std::uint64_t GetPayloadReadCount(Ant::Asset::AssetId id) const noexcept { return m_Stream.ReadsFor(id); }
        [[nodiscard]] const Ant::Scene::World& GetWorld() const noexcept { return m_World; }
        [[nodiscard]] const Ant::Asset::AssetManager& GetAssets() const noexcept { return m_Assets; }
        [[nodiscard]] std::vector<GameScriptSummary> GetScriptSummaries() const;

    private:
        struct ScriptBinding final
        {
            Ant::Scene::ActorHandle m_Actor;
            Ant::Scene::ComponentHandle m_Component;
            Ant::SharedPtr<Ant::Script::BytecodeScriptBackend> m_Backend;
        };

        void InstallScene(StreamRequestId ticket, Ant::Asset::AssetId scene);
        void ValidateGameplayReferences(Ant::Asset::AssetId id, const Ant::Serialization::SceneDocument& scene) const;
        void BindComponents();
        [[nodiscard]] Ant::Status CheckScripts(std::string_view event) const;
        [[nodiscard]] Ant::Asset::AssetHandle FindAsset(
            const Ant::Asset::AssetReference& reference,
            Ant::Asset::AssetType type) const;

        RuntimeSceneServices m_Services;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::UniquePtr<Private::GameplayConfiguration> m_VerifiedGameplay;
        PackageAssetStream m_Stream;
        Ant::Asset::AssetManager m_Assets;
        std::set<Ant::Asset::AssetId> m_Scenes;
        Ant::Asset::AssetId m_ActiveScene, m_PendingScene;
        StreamRequestId m_ActiveTicket = 0, m_PendingTicket = 0;
        StreamRequestId m_PrefetchTicket = 0;
        Ant::Asset::AssetId m_PrefetchScene;
        std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle> m_Handles;
        Ant::Scene::World m_World;
        Ant::UniquePtr<GameplaySession> m_Gameplay;
        std::vector<ScriptBinding> m_Scripts;
        bool m_bPlaying = false;
    };
}
