#include "PhysicsWorld.h"
#include "GameplayPhysics.h"
#include "Actor.h"
#include "BoxColliderComponent.h"
#include "SceneComponent.h"
#include "World.h"

#include <catch_amalgamated.hpp>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
    using namespace Ant::Physics;
    using Ant::Math::Vector3;

    BodyId Id(std::uint32_t n)
    {
        return BodyId::Create(Ant::Guid{0, 0, 0, n}).GetValue();
    }

    void Simulate(PhysicsWorld& world, int steps)
    {
        for (int i = 0; i < steps; ++i) world.Step();
    }
}

TEST_CASE("Boxes drop in metres, stack, sleep and wake on push", "[Physics]")
{
    PhysicsWorld world;
    world.AddBox({Id(1), Motion::Static, {{0, 0, -0.1}}, {10, 10, 0.1}});
    world.AddBox({Id(2), Motion::Dynamic, {{0, 0, 2}}, {0.3, 0.3, 0.3}, 2});
    world.AddBox({Id(3), Motion::Dynamic, {{0, 0, 3}}, {0.3, 0.3, 0.3}, 2});
    Simulate(world, 15);
    CHECK(world.Read(Id(2)).m_Pose.m_Position.Z() == Catch::Approx(1.68).margin(0.02));
    Simulate(world, 285);
    const auto lower = world.Read(Id(2));
    const auto upper = world.Read(Id(3));
    CHECK(lower.m_bSleeping);
    CHECK(upper.m_bSleeping);
    CHECK(lower.m_Pose.m_Position.Z() == Catch::Approx(0.3).margin(0.02));
    CHECK(upper.m_Pose.m_Position.Z() == Catch::Approx(0.9).margin(0.035));
    world.Impulse(Id(3), {6, 0, 0}, upper.m_Pose.m_Position);
    CHECK_FALSE(world.Read(Id(3)).m_bSleeping);
    CHECK(world.Read(Id(3)).m_LinearVelocity.X() == Catch::Approx(3));
    Simulate(world, 60);
    CHECK(world.Read(Id(3)).m_Pose.m_Position.X() > 0.4);
    world.Restore(Id(3), upper);
    CHECK(world.Read(Id(3)).m_Pose.m_Position.Equals(upper.m_Pose.m_Position, 1e-7));
    CHECK(world.Read(Id(3)).m_bSleeping);
}

TEST_CASE("Hinge keeps its world pivot and limits swing, including after removal and recreation", "[Physics]")
{
    PhysicsWorld world;
    BoxBody gate{Id(1), Motion::Dynamic, {{1, 0, 1}}, {1, 0.04, 0.4}, 3};
    gate.m_Hinge = Hinge{{0, 0, 1}, {0, 0, 1}, 45, 0.07};
    std::vector<Vector3> trace;
    for (int pass = 0; pass < 2; ++pass)
    {
        world.AddBox(gate);
        world.Impulse(Id(1), {0, 5, 0}, {1.8, 0, 1});
        double maximum = 0;
        for (int frame = 0; frame < 180; ++frame)
        {
            world.Step();
            const auto pose = world.Read(Id(1)).m_Pose;
            const auto axis = pose.m_Rotation.RotateVector(Vector3::UnitX());
            maximum = std::max(maximum, std::abs(std::atan2(axis.Y(), axis.X())));
            CAPTURE(pass, frame);
            CHECK((pose.m_Position - axis - Vector3::UnitZ()).Length() < 0.007);
            if (!pass) trace.push_back(pose.m_Position);
            else CHECK(trace.at(frame).Equals(pose.m_Position, 1e-6));
        }
        CHECK(maximum > 0.73);
        CHECK(maximum < 0.84);
        CHECK(world.Remove(Id(1)));
        CHECK_FALSE(world.Remove(Id(1)));
        CHECK(world.Count() == 0);
    }
}

TEST_CASE("Kinematic platform transfers motion and only its own world simulates", "[Physics]")
{
    PhysicsWorld lift, empty;
    lift.AddBox({Id(1), Motion::Kinematic, {{0, 0, -0.1}}, {1, 1, 0.1}});
    lift.AddBox({Id(2), Motion::Dynamic, {{0, 0, 0.21}}, {0.2, 0.2, 0.2}});
    Simulate(lift, 90);
    for (int step = 1; step <= 90; ++step)
    {
        lift.Drive(Id(1), {{0, 0, -0.1 + step / 120.0}});
        lift.Step();
    }
    CHECK(lift.Read(Id(1)).m_Pose.m_Position.Z() == Catch::Approx(0.65).margin(1e-5));
    CHECK(lift.Read(Id(2)).m_Pose.m_Position.Z() == Catch::Approx(0.95).margin(0.025));
    CHECK(empty.Count() == 0);
    REQUIRE(lift.Remove(Id(1)));
    lift.Impulse(Id(2), {0, 0, -0.1}, lift.Read(Id(2)).m_Pose.m_Position);
    Simulate(lift, 60);
    CHECK(lift.Read(Id(2)).m_Pose.m_Position.Z() < -2);
}

