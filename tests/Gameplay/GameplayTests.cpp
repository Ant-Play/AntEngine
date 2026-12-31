#include "Actor.h"
#include "BoxColliderComponent.h"
#include "GameplayActions.h"
#include "GameplayClock.h"
#include "GameplayData.h"
#include "GameplayQueries.h"
#include "HeightfieldAsset.h"
#include "HeightfieldColliderComponent.h"
#include "RenderAssetResolver.h"
#include "SceneComponent.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include "Misc/Guid.h"
#include <random>
#include <span>
#include <utility>
#include <algorithm>
#include <vector>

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

    Ant::Scene::BoxColliderComponent& AddBox(Ant::Scene::Actor& actor, CollisionKind kind,
                                              const Vector3& extents)
    {
        auto* parent = actor.GetRootComponent();
        auto& collider = actor.AddComponent<Ant::Scene::BoxColliderComponent>();
        if (parent)
            collider.AttachTo(*parent);
        REQUIRE(collider.SetSettings({.m_HalfExtents = extents, .m_Kind = kind}));
        return collider;
    }

    class HeightfieldResolver final : public Ant::Asset::IRenderAssetResolver
    {
      public:
        Ant::Asset::AssetHandle Add(Ant::Asset::HeightfieldData data)
        {
            auto asset = Ant::Asset::HeightfieldAsset::Create(std::move(data));
            REQUIRE(asset);
            const auto index = static_cast<std::uint32_t>(m_Assets.size());
            m_Assets.push_back(Ant::MakeShared<Ant::Asset::HeightfieldAsset>(std::move(asset.GetValue())));
            return {index, 1};
        }

        void Retire(Ant::Asset::AssetHandle handle) { m_Assets.at(handle.m_Index).Reset(); }

        Ant::SharedPtr<const Ant::Asset::HeightfieldAsset> ResolveHeightfield(
            Ant::Asset::AssetHandle handle) const noexcept override
        {
            return handle.m_Generation == 1 && handle.m_Index < m_Assets.size()
                ? m_Assets[handle.m_Index] : Ant::SharedPtr<const Ant::Asset::HeightfieldAsset>{};
        }

        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> ResolveStaticMesh(Ant::Asset::AssetHandle) const noexcept override
        { return {}; }
        Ant::SharedPtr<Ant::Asset::MaterialAsset> ResolveMaterial(Ant::Asset::AssetHandle) const noexcept override
        { return {}; }
        Ant::SharedPtr<Ant::Asset::TextureAsset> ResolveTexture(Ant::Asset::AssetHandle) const noexcept override
        { return {}; }
        std::uint64_t GetMutationRevision() const noexcept override { return 0; }

      private:
        std::vector<Ant::SharedPtr<const Ant::Asset::HeightfieldAsset>> m_Assets;
    };

    const Ant::Scene::HeightfieldColliderComponent& AddHeightfield(
        Ant::Scene::World& world, Ant::Scene::ActorHandle actor, Ant::Asset::AssetHandle asset)
    {
        auto& owner = *world.ResolveActor(actor);
        auto& collider = owner.AddComponent<Ant::Scene::HeightfieldColliderComponent>();
        collider.AttachTo(*owner.GetRootComponent());
        collider.SetHeightfieldReference(Ant::Asset::AssetReference("/Game/Test.antheight"));
        collider.SetLoadedHeightfieldHandle(asset);
        return collider;
    }

    constexpr auto BlockMask = static_cast<std::uint8_t>(CollisionKind::Block);
} // namespace

TEST_CASE("Game templates opt in to jump edges and held sprint without changing old recordings",
          "[Gameplay][Input][Template]")
{
    using namespace Ant::Game;
    GameplayInputRouter input;
    CHECK_FALSE(input.Handle(Key(InputEventType::KeyDown,32)).m_bHandled);
    GameplayInputBindings bindings;
    REQUIRE(bindings.Bind(GameplayBinding::Jump,"Space"));
    REQUIRE(bindings.Bind(GameplayBinding::Sprint,"Shift"));
    CHECK_FALSE(bindings.Bind(GameplayBinding::Sprint,"Space"));
    input.SetBindings(bindings);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown,32)).m_bHandled);
    REQUIRE(input.Handle(Key(InputEventType::KeyDown,16)).m_bHandled);
    const auto start=input.Sample();
    CHECK(start.m_bJump);
    CHECK(start.m_bSprint);
    (void)input.Handle(Key(InputEventType::KeyDown,32,true));
    const auto held=input.Sample();
    CHECK_FALSE(held.m_bJump);
    CHECK(held.m_bSprint);
    input.SetUiCaptured(true);
    input.SetUiCaptured(false);
    CHECK_FALSE(input.Sample().m_bSprint);
    (void)input.Handle(Key(InputEventType::KeyUp,32));
    (void)input.Handle(Key(InputEventType::KeyDown,32));
    (void)input.Handle({.m_Type=InputEventType::FocusLost});
    CHECK_FALSE(input.Sample().m_bJump);

    const auto path=std::filesystem::temp_directory_path() / (Ant::Guid::NewGuid().ToString()+".json");
    struct Cleanup
    {
        std::filesystem::path file;
        ~Cleanup() { std::error_code ec; std::filesystem::remove(file,ec); }
    } cleanup{path};
    Private::WriteGameplayRecording(path, {{1,-1,10,12,true}});
    const auto old=Private::ReadGameplayRecording(path);
    REQUIRE(old.size()==1);
    CHECK(old.front().m_bInteract);
    CHECK_FALSE(old.front().m_bJump);
    CHECK_FALSE(old.front().m_bSprint);
    Private::WriteGameplayRecording(path,{start,held});
    const auto current=Private::ReadGameplayRecording(path);
    REQUIRE(current.size()==2);
    CHECK(current[0].m_bJump);
    CHECK_FALSE(current[1].m_bJump);
    CHECK(current[1].m_bSprint);
}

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

