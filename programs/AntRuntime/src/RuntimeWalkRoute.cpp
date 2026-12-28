#include "RuntimeWalkRoute.h"

#include "AssetImporter.h"
#include "GameplayClock.h"
#include "IO/NativeIoPath.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <stdexcept>

namespace Ant::Game
{
    using Ant::Json::Value;
    using Ant::Json::ValueType;
    using Math::Vector3;

    namespace
    {
        constexpr double TurnPerStep = 15;
        constexpr double AimTolerance = 0.8;
        constexpr auto BlockedSteps = GameplayClock::SimulationsPerSecond * 2;
        constexpr double RadiansToDegrees = 180.0 / std::numbers::pi;

        const Value::Object& ReadObject(const Value& value)
        {
            if (value.GetType() != ValueType::Object) throw std::runtime_error("expected a walk route object");
            return value.GetObject();
        }

        std::string ReadText(const Value& value, bool allowEmpty = false)
        {
            if (value.GetType() != ValueType::String || (!allowEmpty && value.GetString().empty()) ||
                value.GetString().size() > 512 || value.GetString().find('\0') != std::string::npos)
                throw std::runtime_error("invalid walk route text");
            return value.GetString();
        }

        double ReadNumber(const Value& value, double minimum, double maximum)
        {
            double number;
            switch (value.GetType())
            {
            case ValueType::Number: number = value.GetNumber(); break;
            case ValueType::Integer: number = static_cast<double>(value.GetInteger()); break;
            case ValueType::UnsignedInteger: number = static_cast<double>(value.GetUnsignedInteger()); break;
            default: throw std::runtime_error("expected a walk route number");
            }
            if (!std::isfinite(number) || number < minimum || number > maximum)
                throw std::runtime_error("walk route number is outside its limits");
            return number;
        }

        Vector3 ReadVector(const Value& value)
        {
            if (value.GetType() != ValueType::Array || value.GetArray().size() != 3)
                throw std::runtime_error("walk route position requires three coordinates");
            const auto& values = value.GetArray();
            return {ReadNumber(values[0], -1e8, 1e8), ReadNumber(values[1], -1e8, 1e8),
                    ReadNumber(values[2], -1e8, 1e8)};
        }

        Value VectorValue(const Vector3& value)
        {
            return Value::FromArray({Value::FromDouble(value.X()), Value::FromDouble(value.Y()), Value::FromDouble(value.Z())});
        }

        double HorizontalLength(const Vector3& offset) { return std::hypot(offset.X(), offset.Y()); }
        double Milliseconds(std::chrono::steady_clock::duration elapsed)
        {
            return std::chrono::duration<double, std::milli>(elapsed).count();
        }

        bool Aim(GameplayActions& actions, const GameplaySnapshot& view, const Vector3& target)
        {
            const double yaw = std::atan2(target.Y(), target.X()) * RadiansToDegrees;
            const double pitch = std::clamp(std::atan2(target.Z(), HorizontalLength(target)) * RadiansToDegrees, -85.0, 85.0);
            const double deltaYaw = std::remainder(yaw - view.m_Yaw, 360.0);
            const double deltaPitch = pitch - view.m_Pitch;
            const auto counts = [](double degrees) {
                return static_cast<int>(std::lround(std::clamp(degrees, -TurnPerStep, TurnPerStep) / GameplayLookDegreesPerCount));
            };
            actions.m_LookX = counts(deltaYaw);
            actions.m_LookY = counts(-deltaPitch);
            return std::abs(deltaYaw) <= AimTolerance && std::abs(deltaPitch) <= AimTolerance;
        }

        std::string ActorIdentity(const GameInstance& game, Scene::ActorHandle handle)
        {
            const auto* actor = game.GetWorld().ResolveActor(handle);
            return actor ? actor->GetSceneObjectId().ToString() : std::string{};
        }

        std::string ActorDiagnostic(const GameInstance& game, Scene::ActorHandle handle)
        {
            const auto* actor = game.GetWorld().ResolveActor(handle);
            return actor ? actor->GetDebugLabel() + " (" + actor->GetSceneObjectId().ToString() + ")" : std::string{};
        }

        bool Matches(const WalkEventExpectation& expectation, const GameplayEvent& event)
        {
            return expectation.m_Name == event.m_Name && (!expectation.m_Subject || expectation.m_Subject == event.m_Subject) &&
                (!expectation.m_Value || expectation.m_Value == event.m_Value);
        }
    }

