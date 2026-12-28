#pragma once

#include "ActorTypeCatalog.h"
#include "AssetManager.h"
#include "GameplaySession.h"
#include "PackageAssetStream.h"
#include "RenderAssetResolver.h"
#include "SceneSerializer.h"
#include "ScriptProgram.h"
#include "Templates/UniquePtr.h"
#include "TypeRegistry.h"
#include "World.h"

#include <filesystem>
#include <chrono>
#include <map>
#include <set>

namespace Ant::Script
{
    class ScriptComponent;
}

namespace Ant::Game
{
    namespace Private { struct GameplayConfiguration; }

    using GameplaySourceScriptLoader = std::function<Ant::SharedPtr<const Ant::Script::ScriptProgram>(
        const Ant::Asset::AssetData&)>;
    using RegionTexturePreparation = std::function<bool(
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>>)>;
    using RegionMeshPreparation = std::function<bool(
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>>)>;
    using RegionRenderPublication = std::function<void(
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>>,
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>>)>;
    using RegionPipelinePreparation = std::function<bool(StreamRequestId, const Ant::Asset::ScenePipelineInputs&)>;
    [[nodiscard]] GameplayPrefabAsset LoadGameplayPrefabAsset(
        const Ant::Asset::AssetRegistry& registry, Ant::Asset::AssetManager& assets,
        std::string_view asset, PackageAssetStream* stream = nullptr,
        GameplaySourceScriptLoader sourceScripts = {});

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

    struct RegionStreamStats final
    {
        std::uint64_t m_Activations = 0;
        std::uint64_t m_Unloads = 0;
        std::uint64_t m_Cancellations = 0;
        std::uint64_t m_Failures = 0;
        std::size_t m_PeakActive = 0;
        std::string m_LastError;
    };

    class GameInstance final
    {
    public:
        GameInstance(const std::filesystem::path& root, const RuntimeManifest& manifest, bool validateAll = false,
                     unsigned assetWorkers = 2, std::optional<float> skinGICell = std::nullopt);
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
        // Start decoding without spawning actors, invoking scripts or waiting for the renderer.
        [[nodiscard]] Ant::Status PrefetchRegions(std::optional<Ant::Math::Vector3> location = {});
        // A nonblocking renderer can prepare decoded payloads and take ownership after activation.
        [[nodiscard]] Ant::Status PumpRegions(bool wait = false,
            const RegionTexturePreparation& prepareTextures = {}, const RegionMeshPreparation& prepareMeshes = {},
            const RegionRenderPublication& renderPublished = {}, const RegionPipelinePreparation& preparePipelines = {});
        void SetRegionCamera(const Ant::Math::Vector3& position,
                             const std::optional<Ant::Math::Quaternion>& rotation,
                             std::optional<double> fieldOfView = {});
        [[nodiscard]] std::vector<Ant::Asset::AssetId> GetActiveRegions() const;
        [[nodiscard]] std::size_t GetPendingRegionCount() const noexcept;
        [[nodiscard]] Ant::Asset::AssetId ResolveRegionReference(std::string_view reference) const;
        [[nodiscard]] std::string_view GetRegionError(Ant::Asset::AssetId region) const noexcept;
        [[nodiscard]] std::optional<Ant::Asset::AssetId> GetActorRegion(Ant::Scene::ActorHandle actor) const;
        [[nodiscard]] const RegionStreamStats& GetRegionStats() const noexcept { return m_RegionStats; }
        [[nodiscard]] std::vector<PackageStreamEvent> DrainStreamEvents() { return m_Stream.DrainEvents(); }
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

        struct Region final
        {
            Ant::Math::Vector3 m_Origin;
            Ant::Math::Vector3 m_StreamingCenter;
            double m_LoadRadius = 0;
            double m_UnloadRadius = 0;
            StreamRequestId m_Ticket = 0;
            bool m_bActive = false;
            std::string m_Failure;
            std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle> m_Handles;
            std::vector<Ant::Scene::ActorHandle> m_Actors;
            std::optional<Ant::Serialization::InstantiatedSceneLoad> m_Staging;
            Ant::Asset::ScenePipelineInputs m_PipelineInputs;
            std::chrono::steady_clock::time_point m_StagedAt;
            double m_AcquireMilliseconds = 0, m_StageMilliseconds = 0;
        };

        void InstallScene(StreamRequestId ticket, Ant::Asset::AssetId scene);
        void LoadRegionLayout(std::string_view bytes);
        void PrepareRegion(Ant::Asset::AssetId id, Region& region, bool collectPipelineInputs);
        void InstallRegion(Ant::Asset::AssetId id, Region& region);
        void UnloadRegion(Region& region);
        [[nodiscard]] Ant::Status RestoreRegions(std::span<const std::string> scenes);
        void RequestRegionsAt(const Ant::Math::Vector3& position);
        [[nodiscard]] Ant::Scene::ActorHandle FindCamera() const;
        void ValidateGameplayReferences(Ant::Asset::AssetId id, const Ant::Serialization::SceneDocument& scene) const;
        void BindComponents();
        void BindActorComponents(Ant::Scene::Actor& actor,
            const std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle>& handles);
        [[nodiscard]] Ant::Status CheckScripts(std::string_view event) const;
        [[nodiscard]] Ant::Asset::AssetHandle FindAsset(
            const Ant::Asset::AssetReference& reference,
            Ant::Asset::AssetType type,
            const std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle>& handles) const;

        RuntimeSceneServices m_Services;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::UniquePtr<Private::GameplayConfiguration> m_VerifiedGameplay;
        PackageAssetStream m_Stream;
        Ant::Asset::AssetManager m_Assets;
        std::set<Ant::Asset::AssetId> m_Scenes;
        std::map<Ant::Asset::AssetId, Region> m_Regions;
        RegionStreamStats m_RegionStats;
        Ant::Scene::SceneObjectId m_RegionLensOwner;
        std::optional<double> m_RegionDefaultFov;
        Ant::Asset::AssetId m_ActiveScene, m_PendingScene;
        std::string m_ActiveLegacyBindingDigest;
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
