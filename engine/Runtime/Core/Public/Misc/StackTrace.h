#pragma once

#include <cstdint>
#include <string>

namespace Ant::Core
{
    [[nodiscard]] std::string CaptureStackTraceText(std::uint32_t framesToSkip = 0);
}