TEST_CASE("Project action contexts preserve priorities, axes and focus boundaries", "[Gameplay][Input]")
{
    using namespace Ant::Game;
    ProjectActions actions;
    actions.SetSources({{"Slow",InputContext::Game,"I",1}, {"Inspect",InputContext::Game,"I",3},
                        {"Menu",InputContext::Menu,"I",1}, {"Probe",InputContext::EditorPlay,"I",7},
                        {"Zoom",InputContext::Game,"X",10,1,true}, {"Zoom",InputContext::Game,"Z",10,-1,true},
                        {"Wheel",InputContext::Game,"Wheel",10,.5,true}});
    CHECK(actions.Handle(Key(InputEventType::KeyDown,'I')));
    const auto game=actions.Sample();
    CHECK(game.at("Inspect")==1);
    CHECK_FALSE(game.contains("Slow"));
    CHECK(actions.Sample().empty());
    actions.SetContext(InputContext::Menu);
    CHECK(actions.Handle(Key(InputEventType::KeyDown,'I')));
    CHECK(actions.Sample().at("Menu")==1);
    actions.SetContext(InputContext::EditorPlay);
    CHECK(actions.Handle(Key(InputEventType::KeyDown,'I')));
    CHECK(actions.Sample().at("Probe")==1);
    actions.SetContext(InputContext::Game);
    CHECK(actions.Handle(Key(InputEventType::KeyDown,'Z')));
    CHECK(actions.Sample().at("Zoom")==-1);
    CHECK(actions.Handle(Key(InputEventType::KeyDown,'X')));
    CHECK(actions.Sample().at("Zoom")==0);
    CHECK(actions.Handle(Key(InputEventType::KeyUp,'Z')));
    CHECK(actions.Sample().at("Zoom")==1);
    CHECK(actions.Handle({.m_Type=InputEventType::MouseWheel,.m_Mouse={.m_WheelDelta=2}}));
    CHECK(actions.Sample().at("Wheel")==1);
    actions.Handle({.m_Type=InputEventType::FocusLost});
    CHECK(actions.Sample().empty());
    CHECK_FALSE(actions.Handle(Key(InputEventType::KeyDown,'I')));
    UserControls remap;
    GameplayInputBindings defaults, bindings;
    remap.m_Keys["forward"]="S";
    CHECK_FALSE(ApplyOverrides(defaults,remap,bindings));
    CHECK(bindings.Describe(GameplayBinding::Forward)==defaults.Describe(GameplayBinding::Forward));
    remap.m_Keys["backward"]="W";
    CHECK(ApplyOverrides(defaults,remap,bindings));
    CHECK(bindings.Describe(GameplayBinding::Forward)=="S");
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
    Ant::Game::Private::GameplayUserSettings player{.m_Volume=.12};
    player.m_Controls.m_Keys["interact"]="R";
    player.m_Controls.m_Gains={.4,.7,.8};
    Ant::Game::Private::WriteGameplayUserSettings(settings,player);
    const auto copy=Ant::Game::Private::ReadGameplayUserSettings(settings);
    CHECK(copy.m_Controls.m_Gains==player.m_Controls.m_Gains);
    CHECK(copy.m_Controls.m_Keys==player.m_Controls.m_Keys);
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

TEST_CASE("Native collider queries use the narrow box drawn in world space", "[Gameplay][Queries]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto handle = ActorAt(world, Vector3(0, 0, 1));
    auto& actor = *world.ResolveActor(handle);
    auto& blocker = AddBox(actor, CollisionKind::Block, {2, 0.1, 1});
    auto& trigger = AddBox(actor, CollisionKind::Trigger, {2, 0.1, 1});
    AddBox(actor, CollisionKind::Trigger, {2, 0.1, 1});
    auto& interaction = AddBox(actor, CollisionKind::Interact, {2, 0.1, 1});
    actor.SetActorTransform({actor.GetActorLocation(),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(), 45), {1, 1, 1}});
    const auto rayKinds = static_cast<std::uint8_t>(CollisionKind::Block) |
                          static_cast<std::uint8_t>(CollisionKind::Interact);

    // Both probes cross the world-axis bounds. Only the diagonal probe crosses the box.
    CHECK_FALSE(query.Raycast({0, 1.25, 3}, Vector3::DownVector(), 3, rayKinds));
    const auto hit = query.Raycast({0.75, 0.75, 3}, Vector3::DownVector(), 3, rayKinds);
    REQUIRE(hit);
    CHECK(hit->m_Component == interaction.GetHandle());
    CHECK(hit->m_Time == Catch::Approx(1));
    CHECK(hit->m_Normal.Equals(Vector3::UpVector(), 1e-9));
    CHECK(query.CollectColliderDiagnostics().empty());

    CHECK_FALSE(query.SweepCapsule({{0, 1.25, 0}, 0.25, 1.8}, {1, 1, 0}));
    CHECK(query.OverlapTriggers({{0, 1.25, 0}, 0.25, 1.8}).empty());
    CHECK(query.OverlapTriggers({{0.75, 0.75, 0}, 0.25, 1.8}) == std::vector{handle});
    trigger.SetActive(false);
    CHECK(query.OverlapTriggers({{0.75, 0.75, 0}, 0.25, 1.8}) == std::vector{handle});

    REQUIRE(query.SetBlocking(handle, false));
    actor.SetActorLocation({5, 0, 1});
    const auto blockOnly = static_cast<std::uint8_t>(CollisionKind::Block);
    CHECK_FALSE(query.Raycast({5, 0, 3}, Vector3::DownVector(), 3, blockOnly));
    const auto removed = blocker.GetHandle();
    REQUIRE(actor.RemoveComponent(removed));
    auto& replacement = AddBox(actor, CollisionKind::Block, {2, 0.1, 1});
    REQUIRE(replacement.GetHandle().m_Index == removed.m_Index);
    CHECK(replacement.GetHandle() != removed);
    CHECK_FALSE(query.Raycast({0, 0, 3}, Vector3::DownVector(), 3, blockOnly));
    const auto replaced = query.Raycast({5, 0, 3}, Vector3::DownVector(), 3, blockOnly);
    REQUIRE(replaced);
    CHECK(replaced->m_Component == replacement.GetHandle());
    REQUIRE(world.DestroyActor(handle));
    CHECK_FALSE(query.Raycast({5, 0, 3}, Vector3::DownVector(), 3, rayKinds));
    CHECK(query.OverlapTriggers({{5, 0, 0}, 0.25, 1.8}).empty());
    world.EndFrame();
    const auto newActor = ActorAt(world, {5, 0, 1});
    REQUIRE(newActor.m_Index == handle.m_Index);
    CHECK_FALSE(query.Raycast({5, 0, 3}, Vector3::DownVector(), 3, rayKinds));
}

