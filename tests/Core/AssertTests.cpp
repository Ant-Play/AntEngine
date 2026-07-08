#include "Misc/Assert.h"

#include <catch_amalgamated.hpp>
#include <string>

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
        g_LastFailure.Expression = context.Expression;
        g_LastFailure.File = context.Location.GetFile();
        g_LastFailure.Line = static_cast<int>(context.Location.GetLine());
        g_LastFailure.Message = context.Message;
    }

    struct ScopedDebugHandler
    {
        ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
            Ant::Core::Debug::SetEnsureHandler(&CountingEnsureHandler);
            g_LastFailure = {};
        }

        ~ScopedDebugHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
            Ant::Core::Debug::SetEnsureHandler(nullptr);
        }
    };
}

TEST_CASE("ANT_CHECK reports expression, file, line, and message", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    CHECK_THROWS_AS(([] { ANT_CHECKF(1 == 2, "bad value {}", 7); }()), Ant::Core::AssertionException);
    CHECK(g_LastFailure.Expression == std::string("1 == 2"));
    CHECK(g_LastFailure.File.find("AssertTests.cpp") != std::string::npos);
    CHECK(g_LastFailure.Line > 0);
    CHECK(g_LastFailure.Message == "bad value 7");
}

TEST_CASE("ANT_VERIFY evaluates the expression before checking it", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    int value = 0;
    const bool result = ANT_VERIFY(++value == 1);

    CHECK(result);
    CHECK(value == 1);
}

TEST_CASE("ANT_ENSURE returns false and records a recoverable failure", "[Core][Assert]")
{
    ScopedDebugHandler handler;

    const bool result = ANT_ENSUREF(false, "recoverable {}", 42);

    CHECK_FALSE(result);
    CHECK(g_LastFailure.Expression == std::string("false"));
    CHECK(g_LastFailure.Message == "recoverable 42");
}
