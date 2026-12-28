#pragma once

#include "LegacyGameplayBindings.h"
#include "ManagedComponent.h"

namespace Ant::Editor
{
    void ImportLegacyGameplayBindings(Ant::Serialization::SceneDocument& scene,
                                      const Ant::Game::LegacyGameplayBindings& legacy,
                                      const Ant::Script::ManagedComponentSchema& schema);
}
