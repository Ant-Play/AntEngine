#pragma once

#include <string_view>

namespace Ant::Core
{
    std::string_view GetEngineName() noexcept;
    std::string_view GetEngineVersion() noexcept;
}
