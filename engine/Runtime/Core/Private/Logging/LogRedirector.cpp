#include "Logging/LogRedirector.h"

#include "Logging/Log.h"

#include <utility>

namespace Ant::Core
{
    LogRedirector::LogRedirector(std::size_t backlogCapacity)
        : m_BacklogCapacity(backlogCapacity)
    {
    }

    void LogRedirector::AddSink(Ant::SharedPtr<ILogSink> sink, bool bReplayBacklog)
    {
        std::vector<LogRecord> backlog;
        Ant::SharedPtr<ILogSink> sinkToReplay = sink;
        {
            std::scoped_lock lock(m_Mutex);
            if (bReplayBacklog)
            {
                backlog = m_Backlog;
            }
            m_Sinks.push_back(std::move(sink));
        }

        for (const LogRecord& record : backlog)
        {
            SerializeToSink(sinkToReplay, record);
        }
    }

    void LogRedirector::ClearSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
    }

    void LogRedirector::ResetToDefaultSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
        m_Sinks.push_back(MakeConsoleLogSink());
    }

    void LogRedirector::SerializeBacklog(ILogSink& sink) const
    {
        if (sink.RequiresMainThread())
        {
            return;
        }

        std::vector<LogRecord> backlog;
        {
            std::scoped_lock lock(m_Mutex);
            backlog = m_Backlog;
        }

        for (const LogRecord& record : backlog)
        {
            SerializeRecordToSink(sink, record);
        }
    }

    void LogRedirector::Serialize(const LogRecord& record)
    {
        bool bQueueRecord = false;
        {
            std::scoped_lock lock(m_Mutex);
            if (m_BacklogCapacity > 0)
            {
                m_Backlog.push_back(record);
                if (m_Backlog.size() > m_BacklogCapacity)
                {
                    m_Backlog.erase(m_Backlog.begin());
                }
            }
            bool bRequiresMainThreadSink = false;
            for (const Ant::SharedPtr<ILogSink>& sink : m_Sinks)
            {
                if (sink->RequiresMainThread())
                {
                    bRequiresMainThreadSink = true;
                    break;
                }
            }

            bQueueRecord =
                m_bAsyncEnabled.load(std::memory_order_acquire) &&
                record.m_Verbosity != LogVerbosity::Fatal &&
                !bRequiresMainThreadSink;
        }

        if (bQueueRecord)
        {
            m_AsyncQueue.Enqueue(record);
            return;
        }

        if (record.m_Verbosity == LogVerbosity::Fatal)
        {
            FlushQueuedRecords();
        }

        SerializeToSinks(record);
    }

    void LogRedirector::SetAsyncEnabled(bool bEnabled)
    {
        {
            std::scoped_lock lock(m_Mutex);
            m_bAsyncEnabled.store(bEnabled, std::memory_order_release);
        }

        if (!bEnabled)
        {
            FlushQueuedRecords();
        }
    }

    bool LogRedirector::IsAsyncEnabled() const noexcept
    {
        return m_bAsyncEnabled.load(std::memory_order_acquire);
    }

    void LogRedirector::SetMainThreadDispatcher(MainThreadDispatcher dispatcher)
    {
        std::scoped_lock lock(m_Mutex);
        m_MainThreadDispatcher = std::move(dispatcher);
    }

    void LogRedirector::FlushQueuedRecords()
    {
        std::vector<LogRecord> records = m_AsyncQueue.Drain();
        for (const LogRecord& record : records)
        {
            SerializeToSinks(record);
        }
    }

    void LogRedirector::Flush()
    {
        FlushQueuedRecords();
        std::vector<Ant::SharedPtr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            sinks = m_Sinks;
        }

        for (const Ant::SharedPtr<ILogSink>& sink : sinks)
        {
            sink->Flush();
        }
    }

    std::vector<LogRecord> LogRedirector::SnapshotBacklog() const
    {
        std::scoped_lock lock(m_Mutex);
        return m_Backlog;
    }

    void LogRedirector::SerializeRecordToSink(ILogSink& sink, const LogRecord& record)
    {
        if (record.m_Verbosity == LogVerbosity::Fatal && !sink.CanUseDuringFatal())
        {
            return;
        }

        if (!record.m_Fields.empty() && !sink.SupportsStructuredRecord())
        {
            LogRecord textRecord = record;
            textRecord.m_Fields.clear();
            sink.Serialize(textRecord);
            return;
        }

        sink.Serialize(record);
    }

    void LogRedirector::SerializeToSink(const Ant::SharedPtr<ILogSink>& sink, const LogRecord& record)
    {
        if (!sink->RequiresMainThread())
        {
            SerializeRecordToSink(*sink, record);
            return;
        }

        MainThreadDispatcher dispatcher;
        {
            std::scoped_lock lock(m_Mutex);
            dispatcher = m_MainThreadDispatcher;
        }

        if (!dispatcher)
        {
            return;
        }

        dispatcher(
            [sink, record]()
            {
                SerializeRecordToSink(*sink, record);
            });
    }

    void LogRedirector::SerializeToSinks(const LogRecord& record)
    {
        std::vector<Ant::SharedPtr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            sinks = m_Sinks;
        }

        for (const Ant::SharedPtr<ILogSink>& sink : sinks)
        {
            SerializeToSink(sink, record);
        }
    }
}
