#pragma once

#include "GameInstance.h"
#include "Serialization/Json.h"

#include <chrono>

namespace Ant::Game
{
    struct WalkEventExpectation final
    {
        std::string m_Name;
        std::optional<std::string> m_Subject, m_Value;
    };

    enum class WalkCheckpoint { None, Save, Restore };

    struct WalkWaypoint final
    {
        std::string m_Name;
        Math::Vector3 m_Feet{};
        double m_Radius = 0.28;
        double m_HeightTolerance = 0.28;
        double m_TimeoutSeconds = 18;
        std::string m_RegionReference;
        std::optional<Math::Vector3> m_LookAt;
        bool m_bInteract = false;
        Scene::SceneObjectId m_InteractActor;
        std::optional<WalkEventExpectation> m_ExpectEvent;
        WalkCheckpoint m_Checkpoint = WalkCheckpoint::None;
    };

    [[nodiscard]] std::vector<WalkWaypoint> ReadWalkRoute(const std::filesystem::path& path);

    class RuntimeWalkRoute final
    {
    public:
        RuntimeWalkRoute(GameInstance& game, const std::vector<WalkWaypoint>& points, bool waitRegions);
        [[nodiscard]] Ant::Status BeforeFrame();
        [[nodiscard]] Ant::Status AfterFrame();
        [[nodiscard]] bool IsComplete() const noexcept;
        [[nodiscard]] Json::Value Describe(std::string_view error) const;

    private:
        using Clock = std::chrono::steady_clock;
        using WallTime = Clock::time_point;

        struct WaypointRun final
        {
            WallTime m_Start, m_LastStep, m_RegionWaitStart;
            Clock::duration m_RegionWait{};
            std::uint64_t m_StartStep = 0, m_WaitSteps = 0, m_StartBlockingUs = 0;
            std::uint64_t m_BlockingSteps = 0, m_StepsUp = 0, m_StalledSteps = 0;
            double m_TraveledMeters = 0;
            Math::Vector3 m_From, m_BlockNormal;
            std::string m_BlockingActor, m_InteractionActor, m_Reason;
            bool m_bReached = false, m_bPressed = false, m_bExpectedEvent = false, m_bSaved = false;
            Json::Value::Array m_Events;
        };

        [[nodiscard]] Json::Value DescribeWaypoint(const GameplaySnapshot& view, bool passed) const;
        [[nodiscard]] Ant::Status Failure(std::string reason);

        GameInstance& m_Game;
        GameplaySession& m_Gameplay;
        const std::vector<WalkWaypoint>& m_Waypoints;
        std::vector<Asset::AssetId> m_RequiredRegions;
        bool m_bWaitRegions;
        std::size_t m_Current = 0;
        WaypointRun m_Run;
        GameplaySnapshot m_Before;
        GameplayActions m_Actions;
        Json::Value::Array m_Completed;
        std::string m_Error;
    };
}
