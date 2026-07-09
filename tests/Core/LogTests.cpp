#include "Logging/AsyncLogQueue.h"
#include "Logging/Log.h"
#include "Logging/LogCommand.h"
#include "Logging/LogFormatter.h"
#include "Logging/LogRegistry.h"
#include "Logging/LogRedirector.h"
#include "Logging/StructuredLog.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Misc/StackTrace.h"
#include "Templates/SharedPtr.h"

#include <catch_amalgamated.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogCoreTests, Log, VeryVerbose);

namespace
{
    class MemoryLogSink final : public Ant::Core::ILogSink
    {
    public:
        void Serialize(const Ant::Core::LogRecord& record) override
        {
            Records.push_back(record);
        }

        [[nodiscard]] bool SupportsStructuredRecord() const noexcept override
        {
            return true;
        }

        void Flush() override
        {
            ++FlushCount;
        }

        std::vector<Ant::Core::LogRecord> Records;
        int FlushCount = 0;
    };

    class ConfigurableLogSink final : public Ant::Core::ILogSink
    {
    public:
        void Serialize(const Ant::Core::LogRecord& record) override
        {
            Records.push_back(record);
        }

        [[nodiscard]] bool CanUseDuringFatal() const noexcept override
        {
            return m_bCanUseDuringFatal;
        }

        [[nodiscard]] bool RequiresMainThread() const noexcept override
        {
            return m_bRequiresMainThread;
        }

        [[nodiscard]] bool SupportsStructuredRecord() const noexcept override
        {
            return m_bSupportsStructuredRecord;
        }

        bool m_bCanUseDuringFatal = true;
        bool m_bRequiresMainThread = false;
        bool m_bSupportsStructuredRecord = false;
        std::vector<Ant::Core::LogRecord> Records;
    };

#if defined(ANT_LOG_CONTEXT)
#define ANT_TEST_HAS_LOG_CONTEXT 1
#else
#define ANT_TEST_HAS_LOG_CONTEXT 0
#endif

#if defined(ANT_LOG_STRUCTURED)
#define ANT_TEST_HAS_LOG_STRUCTURED 1
#else
#define ANT_TEST_HAS_LOG_STRUCTURED 0
#endif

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

    class ScopedCategoryVerbosity final
    {
    public:
        ScopedCategoryVerbosity(Ant::Core::LogCategory& category, Ant::Core::LogVerbosity verbosity)
            : m_Category(category)
            , m_PreviousVerbosity(category.GetVerbosity())
        {
            m_Category.SetVerbosity(verbosity);
        }

        ~ScopedCategoryVerbosity()
        {
            m_Category.SetVerbosity(m_PreviousVerbosity);
        }

    private:
        Ant::Core::LogCategory& m_Category;
        Ant::Core::LogVerbosity m_PreviousVerbosity;
    };

    bool g_bAssertHandlerInvoked = false;

    void RecordingThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        g_bAssertHandlerInvoked = true;
        throw Ant::Core::AssertionException(context.Message);
    }

    class ScopedLogRegistryOverrides final
    {
    public:
        ~ScopedLogRegistryOverrides()
        {
            Ant::Core::LogRegistry::Get().ResetAllCategoryVerbosity();
            Ant::Core::LogRegistry::Get().ClearGlobalVerbosityOverride();
            (void)Ant::Core::LogRegistry::Get().SetBreakOnLog("LogCoreTests", false);
        }
    };

    const Ant::Core::LogCategorySnapshot* FindSnapshot(
        const std::vector<Ant::Core::LogCategorySnapshot>& snapshots,
        std::string_view categoryName)
    {
        const auto found = std::find_if(
            snapshots.begin(),
            snapshots.end(),
            [categoryName](const Ant::Core::LogCategorySnapshot& snapshot)
            {
                return snapshot.m_Name == categoryName;
            });
        return found == snapshots.end() ? nullptr : &*found;
    }

    Ant::Core::LogRecord MakeTestRecord(std::uint64_t sequence, std::string message)
    {
        Ant::Core::LogRecord record;
        record.m_Sequence = sequence;
        record.m_Category = Ant::Name("LogCoreTests");
        record.m_Verbosity = Ant::Core::LogVerbosity::Display;
        record.m_Source = Ant::SourceLocation::Current();
        record.m_Message = std::move(message);
        return record;
    }
}

