#pragma once

#include "Logging/LogVerbosity.h"
#include "Misc/Name.h"
#include "Misc/SourceLocation.h"

#include <cstdint>
#include <string>

namespace Ant::Core
{
    struct LogRecord
    {
        std::uint64_t m_Sequence = 0;
        double m_TimeSeconds = 0.0;
        std::string m_ThreadIdText;
        Ant::Name m_Category;
        LogVerbosity m_Verbosity = LogVerbosity::Log;
        Ant::SourceLocation m_Source;
        std::string m_Message;
    };
}
