#pragma once

#include "Logging/AsyncLogQueue.h"
#include "Logging/LogRecord.h"
#include "Logging/LogSink.h"
#include "Templates/SharedPtr.h"

#include <atomic>
#include <cstddef>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    class LogRedirector final
    {
    public:
        explicit LogRedirector(std::size_t backlogCapacity = 128);

        void AddSink(Ant::SharedPtr<ILogSink> sink, bool bReplayBacklog);
        void ClearSinks();
        void ResetToDefaultSinks();
        void SerializeBacklog(ILogSink& sink) const;
        void Serialize(const LogRecord& record);
        void SetAsyncEnabled(bool bEnabled);
        [[nodiscard]] bool IsAsyncEnabled() const noexcept;
        void FlushQueuedRecords();
        void Flush();
        [[nodiscard]] std::vector<LogRecord> SnapshotBacklog() const;

    private:
        void SerializeToSinks(const LogRecord& record);

        mutable std::mutex m_Mutex;
        std::vector<Ant::SharedPtr<ILogSink>> m_Sinks;
        std::vector<LogRecord> m_Backlog;
        AsyncLogQueue m_AsyncQueue;
        std::size_t m_BacklogCapacity = 128;
        std::atomic_bool m_bAsyncEnabled = false;
    };
}
