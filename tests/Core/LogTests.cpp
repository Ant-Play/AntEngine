#include "Logging/Log.h"
#include "Logging/LogRegistry.h"
#include "Templates/SharedPtr.h"

#include <catch_amalgamated.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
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