TEST_CASE("ANT_LOG writes active records to registered sinks", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "hello {}", 17);

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Category.ToString() == "LogCoreTests");
    CHECK(sink->Records[0].m_Verbosity == Ant::Core::LogVerbosity::Display);
    CHECK(sink->Records[0].m_Message == "hello 17");
}

TEST_CASE("ANT_LOG filters before formatting inactive messages", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);
    const ScopedCategoryVerbosity scopedVerbosity(LogCoreTests, Ant::Core::LogVerbosity::Warning);

    int sideEffect = 0;

    ANT_LOG(LogCoreTests, Verbose, "{}", ++sideEffect);

    CHECK(sideEffect == 0);
    CHECK(sink->Records.empty());
}

TEST_CASE("ANT_CLOG only logs when condition is true", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_CLOG(false, LogCoreTests, Warning, "hidden");
    ANT_CLOG(true, LogCoreTests, Warning, "visible");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "visible");
}

TEST_CASE("ANT_CLOG checks suppression before evaluating condition", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    REQUIRE(Ant::Core::LogRegistry::Get().SetCategoryVerbosity(
        "LogCoreTests",
        Ant::Core::LogVerbosity::Warning));
    int conditionSideEffect = 0;

    ANT_CLOG(++conditionSideEffect > 0, LogCoreTests, Verbose, "hidden");

    CHECK(conditionSideEffect == 0);
    CHECK(sink->Records.empty());
}

TEST_CASE("ANT_CLOG keeps format arguments lazy when condition is false", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    int formatSideEffect = 0;

    ANT_CLOG(false, LogCoreTests, Warning, "{}", ++formatSideEffect);

    CHECK(formatSideEffect == 0);
    CHECK(sink->Records.empty());
}

TEST_CASE("ANT_LOG records a timestamp", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "timed");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_TimeSeconds > 0.0);
}

TEST_CASE("ANT_LOG records rich source and thread metadata", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "metadata {}", 1);

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Sequence > 0);
    CHECK(sink->Records[0].m_Source.GetLine() > 0);
    CHECK(!sink->Records[0].m_ThreadIdText.empty());
}

TEST_CASE("Log macro source consumes diagnostics build gates", "[Core][Log][Source]")
{
    const std::filesystem::path logHeader =
        std::filesystem::path(ANT_CORE_PUBLIC_DIR) / "Logging" / "Log.h";
    std::ifstream input(logHeader);
    REQUIRE(input);
    const std::string source{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>() };

    CHECK(source.find("ANT_NO_LOGGING") != std::string::npos);
    CHECK(source.find("ANT_LOG_INCLUDE_SOURCE_LOCATION") != std::string::npos);
    CHECK(source.find("ANT_LOG_COMPILED_IN_MINIMUM_VERBOSITY") != std::string::npos);
}

TEST_CASE("Structured logs store fields on the record", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    Ant::Core::Logger::Get().LogStructured(
        LogCoreTests,
        Ant::Core::LogVerbosity::Display,
        Ant::SourceLocation::Current(),
        "asset loaded",
        {
            ANT_LOG_FIELD("Asset", "ExampleMesh"),
            ANT_LOG_FIELD("Count", 3),
        });

    REQUIRE(sink->Records.size() == 1);
    REQUIRE(sink->Records[0].m_Fields.size() == 2);
    CHECK(sink->Records[0].m_Fields[0].m_Name == "Asset");
    CHECK(sink->Records[0].m_Fields[0].m_Value == "ExampleMesh");
    CHECK(sink->Records[0].m_Fields[1].m_Name == "Count");
    CHECK(sink->Records[0].m_Fields[1].m_Value == "3");
}

