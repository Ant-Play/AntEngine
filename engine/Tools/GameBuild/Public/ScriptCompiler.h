#pragma once

#include <string>
#include <string_view>

namespace Ant::GameBuild
{
    [[nodiscard]] std::string CompileScript(std::string_view source, std::string_view assetName);
}
