#pragma once

#include "GameplayActions.h"
#include "GameInterface.h"
#include "GameplayQueries.h"
#include "LegacyGameplayBindings.h"
#include "AssetId.h"
#include "Identifiers/SceneObjectId.h"
#include "PhysicsWorld.h"
#include "MeshSkin.h"
#include "StaticMeshComponent.h"
#include "Templates/SharedPtr.h"

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace Ant::Game::Private
{
    struct PlayerSettings final
    {
        double m_EyeHeight = 1.6;
        double m_WalkSpeed = 3.3;
        double m_SprintSpeed = 0;
        double m_JumpSpeed = 0;
        double m_ArmLength = 0;
        double m_Shoulder = 0;
        double m_TurnRate = 0;
        double m_Acceleration = 0;
        double m_Radius = 0.28;
        double m_Height = 1.8;
        double m_StepHeight = 0.24;
        double m_InteractionDistance = 2.2;
        double m_Yaw = 0;
        double m_Pitch = 0;
    };

    struct GameplayScene final : LegacyGameplayBindings
    {
        Ant::Scene::SceneObjectId m_Player;
        Ant::Scene::SceneObjectId m_Camera;
        PlayerSettings m_Settings;
    };

    using SceneDefinitions = std::map<std::string, GameplayScene, std::less<>>;
    using StateFlags = std::map<std::string, bool, std::less<>>;
    struct SavedObjectReference final
    {
        std::string m_Scene;
        Ant::Scene::SceneObjectId m_Object;
    };

    using SavedNumber = std::variant<std::int32_t, double>;
    using SavedNumbers = std::map<std::string, SavedNumber, std::less<>>;
    using SavedReferences = std::map<std::string, SavedObjectReference, std::less<>>;

    struct SavedPrefabInstance final
    {
        std::string m_Scene;
        Ant::Asset::AssetId m_Prefab;
        std::uint64_t m_PrefabRevision = 0;
        Ant::Scene::SceneObjectId m_Actor;
        std::map<Ant::Scene::SceneObjectId, Ant::Scene::SceneObjectId> m_Mapping;
        Ant::Math::Vector3 m_Position;
    };

    inline constexpr std::size_t MaxGameplayStateEntries = 2048;
    inline constexpr std::size_t MaxSavedPrefabInstances = 4096;
    inline constexpr std::size_t MaxSavedPrefabObjects = 1024;
    inline constexpr double MaxSavedPosition = 1e9;

    struct SavedBody
    {
        Ant::Physics::BodyState m_State;
        double m_Phase = 0;
        bool m_bKinematic = false;
    };
    using SavedBodies = std::map<Ant::Scene::SceneObjectId, SavedBody>;

    using MotionSnapshots = std::map<Ant::Scene::SceneObjectId, Ant::Scene::StaticMeshComponent::PlaybackState>;

    struct GameplaySave final
    {
        std::string m_Scene;
        Ant::Scene::SceneObjectId m_Player;
        Ant::Math::Vector3 m_Position;
        double m_Yaw = 0;
        double m_Pitch = 0;
        StateFlags m_Flags;
        SavedNumbers m_Numbers;
        SavedReferences m_References;
        std::vector<SavedPrefabInstance> m_Instances;
        std::vector<std::string> m_Regions;
        SavedBodies m_Bodies;
        MotionSnapshots m_Motions;
        Ant::Math::Vector3 m_Velocity{};
    };

    struct MotionSource
    {
        std::vector<Ant::Asset::MeshJoint> m_Rig;
        Ant::Asset::MotionSet m_Motion;
        [[nodiscard]] Ant::SharedPtr<const Ant::Asset::MotionSet> Bind(const Ant::Asset::MeshSkeleton& target) const;
    };
    using MotionSources = std::map<std::string,MotionSource,std::less<>>;
    [[nodiscard]] MotionSources ReadMotionSources(const std::filesystem::path& folder,
                                                  const std::vector<std::string>& skins);

    struct GameplayConfiguration final
    {
        SceneDefinitions m_Scenes;
        std::string m_SaveSlot;
        GameplayInputBindings m_Input;
        std::vector<std::string> m_Skins;
        GameMenu m_Menu;
        std::vector<ActionSource> m_Actions;
    };

    struct GameplayUserSettings final
    {
        double m_Volume = 1;
        UserControls m_Controls;
    };

    [[nodiscard]] GameplayConfiguration ReadGameplayConfig(const std::filesystem::path& path);
    [[nodiscard]] GameplayConfiguration ReadVerifiedGameplayConfig(std::string_view bytes);
    [[nodiscard]] std::filesystem::path DefaultSavePath(std::string_view slot);
    [[nodiscard]] GameplayUserSettings ReadGameplayUserSettings(const std::filesystem::path& path);
    void WriteGameplayUserSettings(const std::filesystem::path& path, const GameplayUserSettings& settings);
    [[nodiscard]] GameplaySave ReadGameplaySave(const std::filesystem::path& path,
        const SceneDefinitions& scenes, std::span<const std::string> regions = {});
    void WriteGameplaySave(const std::filesystem::path& path, const GameplaySave& save);
    [[nodiscard]] std::vector<GameplayActions> ReadGameplayRecording(
        const std::filesystem::path& path);
    void WriteGameplayRecording(const std::filesystem::path& path,
                                const std::vector<GameplayActions>& frames);
} // namespace Ant::Game::Private