    std::vector<WalkWaypoint> ReadWalkRoute(const std::filesystem::path& path)
    {
        const auto content = Asset::ReadAssetSourceFile(Core::ToNativeIoPath(path));
        if (!content) throw std::runtime_error(content.GetError());
        if (content.GetValue().size() > 2 * 1024 * 1024) throw std::runtime_error("walk route exceeds 2 MiB");
        const auto value = Json::Parse(content.GetValue(), path.string());
        if (!value) throw std::runtime_error("invalid walk route: " + value.GetError().m_Message);
        const auto& root = ReadObject(value.GetValue());
        const auto version = root.at("Version").ReadInt();
        const auto& entries = root.at("Waypoints");
        if (!version || version.GetValue() != 1 || root.size() != 2 || entries.GetType() != ValueType::Array ||
            entries.GetArray().empty() || entries.GetArray().size() > 1024)
            throw std::runtime_error("unsupported walk route format or waypoint count");

        std::set<std::string> names;
        std::vector<WalkWaypoint> points;
        for (const auto& entry : entries.GetArray())
        {
            WalkWaypoint point;
            const auto& fields = ReadObject(entry);
            point.m_Name = ReadText(fields.at("Name"));
            point.m_Feet = ReadVector(fields.at("Feet"));
            if (!names.insert(point.m_Name).second) throw std::runtime_error("duplicate walk waypoint " + point.m_Name);
            for (const auto& [key, value] : fields)
            {
                if (key == "Name" || key == "Feet") continue;
                if (key == "Radius") point.m_Radius = ReadNumber(value, 0.05, 10);
                else if (key == "HeightTolerance") point.m_HeightTolerance = ReadNumber(value, 0.01, 10);
                else if (key == "TimeoutSeconds") point.m_TimeoutSeconds = ReadNumber(value, 0.1, 600);
                else if (key == "RequireRegion") point.m_RegionReference = ReadText(value);
                else if (key == "LookAt") point.m_LookAt = ReadVector(value);
                else if (key == "Interact" && value.GetType() == ValueType::Bool) point.m_bInteract = value.GetBool();
                else if (key == "InteractActor")
                {
                    if (!Scene::SceneObjectId::TryParse(ReadText(value), point.m_InteractActor))
                        throw std::runtime_error("invalid InteractActor in " + point.m_Name);
                }
                else if (key == "ExpectEvent")
                {
                    const auto& event = ReadObject(value);
                    WalkEventExpectation expected{ReadText(event.at("Name"))};
                    for (const auto& [field, data] : event)
                    {
                        if (field == "Name") continue;
                        if (field == "Subject") expected.m_Subject = ReadText(data, true);
                        else if (field == "Value") expected.m_Value = ReadText(data, true);
                        else throw std::runtime_error("unknown walk event field " + field);
                    }
                    point.m_ExpectEvent = std::move(expected);
                }
                else if (key == "Checkpoint")
                {
                    const auto checkpoint = ReadText(value);
                    if (checkpoint == "save") point.m_Checkpoint = WalkCheckpoint::Save;
                    else if (checkpoint == "restore") point.m_Checkpoint = WalkCheckpoint::Restore;
                    else throw std::runtime_error("Checkpoint must be save or restore");
                }
                else throw std::runtime_error("unknown or invalid walk waypoint field " + key);
            }
            if (!point.m_bInteract && (point.m_InteractActor.IsValid() || point.m_Checkpoint == WalkCheckpoint::Save))
                throw std::runtime_error("InteractActor and Checkpoint save require an Interact action on " + point.m_Name);
            points.push_back(std::move(point));
        }
        return points;
    }

    RuntimeWalkRoute::RuntimeWalkRoute(GameInstance& game, const std::vector<WalkWaypoint>& points, bool waitRegions)
        : m_Game(game), m_Gameplay(*game.GetGameplay()), m_Waypoints(points), m_bWaitRegions(waitRegions)
    {
        for (const auto& point : points)
            m_RequiredRegions.push_back(point.m_RegionReference.empty() ? Asset::AssetId{} :
                                        game.ResolveRegionReference(point.m_RegionReference));
    }

    bool RuntimeWalkRoute::IsComplete() const noexcept { return m_Current == m_Waypoints.size(); }

    Ant::Status RuntimeWalkRoute::Failure(std::string reason)
    {
        m_Error = m_Waypoints[m_Current].m_Name + ": " + std::move(reason);
        return Ant::Status::Failure(m_Error);
    }

