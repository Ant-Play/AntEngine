#pragma once

#include "Misc/Result.h"

#include <string>
#include <string_view>
#include <vector>

namespace Ant::Core
{
    struct LogCommandOutput
    {
        std::vector<std::string> m_Lines;
    };

    [[nodiscard]] Ant::Result<LogCommandOutput, std::string> ApplyLogCommand(
        std::string_view command);

    [[nodiscard]] Ant::Result<LogCommandOutput, std::string> ApplyLogCommandList(
        std::string_view commandList);
}
