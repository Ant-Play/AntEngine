#pragma once

#include "Logging/AsyncLogQueue.h"
#include "Logging/LogRecord.h"
#include "Logging/LogSink.h"
#include "Templates/SharedPtr.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    class LogRedirector final
    {
    public:
        using MainThreadDispatcher = std::function<void(std::function<void()>)>;

        explicit LogRedirector(std::size_t backlogCapacity = 128);

        void AddSink(Ant::SharedPtr<ILogSink> sink, bool bReplayBacklog);
        void ClearSinks();
        void ResetToDefaultSinks();
        void SerializeBacklog(ILogSink& sink) const;
        void Serialize(const LogRecord& record);
        void SetAsyncEnabled(bool bEnabled);
        [[nodiscard]] bool IsAsyncEnabled() const noexcept;
        void SetMainThreadDispatcher(MainThreadDispatcher dispatcher);
        void FlushQueuedRecords();
        void Flush();
        [[nodiscard]] std::vector<LogRecord> SnapshotBacklog() const;

    private:
        static void SerializeRecordToSink(ILogSink& sink, const LogRecord& record);
        void SerializeToSink(const Ant::SharedPtr<ILogSink>& sink, const LogRecord& record);
        void SerializeToSinks(const LogRecord& record);

        mutable std::mutex m_Mutex;
        std::vector<Ant::SharedPtr<ILogSink>> m_Sinks;
        std::vector<LogRecord> m_Backlog;
        AsyncLogQueue m_AsyncQueue;
        std::size_t m_BacklogCapacity = 128;
        std::atomic_bool m_bAsyncEnabled = false;
        MainThreadDispatcher m_MainThreadDispatcher;
    };
}