    Ant::Status RuntimeWalkRoute::BeforeFrame() try
    {
        if (IsComplete()) return Ant::Status::Success();
        const auto& point = m_Waypoints[m_Current];
        m_Before = m_Gameplay.GetSnapshot();
        m_Actions = {};
        m_Run.m_bReached = false;
        const auto now = Clock::now();
        if (m_Run.m_Start == WallTime{})
        {
            m_Run.m_Start = now;
            m_Run.m_LastStep = now;
            m_Run.m_StartStep = m_Before.m_Steps;
            m_Run.m_StartBlockingUs = m_Game.GetStreamStats().m_BlockingWaitMicroseconds;
            m_Run.m_From = m_Before.m_Position;
        }
        if (m_Game.HasPendingScene() && Milliseconds(now - m_Run.m_LastStep) > point.m_TimeoutSeconds * 1000)
            return Failure("pending gameplay scene timed out");
        const auto offset = point.m_Feet - m_Before.m_Position;
        const auto needRegion = m_RequiredRegions[m_Current];
        const auto active = needRegion.IsPersistent() ? m_Game.GetActiveRegions() : std::vector<Asset::AssetId>{};
        const bool atFeet = HorizontalLength(offset) <= point.m_Radius && std::abs(offset.Z()) <= point.m_HeightTolerance;
        const bool pendingRegion = atFeet && needRegion.IsPersistent() && std::ranges::find(active, needRegion) == active.end();
        if (pendingRegion)
        {
            if (m_Run.m_RegionWaitStart == WallTime{}) m_Run.m_RegionWaitStart = now;
            m_Run.m_Reason = "waiting for region " + needRegion.ToString();
            if (const auto error = m_Game.GetRegionError(needRegion); !error.empty()) return Failure(std::string(error));
            if (Milliseconds(m_Run.m_RegionWait + (now - m_Run.m_RegionWaitStart)) > point.m_TimeoutSeconds * 1000)
                return Failure(m_Run.m_Reason + " timed out");
            return m_Gameplay.SetNextFixedInput(m_Actions);
        }
        if (m_Run.m_RegionWaitStart != WallTime{})
        {
            m_Run.m_RegionWait += now - m_Run.m_RegionWaitStart;
            m_Run.m_RegionWaitStart = {};
        }
        if (m_Before.m_Steps - m_Run.m_StartStep - m_Run.m_WaitSteps >=
            point.m_TimeoutSeconds * GameplayClock::SimulationsPerSecond)
            return Failure(m_Run.m_Reason.empty() ? "waypoint timed out" : m_Run.m_Reason + " timed out");

        if (HorizontalLength(offset) > point.m_Radius)
        {
            const double bearing = std::atan2(offset.Y(), offset.X()) * RadiansToDegrees;
            const double turn = std::remainder(bearing - m_Before.m_Yaw, 360.0);
            (void)Aim(m_Actions, m_Before, {offset.X(), offset.Y(), 0});
            if (std::abs(turn) <= 35) m_Actions.m_MoveForward = 1;
            m_Run.m_Reason = "walking to waypoint";
        }
        else if (!atFeet || !m_Gameplay.GetLastStepObservation().m_bGrounded)
            m_Run.m_Reason = "waiting for grounded feet within the waypoint height tolerance";
        else
        {
            std::optional<Vector3> aim = point.m_LookAt;
            Scene::ActorHandle expected;
            if (point.m_InteractActor.IsValid() && !m_Run.m_bPressed)
            {
                const auto actor = m_Game.GetWorld().GetSceneObjectRegistry().ResolveActor(point.m_InteractActor);
                if (actor.IsResolved()) expected = actor.m_Actor->GetHandle();
                if (!expected.IsValid())
                    m_Run.m_Reason = "waiting for interaction actor " + point.m_InteractActor.ToString();
                else if (!aim)
                {
                    aim = m_Gameplay.GetQueries().InteractionCenter(expected, m_Gameplay.GetPlayerEyePosition());
                    if (!aim && m_Gameplay.CanPush(expected)) aim = actor.m_Actor->GetActorLocation();
                    if (!aim) m_Run.m_Reason = "actor has no enabled interaction box " + point.m_InteractActor.ToString();
                }
                if (!expected.IsValid() || !aim) return m_Gameplay.SetNextFixedInput(m_Actions);
            }
            const auto look = aim ? *aim - m_Gameplay.GetPlayerEyePosition() : Vector3{};
            if (aim && !look.IsNearlyZero() && !Aim(m_Actions, m_Before, look))
                m_Run.m_Reason = "aiming at the waypoint interaction target";
            else if (point.m_bInteract && !m_Run.m_bPressed)
            {
                const auto hit = m_Gameplay.GetInteractionHit();
                if (hit && (hit->m_Kind == CollisionKind::Interact || m_Gameplay.CanPush(hit->m_Actor)) &&
                    (!expected.IsValid() || expected == hit->m_Actor))
                {
                    m_Actions.m_bInteract = true;
                    m_Run.m_bReached = true;
                }
                else if (hit)
                    m_Run.m_Reason = "interaction ray obstructed by " + ActorDiagnostic(m_Game, hit->m_Actor);
                else
                    m_Run.m_Reason = "interaction ray found no target in gameplay range";
            }
            else
                m_Run.m_bReached = true;
        }
        return m_Gameplay.SetNextFixedInput(m_Actions);
    }
    catch (const std::exception& error) { return Failure(error.what()); }