TEST_CASE("Spatial queries match exhaustive shapes across compound and moving actors",
          "[Gameplay][Queries][Spatial]")
{
    using Ant::Game::GameplayQueries;
    using Ant::Game::GameplayCapsule;
    Ant::Scene::World world;
    GameplayQueries indexed(world);
    GameplayQueries reference(world, nullptr, GameplayQueries::Search::Exhaustive);
    std::mt19937 random(3689);
    const auto sample = [&] { return std::uniform_real_distribution<double>(-12, 12)(random); };
    const auto compare = [](const auto& actual, const auto& expected) {
        REQUIRE(actual.has_value() == expected.has_value());
        if (!actual) return;
        CHECK(actual->m_Actor == expected->m_Actor);
        CHECK(actual->m_Component == expected->m_Component);
        CHECK(actual->m_Kind == expected->m_Kind);
        CHECK(actual->m_Time == expected->m_Time);
        CHECK(actual->m_Penetration == expected->m_Penetration);
        CHECK(actual->m_Point.Equals(expected->m_Point, 1e-10));
        CHECK(actual->m_Normal.Equals(expected->m_Normal, 1e-10));
    };
    const auto compound = ActorAt(world, {});
    auto& block = *world.ResolveActor(compound);
    for (int i = 0; i < 128; ++i)
    {
        auto& shape = AddBox(block, i % 7 == 0 ? CollisionKind::Trigger : CollisionKind::Block,
                             {0.16, 0.6, 1});
        auto settings = shape.GetSettings();
        settings.m_Center = {sample(), sample(), 1};
        REQUIRE(shape.SetSettings(settings));
    }
    const auto moving = ActorAt(world, {0, 0, 1});
    auto& door = *world.ResolveActor(moving);
    for (auto kind : {CollisionKind::Block, CollisionKind::Trigger, CollisionKind::Interact})
        AddBox(door, kind, {0.002, 1, 1});
    for (int i = 0; i < 20; ++i)
    {
        auto& prop = *world.ResolveActor(ActorAt(world, {sample(), sample(), 0.75}));
        AddBox(prop, CollisionKind::Block, {0.3, 0.4, 0.75});
        AddBox(prop, CollisionKind::Trigger, {1.2, 0.9, 1});
    }

    for (int frame = 0; frame < 128; ++frame)
    {
        CAPTURE(frame);
        const Vector3 center(sample(), sample(), 1);
        door.SetActorTransform({center, Ant::Math::Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(), frame * 3.5),
                                {1, 1, 1}});
        if (frame % 16 == 0)
        {
            REQUIRE(indexed.SetBlocking(moving, frame % 32 == 0));
            REQUIRE(reference.SetBlocking(moving, frame % 32 == 0));
        }
        for (int trace = 0; trace < 8; ++trace)
        {
            CAPTURE(trace);
            const Vector3 start = trace ? Vector3(sample(), sample(), 0) : center - Vector3::UnitZ();
            const Vector3 delta(sample() * 0.4, sample() * 0.4, sample() * 0.2);
            const GameplayCapsule capsule{start, 0.25, 1.77};
            const auto mask = static_cast<std::uint8_t>(1 + trace % 7);
            const auto ignored = trace == 3 ? moving : Ant::Scene::ActorHandle{};
            compare(indexed.Raycast(start, delta, 6, mask, ignored),
                    reference.Raycast(start, delta, 6, mask, ignored));
            compare(indexed.SweepCapsule(capsule, delta, ignored), reference.SweepCapsule(capsule, delta, ignored));
            CHECK(indexed.OverlapTriggers(capsule, ignored) == reference.OverlapTriggers(capsule, ignored));
        }
    }
    const auto stats = indexed.GetStatistics();
    CHECK(stats.m_IndexedQueries == 3072);
    CHECK(stats.m_IndexBuilds == 129);
    CHECK(stats.m_VisitedShapes * 5 < reference.GetStatistics().m_VisitedShapes);
    CHECK(reference.GetStatistics().m_IndexBuilds == 0);
}

