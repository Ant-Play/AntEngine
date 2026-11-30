#pragma once

#include "Math/Color.h"

#include <cmath>

namespace Ant::Scene
{
    inline bool IsFiniteSceneColor(const Ant::Math::LinearColor& color) noexcept
    {
        return std::isfinite(color.R()) && std::isfinite(color.G()) &&
            std::isfinite(color.B()) && std::isfinite(color.A());
    }
}