TEST_CASE("Structured log macros emit context fields", "[Core][Log]")
{
#if ANT_TEST_HAS_LOG_CONTEXT && ANT_TEST_HAS_LOG_STRUCTURED
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG_STRUCTURED(
        LogCoreTests,
        Display,
        "asset loaded",
        ANT_LOG_FIELD("Asset", "ExampleMesh"),
        ANT_LOG_CONTEXT("Phase", "Import"));

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "asset loaded");
    REQUIRE(sink->Records[0].m_Fields.size() == 2);
    CHECK(sink->Records[0].m_Fields[0].m_Name == "Asset");
    CHECK(sink->Records[0].m_Fields[0].m_Value == "ExampleMesh");
    CHECK(sink->Records[0].m_Fields[1].m_Name == "Phase");
    CHECK(sink->Records[0].m_Fields[1].m_Value == "Import");
#else
    FAIL("ANT_LOG_CONTEXT and ANT_LOG_STRUCTURED must be defined");
#endif
}

TEST_CASE("Structured log formatters expose fields", "[Core][Log]")
{
    Ant::Core::LogRecord record = MakeTestRecord(17, "loaded\nasset");
    record.m_TimeSeconds = 1.25;
    record.m_ThreadIdText = "thread-a";
    record.m_Source = Ant::SourceLocation("Asset.cpp", 42, "LoadAsset");
    record.m_Fields.push_back(Ant::Core::LogField{.m_Name = "Asset", .m_Value = "Example\"Mesh"});

    const std::string verbose = Ant::Core::FormatLogRecordVerbose(record);
    CHECK(verbose.find("seq=17") != std::string::npos);
    CHECK(verbose.find("thread=thread-a") != std::string::npos);
    CHECK(verbose.find("Asset.cpp:42") != std::string::npos);
    CHECK(verbose.find("Asset=Example\"Mesh") != std::string::npos);

    const std::string json = Ant::Core::FormatLogRecordJsonLine(record);
    CHECK(json.find("\"sequence\":17") != std::string::npos);
    CHECK(json.find("\"message\":\"loaded\\nasset\"") != std::string::npos);
    CHECK(json.find("\"Asset\":\"Example\\\"Mesh\"") != std::string::npos);
}

TEST_CASE("DiagnosticsReport formats failure context and backlog", "[Core][Log]")
{
    Ant::Core::DiagnosticsReport report;
    report.m_Kind = Ant::Core::DiagnosticsReportKind::Fatal;
    report.m_Expression = "value != nullptr";
    report.m_Message = "missing asset";
    report.m_Source = Ant::SourceLocation("Asset.cpp", 42, "LoadAsset");
    report.m_ThreadIdText = "thread-a";
    report.m_Backlog.push_back(MakeTestRecord(1, "before failure"));

    const std::string text = Ant::Core::FormatDiagnosticsReport(report);

    CHECK(text.find("Kind: Fatal") != std::string::npos);
    CHECK(text.find("Expression: value != nullptr") != std::string::npos);
    CHECK(text.find("Message: missing asset") != std::string::npos);
    CHECK(text.find("Asset.cpp:42") != std::string::npos);
    CHECK(text.find("[Display][LogCoreTests] before failure") != std::string::npos);
}