TEST_CASE("Broadphase remains conservative across float rounding, layer and partition changes",
          "[Gameplay][Queries][Spatial]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto handle = ActorAt(world, {1e8, -1e8, 1});
    auto& actor = *world.ResolveActor(handle);
    for (int i = 0; i < 15; ++i)
        AddBox(actor, CollisionKind::Block, {0.001, 0.1, 1.0});
    const Vector3 from(1e8 - 0.1, -1e8, 1);
    REQUIRE(query.Raycast(from, Vector3::UnitX(), 0.1, BlockMask));
    auto& interact = AddBox(actor, CollisionKind::Interact, {0.001, 0.1, 1.0});
    const auto hit = query.Raycast(from, Vector3::UnitX(), 0.1, 5);
    REQUIRE(hit);
    CHECK(hit->m_Component == interact.GetHandle());
    CHECK(actor.RemoveComponent(interact.GetHandle()));
    CHECK_FALSE(query.Raycast(from, Vector3::UnitX(), 0.1, 4));
    CHECK(query.Raycast(from, Vector3::UnitX(), std::numeric_limits<double>::infinity(), BlockMask));
    REQUIRE(world.DestroyActor(handle));
    CHECK_FALSE(query.Raycast(from, Vector3::UnitX(), 0.1, BlockMask));
}

TEST_CASE("Moving walls can release a capsule without crossing a low roof or a narrow door",
          "[Gameplay][Queries][Spatial]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    auto& left = *world.ResolveActor(ActorAt(world, {0, -0.34, 1}));
    auto& right = *world.ResolveActor(ActorAt(world, {0, 0.34, 1}));
    AddBox(left, CollisionKind::Block, {.2, .1, 1});
    AddBox(right, CollisionKind::Block, {.2, .1, 1});
    Ant::Game::GameplayCapsule capsule{{0,0,0},.25,1.77};
    const auto original = capsule.m_Feet;
    CHECK_FALSE(query.ResolvePenetration(capsule, .25));
    CHECK(capsule.m_Feet.Equals(original, 0));
    right.SetActorLocation({0,.4,1});
    CHECK(query.ResolvePenetration(capsule, .25));
    CHECK(capsule.m_Feet.Y() == Catch::Approx(.011));
    CHECK_FALSE(query.SweepCapsule(capsule,{1,0,0}));
    auto& roof = *world.ResolveActor(ActorAt(world, {0,0,1.92}));
    AddBox(roof,CollisionKind::Block,{1,1,.1});
    const auto low = query.SweepCapsule(capsule,{0,0,.29});
    REQUIRE(low);
    CHECK(low->m_Actor == roof.GetHandle());
    CHECK(low->m_Normal.Equals(Vector3::DownVector(), 1e-7));
    CHECK(low->m_Time == Catch::Approx(.05/.29));
}

