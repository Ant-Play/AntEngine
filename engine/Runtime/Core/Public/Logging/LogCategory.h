#pragma once

#include "Logging/LogVerbosity.h"

#include <string_view>

namespace Ant::Core
{
    class LogCategory;

    void RegisterLogCategory(LogCategory& category);
    void UnregisterLogCategory(LogCategory& category) noexcept;

    class LogCategory
    {
    public:
        LogCategory(
            std::string_view name,
            LogVerbosity defaultVerbosity,
            LogVerbosity compileTimeVerbosity)
            : m_Name(name)
            , m_DefaultVerbosity(defaultVerbosity)
            , m_CompileTimeVerbosity(compileTimeVerbosity)
            , m_CurrentVerbosity(defaultVerbosity)
        {
            RegisterLogCategory(*this);
        }

        ~LogCategory() noexcept
        {
            UnregisterLogCategory(*this);
        }

        std::string_view GetName() const noexcept { return m_Name; }
        LogVerbosity GetVerbosity() const noexcept { return m_CurrentVerbosity; }
        LogVerbosity GetDefaultVerbosity() const noexcept { return m_DefaultVerbosity; }
        LogVerbosity GetCompileTimeVerbosity() const noexcept { return m_CompileTimeVerbosity; }

        void SetVerbosity(LogVerbosity verbosity) noexcept { m_CurrentVerbosity = verbosity; }

        bool IsSuppressed(LogVerbosity verbosity) const noexcept
        {
            return verbosity > m_CurrentVerbosity || verbosity > m_CompileTimeVerbosity;
        }

    private:
        std::string_view m_Name;
        LogVerbosity m_DefaultVerbosity;
        LogVerbosity m_CompileTimeVerbosity;
        LogVerbosity m_CurrentVerbosity;
    };
}

#define ANT_DECLARE_LOG_CATEGORY_EXTERN(CategoryName, DefaultVerbosity, CompileTimeVerbosity)       \
    extern ::Ant::Core::LogCategory CategoryName

#define ANT_DEFINE_LOG_CATEGORY(CategoryName, DefaultVerbosity, CompileTimeVerbosity)               \
    ::Ant::Core::LogCategory CategoryName(                                                         \
        #CategoryName,                                                                              \
        ::Ant::Core::LogVerbosity::DefaultVerbosity,                                               \
        ::Ant::Core::LogVerbosity::CompileTimeVerbosity)

#define ANT_DEFINE_LOG_CATEGORY_STATIC(CategoryName, DefaultVerbosity, CompileTimeVerbosity)        \
    static ::Ant::Core::LogCategory CategoryName(                                                   \
        #CategoryName,                                                                              \
        ::Ant::Core::LogVerbosity::DefaultVerbosity,                                               \
        ::Ant::Core::LogVerbosity::CompileTimeVerbosity)
