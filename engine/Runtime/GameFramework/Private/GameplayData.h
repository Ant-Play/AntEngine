#pragma once

#include "GameplayActions.h"
#include "GameplayQueries.h"
#include "Identifiers/SceneObjectId.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Ant::Game::Private
{
    struct PlayerSettings final
    {
        double m_EyeHeight = 1.6;
        double m_WalkSpeed = 3.3;
        double m_Radius = 0.28;
        double m_Height = 1.8;
        double m_StepHeight = 0.24;
        double m_InteractionDistance = 2.2;
        double m_Yaw = 0;
        double m_Pitch = 0;
    };

    struct ColliderDefinition final
    {
        Ant::Scene::SceneObjectId m_Actor;
        CollisionKind m_Kind;
        Ant::Math::Vector3 m_Center;
        Ant::Math::Vector3 m_HalfExtents;
    };

    struct ComponentDefinition final
    {
        Ant::Scene::SceneObjectId m_Actor;
        std::string m_Type;
        std::string m_Arguments;
    };

    struct GameplayScene final
    {
        Ant::Scene::SceneObjectId m_Player;
        Ant::Scene::SceneObjectId m_Camera;
        PlayerSettings m_Settings;
        std::vector<ColliderDefinition> m_Colliders;
        std::vector<ComponentDefinition> m_Components;
    };

    using SceneDefinitions = std::map<std::string, GameplayScene, std::less<>>;
    using StateFlags = std::map<std::string, bool, std::less<>>;

    struct GameplaySave final
    {
        std::string m_Scene;
        Ant::Scene::SceneObjectId m_Player;
        Ant::Math::Vector3 m_Position;
        double m_Yaw = 0;
        double m_Pitch = 0;
        StateFlags m_Flags;
    };

    struct GameplayConfiguration final
    {
        SceneDefinitions m_Scenes;
        std::string m_SaveSlot;
        GameplayInputBindings m_Input;
    };

    struct GameplayUserSettings final
    {
        double m_Volume = 1;
    };

    [[nodiscard]] GameplayConfiguration ReadGameplayConfig(const std::filesystem::path& path);
    [[nodiscard]] GameplayConfiguration ReadVerifiedGameplayConfig(std::string_view bytes);
    [[nodiscard]] std::filesystem::path DefaultSavePath(std::string_view slot);
    [[nodiscard]] GameplayUserSettings ReadGameplayUserSettings(const std::filesystem::path& path);
    void WriteGameplayUserSettings(const std::filesystem::path& path, const GameplayUserSettings& settings);
    [[nodiscard]] GameplaySave ReadGameplaySave(const std::filesystem::path& path,
                                                const SceneDefinitions& scenes);
    void WriteGameplaySave(const std::filesystem::path& path, const GameplaySave& save);
    [[nodiscard]] std::vector<GameplayActions> ReadGameplayRecording(
        const std::filesystem::path& path);
    void WriteGameplayRecording(const std::filesystem::path& path,
                                const std::vector<GameplayActions>& frames);
} // namespace Ant::Game::Private
