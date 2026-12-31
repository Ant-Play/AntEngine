#pragma once

#include "GameplayActions.h"
#include "GameInterface.h"
#include "GameplayQueries.h"
#include "AssetId.h"
#include "Identifiers/SceneObjectId.h"
#include "Misc/Result.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Application
{
    struct InputEvent;
}

namespace Ant::Serialization { struct PrefabDocument; }
namespace Ant::Scene { class Actor; }

namespace Ant::Game
{
    inline constexpr std::string_view GameplayConfigPath = "Game/gameplay.json";
    // Read authoring settings with the same parser and bounds used when a package is played.
    struct LevelControls
    {
        std::string m_Scene;
        Ant::Scene::SceneObjectId m_Player, m_Camera;
        double m_WalkSpeed=0, m_SprintSpeed=0, m_JumpSpeed=0, m_CameraDistance=0, m_Shoulder=0;
    };
    struct GameplayControls
    {
        std::string m_SaveSlot;
        std::vector<LevelControls> m_Levels;
    };
    [[nodiscard]] GameplayControls ReadGameplayControls(std::string_view source);

    struct GameplayModuleFiles final
    {
        std::string m_Assembly;
        std::string m_RuntimeConfig;
        std::string m_Dependencies;
    };

    [[nodiscard]] GameplayModuleFiles ReadGameplayModuleFiles(
        const std::filesystem::path& packageRoot, const std::filesystem::path& authoringConfig = {});
    void ValidateGameplayConfiguration(const std::filesystem::path& packageRoot);

    struct GameplayOptions final
    {
        struct TransientModule final
        {
            std::filesystem::path m_Assembly;
            std::filesystem::path m_RuntimeConfig;
            std::filesystem::path m_ManagedSchema;
        };

        std::filesystem::path m_SaveFile;
        std::filesystem::path m_RecordFile;
        std::filesystem::path m_ReplayFile;
        bool m_bResume = false;
        bool m_bTransient = false;
        std::optional<TransientModule> m_TransientModule;
        std::filesystem::path m_TransientConfigFile;
    };

    struct GameplayEvent final
    {
        std::string m_Name;
        std::string m_Subject;
        std::string m_Value;
        std::uint64_t m_Step = 0;
        std::optional<Ant::Math::Vector3> m_Position;
    };

    struct GameplaySnapshot final
    {
        std::uint64_t m_Steps = 0;
        std::string m_Scene;
        Ant::Math::Vector3 m_Position;
        double m_Yaw = 0;
        double m_Pitch = 0;
        std::size_t m_ManagedComponents = 0;
        bool m_bRestored = false;
        bool m_bReplayFinished = false;
        std::uint64_t m_LiveMovementSteps = 0;
        std::uint64_t m_LiveLookSteps = 0;
        Ant::Math::Vector3 m_CameraPosition{};
        double m_Heading = 0;
        bool m_bGrounded = false;
    };

    struct GameplayStepObservation final
    {
        Ant::Scene::ActorHandle m_BlockingActor;
        Ant::Math::Vector3 m_BlockingNormal{};
        Ant::Scene::ActorHandle m_InteractionRayHit;
        Ant::Scene::ActorHandle m_InteractedWith;
        bool m_bGrounded = false;
        bool m_bSteppedUp = false;
        Ant::Scene::ActorHandle m_Support;
        Ant::Math::Vector3 m_Velocity{};
        Ant::Math::Vector3 m_SupportDelta{};
    };

    struct AnimationSummary
    {
        std::uint64_t m_PoseSamples=0, m_Skipped=0, m_Contacts=0, m_Markers=0, m_Resumed=0;
        std::size_t m_Active=0, m_Joints=0;
        double m_MaxCorrection=0, m_SampleMilliseconds=0;
    };

    struct GameplayBodyObservation
    {
        Ant::Scene::SceneObjectId m_Id;
        Ant::Math::Vector3 m_Position;
        Ant::Math::Vector3 m_LinearVelocity;
        Ant::Math::Quaternion m_Rotation;
        bool m_bSleeping;
        bool m_bKinematic;
        bool m_bResident;
    };

    struct GameplayPrefabAsset final
    {
        Ant::Asset::AssetId m_Id;
        Ant::SharedPtr<const Ant::Serialization::PrefabDocument> m_Document;
        // The binder owns the asset acquisitions for as long as the actor uses them.
        std::function<void(Ant::Scene::Actor&)> m_BindAssets;
    };