    Ant::Status RuntimeWalkRoute::AfterFrame() try
    {
        if (IsComplete()) return Ant::Status::Success();
        const auto& point = m_Waypoints[m_Current];
        const auto view = m_Gameplay.GetSnapshot();
        if (view.m_Steps == m_Before.m_Steps) return Ant::Status::Success();
        if (view.m_Steps != m_Before.m_Steps + 1) return Failure("walk route requires one fixed step per frame");
        m_Run.m_LastStep = Clock::now();
        const auto observation = m_Gameplay.GetLastStepObservation();
        const double moved = HorizontalLength(view.m_Position - m_Before.m_Position);
        m_Run.m_TraveledMeters += moved;
        if (m_Run.m_RegionWaitStart != WallTime{}) ++m_Run.m_WaitSteps;
        if (observation.m_bSteppedUp) ++m_Run.m_StepsUp;
        if (observation.m_BlockingActor.IsValid())
        {
            ++m_Run.m_BlockingSteps;
            m_Run.m_BlockingActor = ActorDiagnostic(m_Game, observation.m_BlockingActor);
            m_Run.m_BlockNormal = observation.m_BlockingNormal;
        }
        const bool stalled = m_Actions.m_MoveForward && observation.m_BlockingActor.IsValid() &&
            HorizontalLength(point.m_Feet - view.m_Position) + 0.003 >= HorizontalLength(point.m_Feet - m_Before.m_Position);
        m_Run.m_StalledSteps = stalled ? m_Run.m_StalledSteps + 1 : 0;
        if (m_Run.m_StalledSteps >= BlockedSteps) return Failure("movement blocked by " + m_Run.m_BlockingActor);

        if (m_Actions.m_bInteract)
        {
            m_Run.m_bPressed = true;
            m_Run.m_InteractionActor = ActorIdentity(m_Game, observation.m_InteractedWith);
            if (!point.m_InteractActor.IsValid() ? m_Run.m_InteractionActor.empty() :
                m_Run.m_InteractionActor != point.m_InteractActor.ToString())
                return Failure("normal interaction ray did not reach the requested actor: " +
                               ActorDiagnostic(m_Game, observation.m_InteractionRayHit));
        }
        for (const auto& event : m_Gameplay.GetEvents())
        {
            const bool expected = point.m_ExpectEvent && Matches(*point.m_ExpectEvent, event) &&
                (!point.m_bInteract || m_Run.m_bPressed);
            // A background commit from a different actor can finish while
            // aiming at this waypoint. Only the requested checkpoint counts.
            const bool saved = event.m_Name == "CheckpointSaved" && m_Run.m_bPressed &&
                event.m_Subject == m_Run.m_InteractionActor;
            m_Run.m_bExpectedEvent |= expected;
            m_Run.m_bSaved |= saved;
            if (expected || saved || event.m_Name == "CheckpointRestored")
                m_Run.m_Events.push_back(Value::FromObject({{"name", Value::FromString(event.m_Name)},
                    {"subject", Value::FromString(event.m_Subject)}, {"value", Value::FromString(event.m_Value)},
                    {"step", Value::FromUInt64(event.m_Step)}}));
        }
        if (!m_Run.m_bReached || !observation.m_bGrounded ||
            HorizontalLength(point.m_Feet - view.m_Position) > point.m_Radius ||
            std::abs(point.m_Feet.Z() - view.m_Position.Z()) > point.m_HeightTolerance ||
            (point.m_bInteract && !m_Run.m_bPressed)) return Ant::Status::Success();
        if (point.m_ExpectEvent && !m_Run.m_bExpectedEvent)
        {
            m_Run.m_Reason = "waiting for gameplay event " + point.m_ExpectEvent->m_Name;
            return Ant::Status::Success();
        }
        if (point.m_Checkpoint == WalkCheckpoint::Save && !m_Run.m_bSaved)
        {
            m_Run.m_Reason = "waiting for the gameplay checkpoint to be saved";
            return Ant::Status::Success();
        }
        if (point.m_Checkpoint == WalkCheckpoint::Restore && !view.m_bRestored)
            return Failure("the gameplay checkpoint was not restored");
        m_Completed.push_back(DescribeWaypoint(view, true));
        ++m_Current;
        m_Run = {};
        return Ant::Status::Success();
    }
    catch (const std::exception& error) { return Failure(error.what()); }

