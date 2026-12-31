#pragma once
#include "Templates/UniquePtr.h"

namespace Ant::Asset { class IRenderAssetResolver; }
namespace Ant::Scene { class World; }
namespace Ant::Game
{
    // Fixed-step physics for an isolated authoring world. No player, script DLL or save slot is required.
    class SceneSimulation final
    {
    public:
        SceneSimulation(Ant::Scene::World& world, const Ant::Asset::IRenderAssetResolver* assets);
        ~SceneSimulation();
        void Advance();
    private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
}