    class GameplaySession final
    {
      public:
        using SceneRequest = std::function<Ant::Status(std::string_view)>;
        using PrefetchCancellation = std::function<void()>;
        using PrefabSource = std::function<GameplayPrefabAsset(std::string_view)>;
        struct RegionAccess final
        {
            std::vector<std::string> m_Declared;
            std::function<std::vector<std::string>()> m_Active;
            std::function<std::optional<std::string>(Ant::Scene::ActorHandle)> m_Owner;
        };

        GameplaySession(Ant::Scene::World& world, const std::filesystem::path& packageRoot,
                        const GameplayOptions& options, SceneRequest sceneRequest,
                        SceneRequest prefetchRequest = {},
                        PrefetchCancellation cancelPrefetch = {}, PrefabSource prefabSource = {},
                        RegionAccess regionAccess = {},
                        const Ant::Asset::IRenderAssetResolver* collisionAssets = nullptr);
        ~GameplaySession();
        GameplaySession(const GameplaySession&) = delete;
        GameplaySession& operator=(const GameplaySession&) = delete;

        [[nodiscard]] Ant::Status ActivateScene(std::string_view sceneId,
                                                std::string_view legacyBindingDigest = {});
        void DeactivateScene();
        [[nodiscard]] Ant::Status RequestResumeScene();
        [[nodiscard]] std::vector<std::string> TakeSavedRegions();
        void BindRegionActor(Ant::Scene::Actor& actor);
        void ValidateRegionActor(const Ant::Scene::Actor& actor) const;
        [[nodiscard]] std::vector<Ant::Scene::ActorHandle> PublishRegion(
            const std::function<std::vector<Ant::Scene::ActorHandle>()>& publish);
        void PruneRegionActors();
        [[nodiscard]] Ant::Status Tick(double renderDelta);
        [[nodiscard]] Ant::Status SetNextFixedInput(GameplayActions input);
        [[nodiscard]] Ant::Status Finish();
        [[nodiscard]] Ant::Status CheckScripts() const;

        [[nodiscard]] bool HandleInput(const Ant::Application::InputEvent& event,
                                       GameplayInputFeedback* feedback = nullptr);
        void SetUiInputCapture(bool captured);
        void SetPaused(bool paused);
        void RequestSingleStep();
        void SetVolume(double value);

        [[nodiscard]] bool IsPaused() const noexcept;
        [[nodiscard]] const GameMenu& GetMenu() const noexcept;
        [[nodiscard]] const UserControls& GetUserControls() const noexcept;
        [[nodiscard]] std::optional<Ant::Math::Vector3> GetEmitterPosition(std::string_view owner) const;
        [[nodiscard]] std::string GetBindingName(GameplayBinding binding) const;
        [[nodiscard]] std::vector<GameplayBodyObservation> GetPhysicsBodies() const;
        [[nodiscard]] double GetVolume() const noexcept;
        [[nodiscard]] std::string_view GetPrompt() const noexcept;
        // Events produced since the last outer tick, including any scene publication before this
        // tick.
        [[nodiscard]] std::span<const GameplayEvent> GetEvents() const noexcept;
        [[nodiscard]] std::span<const GameplayEvent> GetEventHistory() const noexcept;
        [[nodiscard]] std::uint64_t GetDiscardedEventCount() const noexcept;
        [[nodiscard]] const GameplayQueries& GetQueries() const noexcept;
        [[nodiscard]] GameplaySnapshot GetSnapshot(bool readManagedCount = true) const;
        [[nodiscard]] std::size_t GetLiveManagedComponentCount() const noexcept;
        [[nodiscard]] GameplayStepObservation GetLastStepObservation() const noexcept;
        [[nodiscard]] Ant::Math::Vector3 GetPlayerEyePosition() const noexcept;
        [[nodiscard]] std::optional<GameplayHit> GetInteractionHit() const;
        [[nodiscard]] bool CanPush(Ant::Scene::ActorHandle actor) const;
        [[nodiscard]] AnimationSummary GetAnimationSummary() const;
        [[nodiscard]] GameplayCapsule GetPlayerCapsule() const noexcept;
        [[nodiscard]] GameplayActions GetLastActions() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetManagedHostPath() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetManagedDotnetRoot() const noexcept;
        [[nodiscard]] std::string_view GetManagedRuntime() const noexcept;

      private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
} // namespace Ant::Game
