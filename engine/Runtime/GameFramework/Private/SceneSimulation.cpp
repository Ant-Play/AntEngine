#include "SceneSimulation.h"
#include "GameplayPhysics.h"
#include "GameplayQueries.h"

#include <stdexcept>

namespace Ant::Game
{
    struct SceneSimulation::State
    {
        Ant::Scene::World& world;
        GameplayQueries queries;
        Private::GameplayPhysics physics;

        State(Ant::Scene::World& source,const Ant::Asset::IRenderAssetResolver* assets)
            :world(source),queries(source,assets),physics(queries,assets)
        {
            const auto diagnostics=queries.CollectColliderDiagnostics();
            if(!diagnostics.empty()) throw std::runtime_error(diagnostics.front());
            physics.Synchronize(world);
        }
    };

    SceneSimulation::SceneSimulation(Ant::Scene::World& world,const Ant::Asset::IRenderAssetResolver* assets)
        :m_State(Ant::MakeUnique<State>(world,assets)) {}
    SceneSimulation::~SceneSimulation()=default;
    void SceneSimulation::Advance() { m_State->physics.Step(m_State->world); }
}
