#pragma once

#include "ActorTypeCatalog.h"
#include "AssetManager.h"
#include "RuntimePackage.h"
#include "SceneSerializer.h"
#include "ScriptProgram.h"
#include "TypeRegistry.h"
#include "World.h"

#include <filesystem>
#include <map>

namespace Ant::Script
{
    class ScriptComponent;
}

namespace Ant::Game
{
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
        GameInstance(const std::filesystem::path& root, const RuntimeManifest& manifest);
        ~GameInstance() noexcept;

        [[nodiscard]] Ant::Status BeginPlay();
        [[nodiscard]] Ant::Status Tick(double deltaSeconds);
        [[nodiscard]] Ant::Status EndPlay();

        [[nodiscard]] const Ant::Scene::World& GetWorld() const noexcept { return m_World; }
        [[nodiscard]] const Ant::Asset::AssetManager& GetAssets() const noexcept { return m_Assets; }
        [[nodiscard]] std::vector<GameScriptSummary> GetScriptSummaries() const;

    private:
        struct ScriptBinding final
        {
            Ant::Script::ScriptComponent* m_Component;
            Ant::SharedPtr<Ant::Script::BytecodeScriptBackend> m_Backend;
        };

        void LoadAssets(const RuntimeManifest& manifest);
        void LoadWorld(const RuntimeManifest& manifest);
        void BindComponents();
        [[nodiscard]] Ant::Status CheckScripts(std::string_view event) const;
        [[nodiscard]] Ant::Asset::AssetHandle FindAsset(
            const Ant::Asset::AssetReference& reference,
            Ant::Asset::AssetType type) const;

        RuntimeSceneServices m_Services;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::Asset::AssetImporter m_Loader;
        Ant::Asset::AssetManager m_Assets;
        std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle> m_Handles;
        Ant::Scene::World m_World;
        std::vector<ScriptBinding> m_Scripts;
        bool m_bPlaying = false;
    };
}
