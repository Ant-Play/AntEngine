#include "Misc/Assert.h"
#include "Misc/Build.h"
#include "Logging/Log.h"
#include "Misc/DiagnosticsReport.h"
#include "Templates/SharedPtr.h"

#include <catch_amalgamated.hpp>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace
{
    struct RecordedFailure
    {
        std::string Expression;
        std::string File;
        int Line = 0;
        std::string Message;
    };

    RecordedFailure g_LastFailure;
    int g_EnsureCount = 0;
    std::vector<Ant::Core::DiagnosticsReport> g_Reports;

    void ThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        g_LastFailure.Expression = context.Expression;
        g_LastFailure.File = context.Location.GetFile();
        g_LastFailure.Line = static_cast<int>(context.Location.GetLine());
        g_LastFailure.Message = context.Message;
        throw Ant::Core::AssertionException(context.Message);
    }

    void CountingEnsureHandler(const Ant::Core::AssertContext& context)
    {
        ++g_EnsureCount;
        g_LastFailure.Expression = context.Expression;
        g_LastFailure.File = context.Location.GetFile();
        g_LastFailure.Line = static_cast<int>(context.Location.GetLine());
        g_LastFailure.Message = context.Message;
    }

    void RecordingDiagnosticsReportHandler(const Ant::Core::DiagnosticsReport& report)
    {
        g_Reports.push_back(report);
    }

    struct ScopedDebugHandler
    {
        ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
            Ant::Core::Debug::SetEnsureHandler(&CountingEnsureHandler);
            g_LastFailure = {};
            g_EnsureCount = 0;
        }

        ~ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
            Ant::Core::Debug::SetEnsureHandler(nullptr);
        }
    };

    struct ScopedDiagnosticsReportHandler
    {
        ScopedDiagnosticsReportHandler()
        {
            g_Reports.clear();
            Ant::Core::Debug::SetDiagnosticsReportHandler(&RecordingDiagnosticsReportHandler);
        }

        ~ScopedDiagnosticsReportHandler()
        {
            Ant::Core::Debug::SetDiagnosticsReportHandler(nullptr);
        }
    };

    class MemoryLogSink final : public Ant::Core::ILogSink
    {
    public:
        void Serialize(const Ant::Core::LogRecord& record) override
        {
            Records.push_back(record);
        }

        void Flush() override
        {
            ++FlushCount;
        }

        std::vector<Ant::Core::LogRecord> Records;
        int FlushCount = 0;
    };

    class ScopedLogSink final
    {
    public:
        explicit ScopedLogSink(Ant::SharedPtr<MemoryLogSink> sink)
            : m_Sink(std::move(sink))
        {
            Ant::Core::Logger::Get().ClearSinks();
            Ant::Core::Logger::Get().AddSink(m_Sink);
        }

        ~ScopedLogSink()
        {
            Ant::Core::Logger::Get().ResetToDefaultSinks();
        }

    private:
        Ant::SharedPtr<MemoryLogSink> m_Sink;
    };

    bool TriggerEnsureOnceCallsite()
    {
        return ANT_ENSUREF(false, "once");
    }

    bool TriggerEnsureAlwaysCallsite()
    {
        return ANT_ENSURE_ALWAYSF(false, "always");
    }

    void TriggerNoReentryCallsite()
    {
        ANT_CHECK_NO_REENTRY();
    }

    void TriggerNoRecursionCallsite(int depth)
    {
        ANT_CHECK_NO_RECURSION();
        if (depth > 0)
        {
            TriggerNoRecursionCallsite(depth - 1);
        }
    }
}

TEST_CASE("ANT_CHECK reports expression, file, line, and message", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_THROWS_AS(([] { ANT_CHECKF(1 == 2, "bad value {}", 7); }()), Ant::Core::AssertionException);
    CHECK(g_LastFailure.Expression == std::string("1 == 2"));
    CHECK(g_LastFailure.File.find("AssertTests.cpp") != std::string::npos);
    CHECK(g_LastFailure.Line > 0);
    CHECK(g_LastFailure.Message == "bad value 7");
}

TEST_CASE("Core diagnostics build gates are defined", "[Core][Assert]")
{
    CHECK((ANT_DO_CHECK == 0 || ANT_DO_CHECK == 1));
    CHECK((ANT_DO_GUARD_SLOW == 0 || ANT_DO_GUARD_SLOW == 1));
    CHECK((ANT_DO_ENSURE == 0 || ANT_DO_ENSURE == 1));
    CHECK((ANT_NO_LOGGING == 0 || ANT_NO_LOGGING == 1));
}

TEST_CASE("ANT_VERIFY evaluates the expression before checking it", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    int value = 0;
    const bool result = ANT_VERIFY(++value == 1);

    CHECK(result);
    CHECK(value == 1);
}

