#include "Actor.h"
#include "GameplayActions.h"
#include "GameplayClock.h"
#include "GameplayData.h"
#include "GameplayQueries.h"
#include "SceneComponent.h"
#include "World.h"

#include <catch_amalgamated.hpp>

namespace
{
    using Ant::Application::InputEvent;
    using Ant::Application::InputEventType;
    using Ant::Game::CollisionKind;
    using Ant::Math::Vector3;

    InputEvent Key(InputEventType type, std::uint32_t key, bool repeated = false)
    {
        return {.m_Type = type, .m_Key = {key, 0, repeated}};
    }

    Ant::Scene::ActorHandle ActorAt(Ant::Scene::World& world, const Vector3& position)
    {
        const auto handle = world.SpawnActor("Test collider");
        auto* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        actor->AddComponent<Ant::Scene::SceneComponent>();
        actor->SetActorLocation(position);
        return handle;
    }
} // namespace

TEST_CASE("Gameplay actions consume edges and release held input on context transitions",
          "[Gameplay][Input]")
{
    Ant::Game::GameplayInputRouter input;
    REQUIRE(input.Handle(Key(InputEventType::KeyDown, 'W')).m_bHandled);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown, 'E')).m_bHandled);
    REQUIRE(input.Handle({.m_Type = InputEventType::MouseDelta, .m_Mouse = {.m_X = 10, .m_Y = -7}})
                .m_bHandled);
    const auto first = input.Sample();
    CHECK(first.m_MoveForward == 1);
    CHECK(first.m_bInteract);
    CHECK(first.m_LookX == 10);
    CHECK(first.m_LookY == -7);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown, 'E', true)).m_bHandled);
    const auto held = input.Sample();
    CHECK(held.m_MoveForward == 1);
    CHECK_FALSE(held.m_bInteract);
    CHECK(held.m_LookX == 0);

    (void)input.Handle({.m_Type = InputEventType::FocusLost});
    CHECK(input.Sample().m_MoveForward == 0);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 'W')).m_bHandled);
    (void)input.Handle({.m_Type = InputEventType::FocusGained});
    (void)input.Handle(Key(InputEventType::KeyDown, 'W', true));
    CHECK(input.Sample().m_MoveForward == 0);

    (void)input.Handle(Key(InputEventType::KeyDown, 'W'));
    input.SetUiCaptured(true);
    CHECK(input.Sample().m_MoveForward == 0);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 'E')).m_bHandled);
    CHECK(input.Handle(Key(InputEventType::KeyDown, 0x1b)).m_Control ==
          Ant::Game::GameplayControl::Pause);
    input.SetUiCaptured(false);

    (void)input.Handle(Key(InputEventType::KeyDown, 'W'));
    input.SetPaused(true);
    CHECK(input.Sample().m_MoveForward == 0);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 'W')).m_bHandled);
    CHECK(input.Handle(Key(InputEventType::KeyDown, 0x79)).m_Control ==
          Ant::Game::GameplayControl::SingleStep);
    input.SetPaused(false);
    CHECK(input.Sample().m_MoveForward == 0);
    (void)input.Handle(Key(InputEventType::KeyDown, 'W'));
    CHECK(input.Sample().m_MoveForward == 1);
}

TEST_CASE("The fixed clock runs 60 simulation steps and discards paused wall time",
          "[Gameplay][Clock]")
{
    for (const int renderHz : {30, 60, 144})
    {
        Ant::Game::GameplayClock clock;
        int simulated = 0;
        for (int frame = 0; frame < renderHz; ++frame)
        {
            REQUIRE(clock.AddFrame(1.0 / renderHz));
            while (clock.ConsumeStep())
                ++simulated;
        }
        CHECK(simulated == 60);
    }

    Ant::Game::GameplayClock clock;
    REQUIRE(clock.AddFrame(Ant::Game::GameplayClock::StepSeconds / 2));
    REQUIRE(clock.SetPaused(true));
    REQUIRE(clock.AddFrame(10));
    CHECK_FALSE(clock.ConsumeStep());
    clock.RequestSingleStep();
    CHECK(clock.ConsumeStep());
    CHECK_FALSE(clock.ConsumeStep());
    CHECK_FALSE(clock.SetPaused(true));
    REQUIRE(clock.SetPaused(false));
    clock.RequestSingleStep();
    CHECK_FALSE(clock.ConsumeStep());
    REQUIRE(clock.AddFrame(Ant::Game::GameplayClock::StepSeconds));
    CHECK(clock.ConsumeStep());
    CHECK_FALSE(clock.ConsumeStep());
}

TEST_CASE("Project input remaps controls and clears every held binding on focus changes", "[Gameplay][Input]")
{
    const auto config = Ant::Game::Private::ReadVerifiedGameplayConfig(R"json({
        "version": 1,
        "input": { "forward": ["I", "Up"], "interact": ["F", "MouseRight"], "pause": ["P"] },
        "scenes": [
            {"id": "4da764ed-477b-479a-a3e9-329913a178b5",
             "player": "3b94399d-8f3c-459e-bda2-9b299eba230b",
             "camera": "4386a096-7024-468c-879d-6a9f9ba4ffc8", "colliders": [], "components": []}
        ]
    })json");
    Ant::Game::GameplayInputRouter input;
    input.SetBindings(config.m_Input);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 'W')).m_bHandled);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 'E')).m_bHandled);
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown, 0x1b)).m_bHandled);
    CHECK(input.Handle(Key(InputEventType::KeyDown, 'P')).m_Control == Ant::Game::GameplayControl::Pause);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown, 'I')).m_bHandled);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown, 0x26)).m_bHandled);
    REQUIRE(input.Handle(Key(InputEventType::KeyUp, 'I')).m_bHandled);
    CHECK(input.Sample().m_MoveForward == 1);
    CHECK(input.Handle(Key(InputEventType::KeyDown, 'F')).m_bHandled);
    CHECK(input.Sample().m_bInteract);
    CHECK_FALSE(input.Handle({.m_Type = InputEventType::MouseButtonDown, .m_Mouse = {.m_Button = 0}}).m_bHandled);
    CHECK(input.Handle({.m_Type = InputEventType::MouseButtonDown, .m_Mouse = {.m_Button = 1}}).m_bHandled);
    (void)input.Handle({.m_Type = InputEventType::FocusLost});
    (void)input.Handle({.m_Type = InputEventType::FocusGained});
    (void)input.Handle(Key(InputEventType::KeyDown, 0x26, true));
    const auto cleared = input.Sample();
    CHECK(cleared.m_MoveForward == 0);
    CHECK_FALSE(cleared.m_bInteract);
}

