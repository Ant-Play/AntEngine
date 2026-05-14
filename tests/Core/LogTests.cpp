#include <Ant/Core/Log.h>

#include <catch_amalgamated.hpp>
#include <memory>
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

        std::vector<Ant::Core::LogRecord> Records;
    };

    class ScopedLogSink final
    {
    public:
        explicit ScopedLogSink(std::shared_ptr<MemoryLogSink> sink)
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
        std::shared_ptr<MemoryLogSink> m_Sink;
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
    auto sink = std::make_shared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "hello {}", 17);

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].Category == "LogCoreTests");
    CHECK(sink->Records[0].Verbosity == Ant::Core::LogVerbosity::Display);
    CHECK(sink->Records[0].Message == "hello 17");
}

TEST_CASE("ANT_LOG filters before formatting inactive messages", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);
    const ScopedCategoryVerbosity scopedVerbosity(LogCoreTests, Ant::Core::LogVerbosity::Warning);

    int sideEffect = 0;

    ANT_LOG(LogCoreTests, Verbose, "{}", ++sideEffect);

    CHECK(sideEffect == 0);
    CHECK(sink->Records.empty());
}

TEST_CASE("ANT_CLOG only logs when condition is true", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_CLOG(false, LogCoreTests, Warning, "hidden");
    ANT_CLOG(true, LogCoreTests, Warning, "visible");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].Message == "visible");
}

TEST_CASE("ANT_LOG records a timestamp", "[Core][Log]")
{
    auto sink = std::make_shared<MemoryLogSink>();
    const ScopedLogSink scopedSink(sink);

    ANT_LOG(LogCoreTests, Display, "timed");

    REQUIRE(sink->Records.size() == 1);
    CHECK(sink->Records[0].TimeSeconds > 0.0);
}
