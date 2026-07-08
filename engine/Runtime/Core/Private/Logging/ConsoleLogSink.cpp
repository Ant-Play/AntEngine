#include "Logging/Log.h"

#include "Logging/LogFormatter.h"

#include <iostream>

namespace Ant::Core
{
    namespace
    {
        class ConsoleLogSink final : public ILogSink
        {
        public:
            void Serialize(const LogRecord& record) override
            {
                std::ostream& stream =
                    (record.m_Verbosity <= LogVerbosity::Warning) ? std::cerr : std::cout;
                stream << FormatLogRecord(record) << '\n';
            }
        };
    }

    Ant::SharedPtr<ILogSink> MakeConsoleLogSink()
    {
        return Ant::MakeShared<ConsoleLogSink>();
    }
}