TEST_CASE("DiagnosticsReport writes text files", "[Core][Log]")
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "antengine-diagnostics-report-test.txt";
    std::filesystem::remove(path);

    Ant::Core::DiagnosticsReport report;
    report.m_Kind = Ant::Core::DiagnosticsReportKind::Ensure;
    report.m_Expression = "false";
    report.m_Message = "recoverable";
    report.m_Source = Ant::SourceLocation("Assert.cpp", 7, "Check");

    REQUIRE(Ant::Core::WriteDiagnosticsReport(report, path));
    std::string text;
    {
        std::ifstream input(path);
        text.assign(std::istreambuf_iterator<char>(input), {});
    }
    CHECK(text.find("Kind: Ensure") != std::string::npos);
    CHECK(text.find("recoverable") != std::string::npos);
    std::filesystem::remove(path);
}

TEST_CASE("Stack trace facade returns non-empty text", "[Core][Log]")
{
    CHECK_FALSE(Ant::Core::CaptureStackTraceText().empty());
}

TEST_CASE("LogRegistry runtime override filters categories", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    Ant::Core::LogRegistry::Get().SetVerbosityOverride(
        "LogCoreTests",
        Ant::Core::LogVerbosity::Warning);
    ANT_LOG(LogCoreTests, Verbose, "hidden");
    ANT_LOG(LogCoreTests, Error, "visible");
    Ant::Core::LogRegistry::Get().ClearVerbosityOverride("LogCoreTests");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "visible");
}

TEST_CASE("LogRegistry enumerates registered categories", "[Core][Log]")
{
    const std::vector<Ant::Core::LogCategorySnapshot> snapshots =
        Ant::Core::LogRegistry::Get().GetCategorySnapshots();

    const Ant::Core::LogCategorySnapshot* snapshot = FindSnapshot(snapshots, "LogCoreTests");
    REQUIRE(snapshot != nullptr);
    CHECK(snapshot->m_DefaultVerbosity == Ant::Core::LogVerbosity::Log);
    CHECK(snapshot->m_CompileTimeVerbosity == Ant::Core::LogVerbosity::VeryVerbose);
}

TEST_CASE("LogRegistry category override can be set and reset by name", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;

    REQUIRE(Ant::Core::LogRegistry::Get().SetCategoryVerbosity(
        "LogCoreTests",
        Ant::Core::LogVerbosity::Warning));
    CHECK(
        Ant::Core::LogRegistry::Get().ResolveVerbosity(LogCoreTests) ==
        Ant::Core::LogVerbosity::Warning);

    REQUIRE(Ant::Core::LogRegistry::Get().ResetCategoryVerbosity("LogCoreTests"));
    CHECK(
        Ant::Core::LogRegistry::Get().ResolveVerbosity(LogCoreTests) ==
        Ant::Core::LogVerbosity::Log);
}

TEST_CASE("LogRegistry global override suppresses verbose logs across categories", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    Ant::Core::LogRegistry::Get().SetGlobalVerbosityOverride(Ant::Core::LogVerbosity::Error);

    ANT_LOG(LogCoreTests, Warning, "hidden by global override");
    ANT_LOG(LogCoreTests, Error, "visible by global override");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "visible by global override");
}

TEST_CASE("LogRegistry global override can widen category verbosity", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    Ant::Core::LogRegistry::Get().SetGlobalVerbosityOverride(
        Ant::Core::LogVerbosity::VeryVerbose);

    ANT_LOG(LogCoreTests, Verbose, "visible verbose by global override");
    ANT_LOG(LogCoreTests, VeryVerbose, "visible veryverbose by global override");

    REQUIRE(sink->Records.size() == 2);
    CHECK(sink->Records[0].m_Message == "visible verbose by global override");
    CHECK(sink->Records[1].m_Message == "visible veryverbose by global override");
}

TEST_CASE("LogRegistry break-on-log flag is visible in snapshots", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;

    REQUIRE(Ant::Core::LogRegistry::Get().SetBreakOnLog("LogCoreTests", true));

    const std::vector<Ant::Core::LogCategorySnapshot> snapshots =
        Ant::Core::LogRegistry::Get().GetCategorySnapshots();
    const Ant::Core::LogCategorySnapshot* snapshot = FindSnapshot(snapshots, "LogCoreTests");
    REQUIRE(snapshot != nullptr);
    CHECK(snapshot->m_bBreakOnLog);
}