    Value RuntimeWalkRoute::DescribeWaypoint(const GameplaySnapshot& view, bool passed) const
    {
        const auto& point = m_Waypoints[m_Current];
        const auto now = Clock::now();
        const auto waiting = m_Run.m_RegionWait + (m_Run.m_RegionWaitStart == WallTime{} ? Clock::duration{} : now - m_Run.m_RegionWaitStart);
        Value::Array regions;
        for (const auto id : m_Game.GetActiveRegions()) regions.push_back(Value::FromString(id.ToString()));
        return Value::FromObject({
            {"name", Value::FromString(point.m_Name)}, {"passed", Value::FromBool(passed)},
            {"scene", Value::FromString(view.m_Scene)},
            {"fromFeet", VectorValue(m_Run.m_From)}, {"goalFeet", VectorValue(point.m_Feet)},
            {"feet", VectorValue(view.m_Position)}, {"yaw", Value::FromDouble(view.m_Yaw)}, {"pitch", Value::FromDouble(view.m_Pitch)},
            {"grounded", Value::FromBool(m_Gameplay.GetLastStepObservation().m_bGrounded)},
            {"support", Value::FromString(ActorIdentity(m_Game, m_Gameplay.GetLastStepObservation().m_Support))},
            {"velocity", VectorValue(m_Gameplay.GetLastStepObservation().m_Velocity)},
            {"supportDelta", VectorValue(m_Gameplay.GetLastStepObservation().m_SupportDelta)},
            {"startStep", Value::FromUInt64(m_Run.m_StartStep)}, {"endStep", Value::FromUInt64(view.m_Steps)},
            {"simulationSeconds", Value::FromDouble((view.m_Steps - m_Run.m_StartStep) * GameplayClock::StepSeconds)},
            {"elapsedMs", Value::FromDouble(Milliseconds(now - m_Run.m_Start))},
            {"regionWaitMs", Value::FromDouble(Milliseconds(waiting))}, {"regionWaitSteps", Value::FromUInt64(m_Run.m_WaitSteps)},
            {"streamBlockingWaitUs", Value::FromUInt64(m_Game.GetStreamStats().m_BlockingWaitMicroseconds - m_Run.m_StartBlockingUs)},
            {"horizontalTravelMeters", Value::FromDouble(m_Run.m_TraveledMeters)},
            {"blockingSteps", Value::FromUInt64(m_Run.m_BlockingSteps)}, {"stepUps", Value::FromUInt64(m_Run.m_StepsUp)},
            {"lastBlocker", Value::FromString(m_Run.m_BlockingActor)}, {"lastBlockingNormal", VectorValue(m_Run.m_BlockNormal)},
            {"interactionActor", Value::FromString(m_Run.m_InteractionActor)}, {"interactPressed", Value::FromBool(m_Run.m_bPressed)},
            {"checkpointSaved", Value::FromBool(m_Run.m_bSaved)}, {"checkpointRestored", Value::FromBool(view.m_bRestored)},
            {"events", Value::FromArray(m_Run.m_Events)}, {"activeRegions", Value::FromArray(std::move(regions))},
            {"status", Value::FromString(passed ? "arrived" : m_Run.m_Reason)},
        });
    }

    Value RuntimeWalkRoute::Describe(std::string_view error) const
    {
        auto rows = m_Completed;
        if (!IsComplete() && m_Run.m_Start != WallTime{}) rows.push_back(DescribeWaypoint(m_Gameplay.GetSnapshot(), false));
        return Value::FromObject({
            {"version", Value::FromInt64(1)}, {"complete", Value::FromBool(IsComplete() && error.empty())},
            {"streamMode", Value::FromString(m_bWaitRegions ? "wait" : "async")},
            {"completed", Value::FromUInt64(m_Completed.size())}, {"total", Value::FromUInt64(m_Waypoints.size())},
            {"error", Value::FromString(std::string(error.empty() ? std::string_view(m_Error) : error))},
            {"waypoints", Value::FromArray(std::move(rows))},
        });
    }
}