TEST_CASE("User audio settings use a separate atomic file and survive reopening", "[Gameplay][Settings]")
{
    const auto directory = std::filesystem::current_path() / ("GameplaySettings-" + Ant::Guid::NewGuid().ToString());
    struct OwnedTestDirectory
    {
        std::filesystem::path m_Path;
        ~OwnedTestDirectory()
        {
            std::error_code ignored;
            std::filesystem::remove_all(m_Path, ignored);
        }
    } cleanup{directory};
    const auto settings = directory / "settings.json";
    CHECK(Ant::Game::Private::ReadGameplayUserSettings(settings).m_Volume == 1);
    Ant::Game::Private::WriteGameplayUserSettings(settings, {0.37});
    CHECK(Ant::Game::Private::ReadGameplayUserSettings(settings).m_Volume == Catch::Approx(0.37));
    Ant::Game::Private::WriteGameplayUserSettings(settings, {0.68});
    CHECK(Ant::Game::Private::ReadGameplayUserSettings(settings).m_Volume == Catch::Approx(0.68));
    CHECK_FALSE(std::filesystem::exists(directory / "save.json"));
}

TEST_CASE("Gameplay world rays hit blockers and capsule sweeps preserve contact normals",
          "[Gameplay][Queries]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto floor = ActorAt(world, Vector3(0, 0, -0.5));
    const auto wall = ActorAt(world, Vector3(2, 0, 1));
    const auto interaction = ActorAt(world, Vector3(4, 0, 1.5));
    query.SetColliders({
        {floor, CollisionKind::Block, {}, Vector3(12, 12, 0.5)},
        {wall, CollisionKind::Block, {}, Vector3(0.1, 1, 1)},
        {interaction, CollisionKind::Interact, {}, Vector3(0.2, 0.2, 0.2)},
    });
    const auto all = static_cast<std::uint8_t>(CollisionKind::Block) |
                     static_cast<std::uint8_t>(CollisionKind::Interact);
    const auto ray = query.Raycast(Vector3(0, 0, 1.5), Vector3::ForwardVector(), 5,
                                   static_cast<std::uint8_t>(all));
    REQUIRE(ray);
    CHECK(ray->m_Actor == wall);
    CHECK(ray->m_Time == Catch::Approx(1.9));

    const Ant::Game::GameplayCapsule capsule{Vector3(0, 0, 0), 0.25, 1.8};
    const auto forward = query.SweepCapsule(capsule, Vector3(4, 0, 0));
    REQUIRE(forward);
    CHECK(forward->m_Actor == wall);
    CHECK(forward->m_Time == Catch::Approx((1.9 - 0.25) / 4));
    CHECK(forward->m_Normal.Equals(Vector3::BackwardVector(), 1e-12));

    const auto down = query.SweepCapsule(capsule, Vector3(0, 0, -1));
    REQUIRE(down);
    CHECK(down->m_Actor == floor);
    CHECK(down->m_Normal.Equals(Vector3::UpVector(), 1e-12));

    REQUIRE(query.SetBlocking(wall, false));
    CHECK_FALSE(query.SweepCapsule(capsule, Vector3(4, 0, 0)));
    const auto revealed = query.Raycast(Vector3(0, 0, 1.5), Vector3::ForwardVector(), 5,
                                        static_cast<std::uint8_t>(all));
    REQUIRE(revealed);
    CHECK(revealed->m_Actor == interaction);
}

TEST_CASE("Gameplay trigger overlap rejects removed and recycled actor handles",
          "[Gameplay][Queries][Lifecycle]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto trigger = ActorAt(world, Vector3(1, 0, 0.5));
    query.SetColliders({{trigger, CollisionKind::Trigger, {}, Vector3(0.2, 0.2, 0.5)}});

    Ant::Game::GameplayCapsule capsule{Vector3(0, 0, 0), 0.25, 1.8};
    CHECK(query.OverlapTriggers(capsule).empty());
    capsule.m_Feet = Vector3(1, 0, 0);
    CHECK(query.OverlapTriggers(capsule) == std::vector{trigger});
    capsule.m_Feet = Vector3(2, 0, 0);
    CHECK(query.OverlapTriggers(capsule).empty());

    capsule.m_Feet = Vector3(1, 0, 0);
    REQUIRE(world.DestroyActor(trigger));
    CHECK(query.OverlapTriggers(capsule).empty());
    world.EndFrame();
    const auto replacement = ActorAt(world, Vector3(1, 0, 0.5));
    REQUIRE(replacement.m_Index == trigger.m_Index);
    REQUIRE(replacement.m_Generation != trigger.m_Generation);
    CHECK(query.OverlapTriggers(capsule).empty());
}