TEST_CASE("A vertical capsule contacts an affine box with a mirrored scaled parent",
          "[Gameplay][Queries]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto handle = ActorAt(world, {});
    auto& actor = *world.ResolveActor(handle);
    auto& collider = AddBox(actor, CollisionKind::Block, {6, 6, 0.2});
    actor.SetActorTransform({{}, Ant::Math::Quaternion::Identity(), {-2, 1, 1}});
    collider.SetRelativeTransform({{},
        Ant::Math::Quaternion::FromAxisAngleDegrees(Vector3::UnitY(), 45), {1, 1, 1}});

    const Vector3 topNormal = Vector3(-1, 0, 2) / std::sqrt(5.0);
    const auto topDistance = 0.4 * std::sqrt(2.0 / 5.0);
    const auto ray = query.Raycast({0, 0, 2.9}, Vector3::DownVector(), 4,
                                   static_cast<std::uint8_t>(CollisionKind::Block));
    REQUIRE(ray);
    CHECK(ray->m_Normal.Equals(topNormal, 1e-9));
    CHECK(ray->m_Time == Catch::Approx(2.9 - topDistance / topNormal.Z()));

    const Ant::Game::GameplayCapsule capsule{{0, 0, 2}, 0.25, 1.8};
    const auto hit = query.SweepCapsule(capsule, {0, 0, -4});
    REQUIRE(hit);
    const auto contactZ = (topDistance + 0.65 * topNormal.Z() + capsule.m_Radius) / topNormal.Z();
    CHECK(hit->m_Time == Catch::Approx((2.9 - contactZ) / 4));
    CHECK(hit->m_Normal.Equals(topNormal, 1e-8));
    CHECK(hit->m_Point.Dot(topNormal) == Catch::Approx(topDistance));
    CHECK(query.CollectColliderDiagnostics().empty());

    actor.SetActorTransform({{}, Ant::Math::Quaternion::Identity(), {0, 1, 1}});
    CHECK_FALSE(query.SweepCapsule(capsule, {0, 0, -4}));
    const auto diagnostics = query.CollectColliderDiagnostics();
    REQUIRE(diagnostics.size() == 1);
    CHECK(diagnostics.front().find(collider.GetSceneObjectId().ToString()) != std::string::npos);
    CHECK(diagnostics.front().find("RelativeTransform scale") != std::string::npos);
}

TEST_CASE("Heightfield rays follow the authored cell diagonals, holes, and finite grid bounds",
          "[Gameplay][Queries][Heightfield]")
{
    HeightfieldResolver assets;
    const auto asset = assets.Add({
        .m_Width = 4, .m_Height = 2, .m_Spacing = {1, 1}, .m_HeightScale = 0.25,
        .m_Samples = {0, 0, 0, 0, 0, 4, 0, 0},
        .m_CellFlags = {0, Ant::Asset::HeightfieldAlternateDiagonal, Ant::Asset::HeightfieldHole}});
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world, &assets);
    const auto actor = ActorAt(world, {});
    const auto& collider = AddHeightfield(world, actor, asset);
    const auto ray = [&](double x, double y) {
        return query.Raycast({x, y, 10}, {0, 0, -3}, 20, BlockMask);
    };

    const auto regular = ray(0.25, 0.75);
    REQUIRE(regular);
    CHECK(regular->m_Component == collider.GetHandle());
    CHECK(regular->m_Point.Z() == Catch::Approx(0.25));
    CHECK(regular->m_Normal.Equals(Vector3(-1, 0, 1).Normalized(), 1e-8));
    const auto alternate = ray(1.25, 0.5);
    REQUIRE(alternate);
    CHECK(alternate->m_Time == Catch::Approx(9.5));
    CHECK(alternate->m_Normal.Equals(Vector3(0, -1, 1).Normalized(), 1e-8));
    CHECK(ray(2, 0.5));
    CHECK_FALSE(ray(2.5, 0.5));
    CHECK_FALSE(ray(3.1, 0.5));
    CHECK_FALSE(query.SweepCapsule({{2.5, 0.5, 2}, 0.15, 1.8}, {0, 0, -200}));
    CHECK(query.OverlapTriggers({{0.25, 0.75, 0.1}, 0.15, 1.8}).empty());

    const auto sharedBoundaryAsset = assets.Add({
        .m_Width = 3, .m_Height = 2, .m_Origin = {1e9, 0, 0}, .m_Spacing = {0.2, 1}, .m_HeightScale = 1,
        .m_Samples = {0, 0, 0, 0, 0, 0}, .m_CellFlags = {0, Ant::Asset::HeightfieldHole}});
    AddHeightfield(world, ActorAt(world, {}), sharedBoundaryAsset);
    CHECK(ray(std::fma(1.0, 0.2, 1e9), 0.5));
}

