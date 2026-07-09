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
            sinkToReplay->Serialize(record);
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
        std::scoped_lock lock(m_Mutex);
        for (const LogRecord& record : m_Backlog)
        {
            sink.Serialize(record);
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
            bQueueRecord =
                m_bAsyncEnabled.load(std::memory_order_acquire) &&
                record.m_Verbosity != LogVerbosity::Fatal;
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

    void LogRedirector::SerializeToSinks(const LogRecord& record)
    {
        std::vector<Ant::SharedPtr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            sinks = m_Sinks;
        }

        for (const Ant::SharedPtr<ILogSink>& sink : sinks)
        {
            sink->Serialize(record);
        }
    }
}