TEST_CASE("LogRegistry break-on-log triggers assertion on matching logs", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    struct ScopedAssertHandler
    {
        ScopedAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(
                [](const Ant::Core::AssertContext& context)
                {
                    throw Ant::Core::AssertionException(context.Message);
                });
        }

        ~ScopedAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    } handler;

    REQUIRE(Ant::Core::LogRegistry::Get().SetBreakOnLog("LogCoreTests", true));

    CHECK_THROWS_AS(
        ([] { ANT_LOG(LogCoreTests, Warning, "break requested"); }()),
        Ant::Core::AssertionException);
}

TEST_CASE("ApplyLogCommand list returns registered categories", "[Core][Log]")
{
    const Ant::Result<Ant::Core::LogCommandOutput, std::string> result =
        Ant::Core::ApplyLogCommand("list");

    REQUIRE(result);
    CHECK(std::any_of(
        result.GetValue().m_Lines.begin(),
        result.GetValue().m_Lines.end(),
        [](const std::string& line)
        {
            return line.find("LogCoreTests") != std::string::npos;
        }));
}

TEST_CASE("ApplyLogCommand applies category verbosity overrides", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;

    const Ant::Result<Ant::Core::LogCommandOutput, std::string> result =
        Ant::Core::ApplyLogCommand("LogCoreTests Warning");

    REQUIRE(result);
    CHECK(
        Ant::Core::LogRegistry::Get().ResolveVerbosity(LogCoreTests) ==
        Ant::Core::LogVerbosity::Warning);
}

TEST_CASE("ApplyLogCommand global override suppresses warning logs", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    REQUIRE(Ant::Core::ApplyLogCommand("global Error"));

    ANT_LOG(LogCoreTests, Warning, "hidden by command");
    ANT_LOG(LogCoreTests, Error, "visible by command");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "visible by command");
}

TEST_CASE("ApplyLogCommand reset clears overrides", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;

    REQUIRE(Ant::Core::ApplyLogCommand("LogCoreTests Warning"));
    REQUIRE(Ant::Core::ApplyLogCommand("global Error"));
    REQUIRE(Ant::Core::ApplyLogCommand("reset"));

    CHECK(
        Ant::Core::LogRegistry::Get().ResolveVerbosity(LogCoreTests) ==
        Ant::Core::LogVerbosity::Log);
}

TEST_CASE("ApplyLogCommand reports invalid verbosity", "[Core][Log]")
{
    const Ant::Result<Ant::Core::LogCommandOutput, std::string> result =
        Ant::Core::ApplyLogCommand("LogCoreTests Loudly");

    REQUIRE_FALSE(result);
    CHECK(result.GetError().find("Unknown verbosity") != std::string::npos);
}

TEST_CASE("ApplyLogCommandList applies comma separated commands in order", "[Core][Log]")
{
    const ScopedLogRegistryOverrides scopedOverrides;

    const Ant::Result<Ant::Core::LogCommandOutput, std::string> result =
        Ant::Core::ApplyLogCommandList("LogCoreTests Warning, LogCoreTests default");

    REQUIRE(result);
    CHECK(
        Ant::Core::LogRegistry::Get().ResolveVerbosity(LogCoreTests) ==
        Ant::Core::LogVerbosity::Log);
}

TEST_CASE("Logger sends records to multiple sinks", "[Core][Log]")
{
    auto first = Ant::MakeShared<MemoryLogSink>();
    auto second = Ant::MakeShared<MemoryLogSink>();
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(first);
    Ant::Core::Logger::Get().AddSink(second);

    ANT_LOG(LogCoreTests, Display, "fanout");

    CHECK(first->Records.size() == 1);
    CHECK(second->Records.size() == 1);
    Ant::Core::Logger::Get().ResetToDefaultSinks();
}