TEST_CASE("Heightfield capsules sweep continuously across tiles and drop support when a tile leaves",
          "[Gameplay][Queries][Heightfield]")
{
    HeightfieldResolver assets;
    const auto asset = assets.Add({
        .m_Width = 2, .m_Height = 2, .m_Spacing = {2, 2}, .m_HeightScale = 1,
        .m_Samples = {0, 0, 0, 0}, .m_CellFlags = {0}});
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world, &assets);
    const auto base = ActorAt(world, {});
    AddHeightfield(world, base, asset);
    const auto neighbor = ActorAt(world, {2, 0, 0});
    const auto& neighborCollider = AddHeightfield(world, neighbor, asset);
    const auto falling = [&](double x) {
        return query.SweepCapsule({{x, 1, 9}, 0.24, 1.8}, {0, 0, -1500});
    };

    REQUIRE(falling(1.5));
    REQUIRE(falling(2));
    const auto onNeighbor = falling(2.5);
    REQUIRE(onNeighbor);
    CHECK(onNeighbor->m_Component == neighborCollider.GetHandle());
    CHECK(onNeighbor->m_Time == Catch::Approx(9.0 / 1500).margin(1e-8));
    CHECK(onNeighbor->m_Normal.Equals(Vector3::UpVector(), 1e-8));
    CHECK_FALSE(query.SweepCapsule({{1.5, 1, 0}, 0.24, 1.8}, {1.5, 0, 0}));
    const auto overlapping = query.SweepCapsule({{2.5, 1, -0.06}, 0.24, 1.8}, {});
    REQUIRE(overlapping);
    CHECK(overlapping->m_Penetration == Catch::Approx(0.06));
    CHECK_FALSE(falling(4.3));

    REQUIRE(world.DestroyActor(neighbor));
    world.EndFrame();
    CHECK_FALSE(falling(2.5));
    CHECK(falling(1.5));
    assets.Retire(asset);
    CHECK_FALSE(falling(1.5));
}

TEST_CASE("Step probes can land on a real low tread before the capsule center clears its edge",
          "[Gameplay][Queries][Heightfield]")
{
    HeightfieldResolver assets;
    const auto field = assets.Add({
        .m_Width = 2, .m_Height = 2, .m_Origin = {-4, -2, -0.24}, .m_Spacing = {8, 4}, .m_HeightScale = 1,
        .m_Samples = {0, 0, 0, 0}, .m_CellFlags = {0}});
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world, &assets);
    AddHeightfield(world, ActorAt(world, {}), field);
    const auto pavement = ActorAt(world, {-1.4175, 0, -0.099});
    AddBox(*world.ResolveActor(pavement), CollisionKind::Block, {1.4025, 1.5, 0.12});

    const Ant::Game::GameplayCapsule initial{{0.236, 0, -0.239}, 0.25, 1.77};
    const Vector3 up(0, 0, 0.29);
    const Vector3 across(-2.65 / 60, 0, 0);
    const auto wallContact = query.SweepCapsule(initial, across);
    REQUIRE(wallContact);
    CHECK(wallContact->m_Actor == pavement);
    CHECK(wallContact->m_Normal.Z() == 0);
    CHECK_FALSE(query.SweepCapsule(initial, up));

    auto raised = initial;
    raised.m_Feet = raised.m_Feet + up;
    CHECK_FALSE(query.SweepCapsule(raised, across));
    raised.m_Feet = raised.m_Feet + across;
    CHECK_FALSE(query.FindWalkableGround(raised, 0.355, 0.65));
    const auto tread = query.FindWalkableGround(raised, 0.355, 0.65, {}, initial.m_Feet.Z() + up.Z());
    REQUIRE(tread);
    CHECK(tread->m_Actor == pavement);
    CHECK(tread->m_Point.Z() == Catch::Approx(0.021));
    CHECK(tread->m_Normal.Z() < 0.65);

    auto* pavementActor = world.ResolveActor(pavement);
    pavementActor->SetActorLocation({-1.4175, 0, -0.039});
    const auto higherCorner = query.SweepCapsule(raised, {0, 0, -0.355});
    REQUIRE(higherCorner);
    CHECK(higherCorner->m_Point.Z() == Catch::Approx(0.081));
    CHECK_FALSE(query.FindWalkableGround(raised, 0.355, 0.65, {}, initial.m_Feet.Z() + up.Z()));

    const auto car = ActorAt(world, {0.1, 1.25, 0.65});
    AddBox(*world.ResolveActor(car), CollisionKind::Block, {0.1, 0.2, 0.85});
    Ant::Game::GameplayCapsule atCar{{0.451, 1.25, -0.239}, 0.25, 1.77};
    const auto carHit = query.SweepCapsule(atCar, across);
    REQUIRE(carHit);
    CHECK(carHit->m_Actor == car);
    CHECK_FALSE(query.SweepCapsule(atCar, up));
    atCar.m_Feet = atCar.m_Feet + up;
    const auto raisedCarHit = query.SweepCapsule(atCar, across);
    REQUIRE(raisedCarHit);
    CHECK(raisedCarHit->m_Actor == car);
    CHECK(raisedCarHit->m_Time == Catch::Approx(carHit->m_Time));
}

