#include "Logging/Log.h"

#include "Logging/LogFormatter.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace Ant::Core
{
    namespace
    {
        class DebuggerLogSink final : public ILogSink
        {
        public:
            void Serialize(const LogRecord& record) override
            {
#if defined(_WIN32)
                const std::string line = FormatLogRecord(record) + "\n";
                OutputDebugStringA(line.c_str());
#else
                (void)record;
#endif
            }
        };
    }

    Ant::SharedPtr<ILogSink> MakeDebuggerLogSink()
    {
        return Ant::MakeShared<DebuggerLogSink>();
    }
}
