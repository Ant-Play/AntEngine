#include "Logging/Log.h"

#include "Logging/LogFormatter.h"

#include <fstream>
#include <mutex>

namespace Ant::Core
{
    namespace
    {
        class FileLogSink final : public ILogSink
        {
        public:
            explicit FileLogSink(std::filesystem::path path)
                : m_Output(std::move(path), std::ios::out | std::ios::trunc)
            {
            }

            void Serialize(const LogRecord& record) override
            {
                std::scoped_lock lock(m_Mutex);
                m_Output << FormatLogRecord(record) << '\n';
                if (record.m_Verbosity == LogVerbosity::Fatal)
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
        };
    }

    Ant::SharedPtr<ILogSink> MakeFileLogSink(std::filesystem::path path)
    {
        return Ant::MakeShared<FileLogSink>(std::move(path));
    }
}
