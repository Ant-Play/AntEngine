#pragma once

#include "GameplayData.h"
#include "RigidBodyComponent.h"
#include "WorldChangeJournal.h"

namespace Ant::Game::Private
{
    // The game thread owns this binding. No scene pointers or solver handles enter a save.
    class GameplayPhysics
    {
      public:
        GameplayPhysics() = default;
        GameplayPhysics(const GameplayQueries& queries, const Ant::Asset::IRenderAssetResolver* assets)
            : m_Queries(&queries), m_Assets(assets) {}
        void BlockingChanged(Ant::Scene::ActorHandle actor) { m_Changed.push_back(actor); }
        void Reset(SavedBodies saved = {});
        void Prune(const Ant::Scene::World& world);
        void Synchronize(Ant::Scene::World& world);
        void Step(Ant::Scene::World& world);
        [[nodiscard]] SavedBodies Snapshot() const;
        [[nodiscard]] Ant::Math::Vector3 Travel(Ant::Scene::ActorHandle support) const;
        [[nodiscard]] bool CanPush(Ant::Scene::ActorHandle actor) const;
        bool Push(Ant::Scene::ActorHandle actor, Ant::Math::Vector3 direction,
                  Ant::Math::Vector3 point, double speed);
        [[nodiscard]] std::size_t Count() const noexcept { return m_Live.size(); }
        [[nodiscard]] bool IsResident(Ant::Physics::BodyId id) const { return m_Live.contains(id); }

      private:
        using Id = Ant::Physics::BodyId;
        struct Binding
        {
            Ant::Scene::ActorHandle m_Actor;
            Ant::Scene::ComponentHandle m_Component;
            Ant::Scene::ComponentHandle m_Shape;
            Ant::Scene::RigidBodySettings m_Settings;
            Ant::Physics::BoxBody m_Box;
            Ant::Math::Vector3 m_Offset;
            Ant::Math::Vector3 m_Delta{};
            double m_Phase = 0;
        };

        void Add(Ant::Scene::Actor& actor, const Ant::Scene::RigidBodyComponent& body);
        void UpdateEnvironment(const Ant::Scene::World& world, Ant::Scene::ActorHandle actor);
        [[nodiscard]] SavedBody Capture(const Binding& binding) const;
        void Publish(Ant::Scene::Actor& actor, Binding& binding) const;

        Ant::UniquePtr<Ant::Physics::PhysicsWorld> m_Solver;
        const GameplayQueries* m_Queries = nullptr;
        const Ant::Asset::IRenderAssetResolver* m_Assets = nullptr;
        std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<Id>> m_Environment;
        std::vector<Ant::Scene::ActorHandle> m_Changed;
        Ant::Scene::WorldChangeCursor m_Cursor;
        std::map<Id, Binding> m_Live;
        SavedBodies m_Dormant;
    };
}
