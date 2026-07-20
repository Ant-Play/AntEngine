#pragma once

#include "TypeRegistry.h"

namespace Ant::Script
{
    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterScriptReflection(
        Ant::Reflection::TypeRegistry& registry);

    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterRuntimeReflection(
        Ant::Reflection::TypeRegistry& registry);
}
