#include "Logging/Log.h"

#include "Logging/LogFormatter.h"

#include <fstream>
#include <iomanip>
#include <mutex>
#include <stdexcept>

namespace Ant::Core
{
    namespace
    {
        class FileLogSink final : public ILogSink
        {
        public:
            FileLogSink(const std::filesystem::path& path, bool flushEachRecord)
                : m_Output(path, std::ios::out | std::ios::trunc), m_FlushEachRecord(flushEachRecord)
            {
                if (flushEachRecord && !m_Output) throw std::runtime_error("could not open the session log");
            }

            void Serialize(const LogRecord& record) override
            {
                std::scoped_lock lock(m_Mutex);
                if (m_FlushEachRecord)
                    m_Output << '[' << std::fixed << std::setprecision(3) << record.m_TimeSeconds
                             << "s #" << record.m_Sequence << " thread=" << record.m_ThreadIdText << "] ";
                m_Output << FormatLogRecord(record) << '\n';
                if (m_FlushEachRecord || record.m_Verbosity == LogVerbosity::Fatal)
                {
                    m_Output.flush();
                }
            }

            void Flush() override
            {
                std::scoped_lock lock(m_Mutex);
                m_Output.flush();
            }

        private:
            std::mutex m_Mutex;
            std::ofstream m_Output;
            bool m_FlushEachRecord;
        };
    }

    Ant::SharedPtr<ILogSink> MakeFileLogSink(std::filesystem::path path)
    {
        return MakeFileLogSink(std::move(path), false);
    }

    Ant::SharedPtr<ILogSink> MakeFileLogSink(std::filesystem::path path, bool flushEachRecord)
    {
        return Ant::MakeShared<FileLogSink>(path, flushEachRecord);
    }
}