TEST_CASE("Heightfield sweeps support transformed incline contact and catch a steep ridge at speed",
          "[Gameplay][Queries][Heightfield]")
{
    HeightfieldResolver assets;
    const auto slope = assets.Add({
        .m_Width = 2, .m_Height = 2, .m_Spacing = {2, 2}, .m_HeightScale = 1,
        .m_Samples = {0, 1, 0, 1}, .m_CellFlags = {0}});
    const auto steep = assets.Add({
        .m_Width = 2, .m_Height = 2, .m_Spacing = {1, 4}, .m_HeightScale = 0.01,
        .m_Samples = {0, 400, 0, 400}, .m_CellFlags = {0}});
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world, &assets);
    const auto slopeOwner = ActorAt(world, {23, -5, 4});
    auto* actor = world.ResolveActor(slopeOwner);
    actor->SetActorTransform({{23, -5, 4}, Ant::Math::Quaternion::Identity(), {-2, 1, 1.5}});
    AddHeightfield(world, slopeOwner, slope);
    const auto normal = Vector3(0.375, 0, 1).Normalized();
    const auto ray = query.Raycast({21, -4.2, 50}, {0, 0, -1}, 100, BlockMask);
    REQUIRE(ray);
    CHECK(ray->m_Point.Z() == Catch::Approx(4.75));
    CHECK(ray->m_Normal.Equals(normal, 1e-8));
    const auto falling = query.SweepCapsule({{21, -4.2, 50}, 0.25, 1.8}, {0, 0, -1000});
    REQUIRE(falling);
    const auto contactFeet = 4.75 + 0.25 * (1.0 / normal.Z() - 1);
    CHECK(falling->m_Time == Catch::Approx((50 - contactFeet) / 1000).margin(1e-8));
    CHECK(falling->m_Normal.Equals(normal, 1e-8));

    const auto ridge = ActorAt(world, {});
    AddHeightfield(world, ridge, steep);
    const auto crossing = query.SweepCapsule({{-2, 2, 0}, 0.15, 1.8}, {300, 0, 0});
    REQUIRE(crossing);
    CHECK(crossing->m_Actor == ridge);
    CHECK(crossing->m_Time > 0);
    CHECK(crossing->m_Time < 0.01);
    REQUIRE(crossing->m_HeightfieldNormal);
    CHECK(crossing->m_HeightfieldNormal->Equals(Vector3(-4, 0, 1).Normalized(), 1e-8));
}

TEST_CASE("Gameplay v1 and migrated legacy collider coordinates preserve axis-aligned results",
          "[Gameplay][Queries]")
{
    Ant::Scene::World world;
    Ant::Game::GameplayQueries query(world);
    const auto handle = ActorAt(world, {2, 0, 1});
    auto& actor = *world.ResolveActor(handle);
    const auto blockerMask = static_cast<std::uint8_t>(CollisionKind::Block);
    const Ant::Game::GameplayCapsule capsule{{0, 0, 0}, 0.25, 1.8};
    const Vector3 extents(0.2, 1, 1);
    const Vector3 center(0, 0.25, 0);
    actor.SetActorTransform({actor.GetActorLocation(),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(), 90), {-3, 2, 1}});
    query.SetColliders({{handle, CollisionKind::Block, center, extents}});
    const auto legacyRay = query.Raycast({0, 0, 1}, Vector3::ForwardVector(), 4, blockerMask);
    const auto legacySweep = query.SweepCapsule(capsule, {4, 0, 0});
    REQUIRE(legacyRay);
    REQUIRE(legacySweep);
    CHECK(legacyRay->m_Time == Catch::Approx(1.8));
    CHECK(legacySweep->m_Time == Catch::Approx((1.8 - 0.25) / 4));

    auto& native = AddBox(actor, CollisionKind::Block, extents);
    REQUIRE(native.SetSettings({.m_Center = center, .m_HalfExtents = extents,
                                .m_Space = Ant::Scene::BoxColliderSpace::LegacyWorldAxes}));
    native.SetRelativeLocation({0, 0, 50});
    const auto diagnostics = query.CollectColliderDiagnostics();
    REQUIRE(diagnostics.size() == 1);
    CHECK(diagnostics.front().find("duplicate Block collider in Game/gameplay.json") != std::string::npos);
    query.SetColliders({});
    REQUIRE(query.CollectColliderDiagnostics().empty());

    const auto migratedRay = query.Raycast({0, 0, 1}, Vector3::ForwardVector(), 4, blockerMask);
    const auto migratedSweep = query.SweepCapsule(capsule, {4, 0, 0});
    REQUIRE(migratedRay);
    REQUIRE(migratedSweep);
    CHECK(migratedRay->m_Time == legacyRay->m_Time);
    CHECK(migratedSweep->m_Time == legacySweep->m_Time);
    CHECK(migratedSweep->m_Normal.Equals(legacySweep->m_Normal, 1e-12));
}