TEST_CASE("Logger can replay backlog to a newly added sink", "[Core][Log]")
{
    Ant::Core::Logger::Get().ClearSinks();
    ANT_LOG(LogCoreTests, Display, "boot backlog replay marker");

    auto sink = Ant::MakeShared<MemoryLogSink>();
    Ant::Core::Logger::Get().AddSink(
        sink,
        Ant::Core::LogBacklogReplay::Replay);

    const bool bFound = std::any_of(
        sink->Records.begin(),
        sink->Records.end(),
        [](const Ant::Core::LogRecord& record)
        {
            return record.m_Message == "boot backlog replay marker";
        });
    CHECK(bFound);
    Ant::Core::Logger::Get().ResetToDefaultSinks();
}

TEST_CASE("LogRedirector keeps bounded backlog and replays it to new sinks", "[Core][Log]")
{
    Ant::Core::LogRedirector redirector(2);
    redirector.Serialize(MakeTestRecord(1, "one"));
    redirector.Serialize(MakeTestRecord(2, "two"));
    redirector.Serialize(MakeTestRecord(3, "three"));

    const std::vector<Ant::Core::LogRecord> backlog = redirector.SnapshotBacklog();
    REQUIRE(backlog.size() == 2);
    CHECK(backlog[0].m_Message == "two");
    CHECK(backlog[1].m_Message == "three");

    auto sink = Ant::MakeShared<MemoryLogSink>();
    redirector.AddSink(sink, true);

    REQUIRE(sink->Records.size() == 2);
    CHECK(sink->Records[0].m_Message == "two");
    CHECK(sink->Records[1].m_Message == "three");
}

TEST_CASE("AsyncLogQueue drains queued records in order", "[Core][Log]")
{
    Ant::Core::AsyncLogQueue queue;

    queue.Enqueue(MakeTestRecord(1, "one"));
    queue.Enqueue(MakeTestRecord(2, "two"));

    CHECK(queue.GetPendingCount() == 2);
    const std::vector<Ant::Core::LogRecord> records = queue.Drain();
    REQUIRE(records.size() == 2);
    CHECK(records[0].m_Message == "one");
    CHECK(records[1].m_Message == "two");
    CHECK(queue.GetPendingCount() == 0);
}

TEST_CASE("LogRedirector async mode queues non-fatal records until flushed", "[Core][Log]")
{
    Ant::Core::LogRedirector redirector(4);
    auto sink = Ant::MakeShared<MemoryLogSink>();
    redirector.AddSink(sink, false);

    redirector.SetAsyncEnabled(true);
    CHECK(redirector.IsAsyncEnabled());

    redirector.Serialize(MakeTestRecord(1, "queued"));
    CHECK(sink->Records.empty());

    redirector.FlushQueuedRecords();
    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Message == "queued");
}

TEST_CASE("LogRedirector fatal records flush queued records before themselves", "[Core][Log]")
{
    Ant::Core::LogRedirector redirector(4);
    auto sink = Ant::MakeShared<MemoryLogSink>();
    redirector.AddSink(sink, false);
    redirector.SetAsyncEnabled(true);

    Ant::Core::LogRecord queued = MakeTestRecord(1, "queued before fatal");
    Ant::Core::LogRecord fatal = MakeTestRecord(2, "fatal");
    fatal.m_Verbosity = Ant::Core::LogVerbosity::Fatal;

    redirector.Serialize(queued);
    redirector.Serialize(fatal);

    REQUIRE(sink->Records.size() == 2);
    CHECK(sink->Records[0].m_Message == "queued before fatal");
    CHECK(sink->Records[1].m_Message == "fatal");
}

