#pragma once

#include "Logging/LogCategory.h"

#include <string>
#include <string_view>
#include <vector>

namespace Ant::Core
{
    struct LogCategorySnapshot
    {
        std::string m_Name;
        LogVerbosity m_DefaultVerbosity = LogVerbosity::Log;
        LogVerbosity m_CurrentVerbosity = LogVerbosity::Log;
        LogVerbosity m_CompileTimeVerbosity = LogVerbosity::VeryVerbose;
        bool m_bHasRuntimeOverride = false;
        bool m_bBreakOnLog = false;
    };

    class LogRegistry final
    {
    public:
        static LogRegistry& Get();

        void RegisterCategory(LogCategory& category);
        void UnregisterCategory(LogCategory& category);
        [[nodiscard]] std::vector<LogCategorySnapshot> GetCategorySnapshots() const;

        [[nodiscard]] bool SetCategoryVerbosity(
            std::string_view categoryName,
            LogVerbosity verbosity);
        [[nodiscard]] bool ResetCategoryVerbosity(std::string_view categoryName);
        void ResetAllCategoryVerbosity();
        void SetGlobalVerbosityOverride(LogVerbosity verbosity);
        void ClearGlobalVerbosityOverride();
        [[nodiscard]] bool SetBreakOnLog(std::string_view categoryName, bool bBreakOnLog);
        [[nodiscard]] bool ShouldBreakOnLog(const LogCategory& category) const;

        void SetVerbosityOverride(std::string_view categoryName, LogVerbosity verbosity);
        void ClearVerbosityOverride(std::string_view categoryName);

        [[nodiscard]] LogVerbosity ResolveVerbosity(const LogCategory& category) const;
        [[nodiscard]] bool IsSuppressed(const LogCategory& category, LogVerbosity verbosity) const;
    };
}