TEST_CASE("Repeated transform batches recheck IDs, expected values and uniqueness across world revisions",
          "[Gameplay][Lifecycle][TransformBatch]")
{
    using Ant::Scene::WorldRelativeTransformEdit;
    using Ant::Math::Vector3;
    Ant::Scene::World world;
    std::vector<WorldRelativeTransformEdit> edits;
    std::vector<Ant::Scene::ActorHandle> actors;
    for(int i=0;i<96;++i)
    {
        const auto handle=ActorAt(world,Vector3(i,0,0));
        actors.push_back(handle);
        const auto* root=world.ResolveActor(handle)->GetRootComponent();
        const auto before=root->GetRelativeTransform();
        auto after=before;
        after.SetLocation(before.GetLocation()+Vector3(0,0,1));
        edits.push_back({root->GetSceneObjectId(),before,after});
    }
    const auto old=world.GetMutationRevision();
    REQUIRE(world.ApplyRelativeTransforms(old,edits));
    const auto active=world.GetMutationRevision();
    REQUIRE(active!=old);
    for(auto& edit:edits) std::swap(edit.m_Expected,edit.m_Value);
    auto bad=edits;
    bad.back()=bad[2];
    CHECK_FALSE(world.ApplyRelativeTransforms(active,bad));
    bad=edits;
    bad[52].m_Expected.SetLocation({0,0,-2});
    CHECK_FALSE(world.ApplyRelativeTransforms(active,bad));
    bad=edits;
    bad[26].m_Component={};
    CHECK_FALSE(world.ApplyRelativeTransforms(active,bad));
    CHECK(world.GetMutationRevision()==active);
    REQUIRE(world.ApplyRelativeTransforms(active,edits));
    for(auto& edit:edits) std::swap(edit.m_Expected,edit.m_Value);
    std::reverse(edits.begin(),edits.end());
    REQUIRE(world.ApplyRelativeTransforms(world.GetMutationRevision(),edits));
    for(auto& edit:edits) std::swap(edit.m_Expected,edit.m_Value);
    const auto previous=world.GetMutationRevision();
    (void)ActorAt(world,{});
    CHECK_FALSE(world.ApplyRelativeTransforms(previous,edits));
    REQUIRE(world.ApplyRelativeTransforms(world.GetMutationRevision(),edits));
    for(std::size_t i=0;i<actors.size();++i)
        CHECK(world.ResolveActor(actors[i])->GetActorLocation().Equals(Vector3(double(i),0,0),1.e-10));
}

TEST_CASE("Transform publication validates a collider against the final candidate parent chain",
          "[Gameplay][Queries][Lifecycle]")
{
    using Ant::Math::Quaternion;
    using Ant::Math::Transform;
    using Ant::Scene::WorldRelativeTransformEdit;
    Ant::Scene::World world;
    auto& actor = *world.ResolveActor(ActorAt(world, {}));
    auto& collider = AddBox(actor, CollisionKind::Block, {0.5, 0.5, 0.5});
    auto& parent = *actor.GetRootComponent();
    const Transform parentBefore({}, Quaternion::Identity(), {0.0001, 1, 1});
    const Transform childBefore({}, Quaternion::Identity(), {0.0001, 1, 1});
    parent.SetRelativeTransform(parentBefore);
    collider.SetRelativeTransform(childBefore);
    REQUIRE(Ant::Scene::ResolveBoxCollider(collider));

    const Transform parentAfter({}, Quaternion::Identity(), {0.00001, 1, 1});
    const Transform childAfter({}, Quaternion::Identity(), {0.01, 1, 1});
    const std::array edits{
        WorldRelativeTransformEdit{collider.GetSceneObjectId(), childBefore, childAfter},
        WorldRelativeTransformEdit{parent.GetSceneObjectId(), parentBefore, parentAfter},
    };
    const auto revision = world.GetMutationRevision();
    const auto failure = world.ApplyRelativeTransforms(revision, std::span(edits).last(1));
    CHECK_FALSE(failure);
    CHECK(world.GetMutationRevision() == revision);
    CHECK(failure.GetError().find(collider.GetSceneObjectId().ToString()) != std::string::npos);
    const auto success = world.ApplyRelativeTransforms(revision, edits);
    INFO(success.GetError());
    REQUIRE(success);
    REQUIRE(Ant::Scene::ResolveBoxCollider(collider));
}
