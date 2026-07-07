#pragma once

#include "TypeRegistry.h"

namespace Ant::Asset
{
    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterAssetReflection(
        Ant::Reflection::TypeRegistry& registry);
}
