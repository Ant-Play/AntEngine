#pragma once

#include "Logging/LogCategory.h"

#include <string_view>

namespace Ant::Core
{
    class LogRegistry final
    {
    public:
        static LogRegistry& Get();

        void RegisterCategory(LogCategory& category);
        void SetVerbosityOverride(std::string_view categoryName, LogVerbosity verbosity);
        void ClearVerbosityOverride(std::string_view categoryName);

        [[nodiscard]] LogVerbosity ResolveVerbosity(const LogCategory& category) const;
        [[nodiscard]] bool IsSuppressed(const LogCategory& category, LogVerbosity verbosity) const;
    };
}