TEST_CASE("ANT_VERIFY evaluates a failing expression exactly once", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    int attempts = 0;

    CHECK_THROWS_AS(
        (void)ANT_VERIFYF((++attempts, false), "verify failed"),
        Ant::Core::AssertionException);
    CHECK(attempts == 1);
}

TEST_CASE("ANT_ENSURE returns false and records a recoverable failure", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    const bool result = ANT_ENSUREF(false, "recoverable {}", 42);

    CHECK_FALSE(result);
    CHECK(g_LastFailure.Expression == std::string("false"));
    CHECK(g_LastFailure.Message == "recoverable 42");
}

TEST_CASE("ANT_ENSURE emits a LogCore warning record", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    const bool result = ANT_ENSUREF(false, "recoverable {}", 42);

    CHECK_FALSE(result);
    const bool bFound = std::any_of(
        sink->Records.begin(),
        sink->Records.end(),
        [](const Ant::Core::LogRecord& record)
        {
            return record.m_Category.ToString() == "LogCore" &&
                record.m_Verbosity == Ant::Core::LogVerbosity::Warning &&
                record.m_Message == "Ensure failed: false - recoverable 42";
        });
    CHECK(bFound);
}

TEST_CASE("ANT_ENSURE reports once for repeated failures at one callsite", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_FALSE(TriggerEnsureOnceCallsite());
    CHECK_FALSE(TriggerEnsureOnceCallsite());

    CHECK(g_EnsureCount == 1);
    CHECK(std::count_if(
              sink->Records.begin(),
              sink->Records.end(),
              [](const Ant::Core::LogRecord& record)
              {
                  return record.m_Category.ToString() == "LogCore" &&
                      record.m_Verbosity == Ant::Core::LogVerbosity::Warning &&
                      record.m_Message == "Ensure failed: false - once";
              }) == 1);
}

TEST_CASE("ANT_ENSURE_ALWAYS reports every failure", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_FALSE(TriggerEnsureAlwaysCallsite());
    CHECK_FALSE(TriggerEnsureAlwaysCallsite());

    CHECK(g_EnsureCount == 2);
    CHECK(std::count_if(
              sink->Records.begin(),
              sink->Records.end(),
              [](const Ant::Core::LogRecord& record)
              {
                  return record.m_Category.ToString() == "LogCore" &&
                      record.m_Verbosity == Ant::Core::LogVerbosity::Warning &&
                      record.m_Message == "Ensure failed: false - always";
              }) == 2);
}

TEST_CASE("ANT_CHECK emits a LogCore fatal record before assertion handling", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_THROWS_AS(([] { ANT_CHECKF(false, "fatal {}", 7); }()), Ant::Core::AssertionException);

    const bool bFound = std::any_of(
        sink->Records.begin(),
        sink->Records.end(),
        [](const Ant::Core::LogRecord& record)
        {
            return record.m_Category.ToString() == "LogCore" &&
                record.m_Verbosity == Ant::Core::LogVerbosity::Fatal &&
                record.m_Message == "Check failed: false - fatal 7";
        });
    CHECK(bFound);
}

TEST_CASE("ANT_ENSURE captures an ensure diagnostics report", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    ScopedDiagnosticsReportHandler reportHandler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_FALSE(ANT_ENSUREF(false, "report {}", 11));

    REQUIRE(g_Reports.size() == 1);
    CHECK(g_Reports[0].m_Kind == Ant::Core::DiagnosticsReportKind::Ensure);
    CHECK(g_Reports[0].m_Expression == "false");
    CHECK(g_Reports[0].m_Message == "report 11");
    CHECK(std::string(g_Reports[0].m_Source.GetFile()).find("AssertTests.cpp") != std::string::npos);
}

TEST_CASE("ANT_CHECK captures a fatal diagnostics report before assertion handling", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    ScopedDiagnosticsReportHandler reportHandler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_THROWS_AS(([] { ANT_CHECKF(false, "fatal report {}", 13); }()), Ant::Core::AssertionException);

    REQUIRE(g_Reports.size() == 1);
    CHECK(g_Reports[0].m_Kind == Ant::Core::DiagnosticsReportKind::Fatal);
    CHECK(g_Reports[0].m_Expression == "false");
    CHECK(g_Reports[0].m_Message == "fatal report 13");
    CHECK(std::string(g_Reports[0].m_Source.GetFile()).find("AssertTests.cpp") != std::string::npos);
}

TEST_CASE("ANT_CHECK_NO_REENTRY fails on the second entry", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_NOTHROW(TriggerNoReentryCallsite());
    CHECK_THROWS_AS(TriggerNoReentryCallsite(), Ant::Core::AssertionException);
}

TEST_CASE("ANT_CHECK_NO_RECURSION fails on recursive entry", "[Core][Assert]")
{
    ScopedDebugHandler handler;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    CHECK_THROWS_AS(TriggerNoRecursionCallsite(1), Ant::Core::AssertionException);
    CHECK_NOTHROW(TriggerNoRecursionCallsite(0));
}