TEST_CASE("LogRedirector consumes sink traits while routing records", "[Core][Log]")
{
    Ant::Core::LogRedirector redirector(4);
    auto nonFatalSink = Ant::MakeShared<ConfigurableLogSink>();
    auto mainThreadSink = Ant::MakeShared<ConfigurableLogSink>();
    auto textOnlySink = Ant::MakeShared<ConfigurableLogSink>();
    auto structuredSink = Ant::MakeShared<ConfigurableLogSink>();

    nonFatalSink->m_bCanUseDuringFatal = false;
    mainThreadSink->m_bRequiresMainThread = true;
    structuredSink->m_bSupportsStructuredRecord = true;

    redirector.AddSink(nonFatalSink, false);
    redirector.AddSink(mainThreadSink, false);
    redirector.AddSink(textOnlySink, false);
    redirector.AddSink(structuredSink, false);

    redirector.SetAsyncEnabled(true);

    Ant::Core::LogRecord structured = MakeTestRecord(1, "structured");
    structured.m_Fields.push_back(ANT_LOG_FIELD("Asset", "ExampleMesh"));
    redirector.Serialize(structured);

    CHECK(mainThreadSink->Records.empty());
    REQUIRE(textOnlySink->Records.size() == 1);
    CHECK(textOnlySink->Records[0].m_Fields.empty());
    REQUIRE(structuredSink->Records.size() == 1);
    REQUIRE(structuredSink->Records[0].m_Fields.size() == 1);
    CHECK(structuredSink->Records[0].m_Fields[0].m_Name == "Asset");

    Ant::Core::LogRecord fatal = MakeTestRecord(2, "fatal");
    fatal.m_Verbosity = Ant::Core::LogVerbosity::Fatal;
    redirector.Serialize(fatal);

    REQUIRE(nonFatalSink->Records.size() == 1);
    CHECK(nonFatalSink->Records[0].m_Message == "structured");
}

TEST_CASE("LogRedirector dispatches main-thread sinks through dispatcher", "[Core][Log]")
{
    Ant::Core::LogRedirector redirector(4);
    auto mainThreadSink = Ant::MakeShared<ConfigurableLogSink>();
    mainThreadSink->m_bRequiresMainThread = true;

    std::vector<std::function<void()>> dispatchedWork;
    redirector.SetMainThreadDispatcher(
        [&dispatchedWork](std::function<void()> work)
        {
            dispatchedWork.push_back(std::move(work));
        });
    redirector.AddSink(mainThreadSink, false);
    redirector.SetAsyncEnabled(true);

    redirector.Serialize(MakeTestRecord(1, "main thread only"));

    CHECK(mainThreadSink->Records.empty());
    REQUIRE(dispatchedWork.size() == 1);

    dispatchedWork[0]();
    REQUIRE(mainThreadSink->Records.size() == 1);
    CHECK(mainThreadSink->Records[0].m_Message == "main thread only");
}

TEST_CASE("RingBufferLogSink preserves newest records", "[Core][Log]")
{
    Ant::SharedPtr<Ant::Core::RingBufferLogSink> ring =
        Ant::Core::MakeRingBufferLogSink(2);
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(ring);

    ANT_LOG(LogCoreTests, Display, "one");
    ANT_LOG(LogCoreTests, Display, "two");
    ANT_LOG(LogCoreTests, Display, "three");

    const std::vector<Ant::Core::LogRecord> records = ring->Snapshot();
    REQUIRE(records.size() == 2);
    CHECK(records[0].m_Message == "two");
    CHECK(records[1].m_Message == "three");
    Ant::Core::Logger::Get().ResetToDefaultSinks();
}

TEST_CASE("FileLogSink writes formatted records", "[Core][Log]")
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "antengine-log-test.txt";
    std::filesystem::remove(path);

    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(Ant::Core::MakeFileLogSink(path));
    ANT_LOG(LogCoreTests, Display, "file {}", 3);
    Ant::Core::Logger::Get().Flush();
    Ant::Core::Logger::Get().ResetToDefaultSinks();

    std::string text;
    {
        std::ifstream input(path);
        text.assign(std::istreambuf_iterator<char>(input), {});
    }
    CHECK(text.find("[Display][LogCoreTests] file 3") != std::string::npos);
    std::filesystem::remove(path);
}