TEST_CASE("Invalid shape and constraint input cannot corrupt a world", "[Physics]")
{
    PhysicsWorld world;
    BoxBody body{Id(1), Motion::Dynamic};
    body.m_MassKg = 0;
    CHECK_THROWS_AS(world.AddBox(body), std::invalid_argument);
    body.m_MassKg = 1;
    body.m_Hinge = Hinge{{}, {}};
    CHECK_THROWS_AS(world.AddBox(body), std::invalid_argument);
    body.m_Hinge.reset();
    body.m_HalfExtents = {0.2, std::numeric_limits<double>::quiet_NaN(), 0.2};
    CHECK_THROWS_AS(world.AddBox(body), std::invalid_argument);
    CHECK(world.Count() == 0);
    body.m_HalfExtents = {0.2, 0.2, 0.2};
    world.AddBox(body);
    CHECK_THROWS_AS(world.AddBox(body), std::invalid_argument);
    CHECK_THROWS_AS(world.Drive(body.m_Id, {}), std::invalid_argument);
    CHECK(world.Count() == 1);
}

TEST_CASE("A streamed triangle surface supports a falling box until the tile retires", "[Physics]")
{
    PhysicsWorld world;
    const Vector3 corner{1e6,1e6,1.5};
    const auto x = Vector3::UnitX() * 4, y = Vector3::UnitY() * 4;
    std::array<PhysicsWorld::Triangle,2> quad{{
        {corner,corner+x,corner+x+y}, {corner,corner+x+y,corner+y}
    }};
    world.AddSurface(Id(1),quad);
    world.AddBox({Id(2),Motion::Dynamic,{{1e6+2,1e6+2,3}},{.3,.3,.3}});
    Simulate(world,150);
    const auto pose = world.Read(Id(2)).m_Pose;
    CHECK(pose.m_Position.Z() == Catch::Approx(1.8).margin(.02));
    REQUIRE(world.Remove(Id(1)));
    world.Impulse(Id(2),{0,0,-.01},pose.m_Position);
    Simulate(world,40);
    CHECK(world.Read(Id(2)).m_Pose.m_Position.Z() < 0);
}

TEST_CASE("Rigid scene bindings retire handles and checkpoint dynamic and kinematic state by ID", "[Physics]")
{
    using namespace Ant::Game::Private;
    using namespace Ant::Scene;
    World world;
    GameplayPhysics simulation;
    const auto spawn = [&](int motion, double height) {
        auto& actor = *world.ResolveActor(world.SpawnActor("Body"));
        auto& root = actor.AddComponent<SceneComponent>();
        actor.SetActorLocation({0,0,height});
        auto& box = actor.AddComponent<BoxColliderComponent>();
        box.AttachTo(root);
        REQUIRE(box.SetSettings({.m_HalfExtents = {0.3, 0.3, 0.3}}));
        auto& body = actor.AddComponent<RigidBodyComponent>();
        RigidBodySettings settings;
        settings.m_Motion = motion;
        if (motion == 1) settings.m_Travel = {0,0,0.36};
        REQUIRE(body.SetSettings(settings));
        return std::pair{actor.GetHandle(), body.GetSceneObjectId()};
    };
    const auto [platform, platformId] = spawn(1, -0.3);
    const auto [box, boxId] = spawn(2, 1);
    for (int i=0; i<90; ++i) simulation.Step(world);
    REQUIRE(simulation.Count() == 2);
    CHECK(simulation.Travel(platform).Z() > 0);
    CHECK(simulation.CanPush(box));
    CHECK(simulation.Push(box, {1,0,0}, world.ResolveActor(box)->GetActorLocation(), 1.5));
    CHECK_FALSE(simulation.CanPush(platform));
    const auto snapshot = simulation.Snapshot();
    CHECK(snapshot.at(boxId).m_State.m_LinearVelocity.X() > 1.4);
    CHECK(snapshot.at(platformId).m_Phase == Catch::Approx(0.25));
    REQUIRE(world.DestroyActor(box));
    simulation.Prune(world);
    CHECK(simulation.Count() == 1);
    CHECK_FALSE(simulation.CanPush(box));
    CHECK_FALSE(simulation.IsResident(boxId));
    const auto retired = simulation.Snapshot();
    REQUIRE(retired.size() == 2);
    const auto [other, otherId] = spawn(2, 2.5);
    simulation.Step(world);
    CHECK(other != box);
    CHECK(otherId != boxId);
    CHECK(world.ResolveActor(other)->GetActorLocation().Z() > 2.4);

    const auto file = std::filesystem::current_path() / ("Physics-" + Ant::Guid::NewGuid().ToString() + ".json");
    struct ScopedFile
    {
        std::filesystem::path m_File;
        ~ScopedFile() { std::error_code error; std::filesystem::remove(m_File, error); }
    } cleanup{file};
    GameplaySave save;
    save.m_Scene = "5e92d69a-de75-4577-88e1-e9fb2bb2cb27";
    save.m_Player = Id(91);
    save.m_Bodies = retired;
    save.m_Velocity = {1.2,-0.42,0.1};
    SceneDefinitions scenes;
    scenes[save.m_Scene].m_Player = save.m_Player;
    WriteGameplaySave(file,save);
    const auto restored = ReadGameplaySave(file,scenes);
    CHECK(restored.m_Bodies.size() == 2);
    CHECK(restored.m_Bodies.at(platformId).m_Phase == Catch::Approx(0.25));
    CHECK(restored.m_Velocity.Equals(save.m_Velocity,1e-7));
    CHECK(restored.m_Bodies.at(boxId).m_State.m_LinearVelocity.Equals(
        retired.at(boxId).m_State.m_LinearVelocity, 1e-7));
    save.m_Bodies[boxId].m_State.m_Pose.m_Rotation = {0,0,0,0};
    WriteGameplaySave(file,save);
    CHECK_THROWS_AS(ReadGameplaySave(file,scenes), std::runtime_error);
}
