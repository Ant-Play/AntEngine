#pragma once

#include <string_view>

namespace Ant::Core
{
    enum class LogVerbosity : unsigned char
    {
        Fatal = 0,
        Error,
        Warning,
        Display,
        Log,
        Verbose,
        VeryVerbose
    };

    std::string_view ToString(LogVerbosity verbosity) noexcept;
}