TEST_CASE("Log sinks expose initial trait policy", "[Core][Log]")
{
    const std::filesystem::path filePath =
        std::filesystem::temp_directory_path() / "antengine-log-traits-test.txt";

    {
        const Ant::SharedPtr<Ant::Core::ILogSink> consoleSink =
            Ant::Core::MakeConsoleLogSink();
        const Ant::SharedPtr<Ant::Core::ILogSink> fileSink =
            Ant::Core::MakeFileLogSink(filePath);
        const Ant::SharedPtr<Ant::Core::ILogSink> debuggerSink =
            Ant::Core::MakeDebuggerLogSink();
        const Ant::SharedPtr<Ant::Core::RingBufferLogSink> ringSink =
            Ant::Core::MakeRingBufferLogSink(2);

        CHECK(consoleSink->CanUseDuringFatal());
        CHECK_FALSE(consoleSink->RequiresMainThread());
        CHECK_FALSE(consoleSink->SupportsStructuredRecord());

        CHECK(fileSink->CanUseDuringFatal());
        CHECK_FALSE(fileSink->RequiresMainThread());
        CHECK_FALSE(fileSink->SupportsStructuredRecord());

        CHECK(debuggerSink->CanUseDuringFatal());
        CHECK_FALSE(debuggerSink->RequiresMainThread());
        CHECK_FALSE(debuggerSink->SupportsStructuredRecord());

        CHECK_FALSE(ringSink->CanUseDuringFatal());
        CHECK_FALSE(ringSink->RequiresMainThread());
        CHECK(ringSink->SupportsStructuredRecord());
    }

    std::filesystem::remove(filePath);
}

TEST_CASE("LogCommand includes format for std format usage", "[Core][Log][Source]")
{
    const std::filesystem::path sourcePath =
        std::filesystem::path(ANT_ENGINE_SOURCE_DIR) /
        "engine/Runtime/Core/Private/Logging/LogCommand.cpp";
    std::ifstream input(sourcePath);
    REQUIRE(input);
    const std::string source{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>() };

    CHECK(source.find("#include <format>") != std::string::npos);
    CHECK(source.find("std::format(") != std::string::npos);
}

TEST_CASE("Fatal logs flush sinks before assertion handling", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    struct ScopedAssertHandler
    {
        ScopedAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(
                [](const Ant::Core::AssertContext& context)
                {
                    throw Ant::Core::AssertionException(context.Message);
                });
        }

        ~ScopedAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    } handler;

    CHECK_THROWS_AS(
        ([] { ANT_LOG(LogCoreTests, Fatal, "fatal path"); }()),
        Ant::Core::AssertionException);
    CHECK(sink->FlushCount == 1);
}

TEST_CASE("Fatal logs can be recorded and flushed without assertion handling", "[Core][Log]")
{
    auto sink = Ant::MakeShared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    struct ScopedAssertHandler
    {
        ScopedAssertHandler()
        {
            g_bAssertHandlerInvoked = false;
            Ant::Core::Debug::SetAssertHandler(&RecordingThrowingAssertHandler);
        }

        ~ScopedAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    } handler;

    CHECK_NOTHROW(Ant::Core::Logger::Get().Log(
        LogCoreTests,
        Ant::Core::LogVerbosity::Fatal,
        Ant::SourceLocation::Current(),
        "record only",
        Ant::Core::LogFatalBehavior::RecordOnly));

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].m_Verbosity == Ant::Core::LogVerbosity::Fatal);
    CHECK(sink->Records[0].m_Message == "record only");
    CHECK(sink->FlushCount == 1);
    CHECK_FALSE(g_bAssertHandlerInvoked);
}
