#include "EditorManagedTypes.h"

#include <catch_amalgamated.hpp>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>

namespace
{
    using Types = Ant::Editor::EditorManagedTypes;
    using namespace std::chrono_literals;

    Types::Result WithType(std::string id, bool cached = false)
    {
        Types::Result result;
        result.schema.emplace().m_Types.push_back({.m_Id = std::move(id)});
        result.cacheHit = cached;
        result.elapsedMs = 12.25;
        return result;
    }

    void PollUntilReady(Types& types)
    {
        const auto end = std::chrono::steady_clock::now() + 10s;
        while (types.Pending() && std::chrono::steady_clock::now() < end)
        {
            types.Poll();
            std::this_thread::yield();
        }
        REQUIRE_FALSE(types.Pending());
    }
}

TEST_CASE("Only live Play requests can promote a queued inspector build", "[Editor][Managed][Performance]")
{
    std::promise<std::weak_ptr<const std::atomic_bool>> token;
    std::promise<void> finish;
    auto held = finish.get_future();
    Types types([&](const Types::Source& source) {
        token.set_value(source.playRequested);
        if (held.wait_for(10s) != std::future_status::ready) throw std::runtime_error("test timed out");
        return WithType("old");
    });
    auto requested = token.get_future();
    types.Request("One.antproject", "One", false);
    REQUIRE(requested.wait_for(5s) == std::future_status::ready);
    auto flag = requested.get().lock();
    REQUIRE(flag);
    CHECK_FALSE(flag->load());
    types.SetPlayRequested(true);
    CHECK(flag->load());
    types.SetPlayRequested(false);
    CHECK_FALSE(flag->load());
    types.SetPlayRequested(true);
    types.Reset();
    CHECK_FALSE(flag->load());
    CHECK_FALSE(types.Pending());
    finish.set_value();
}

TEST_CASE("Inspector queries share one background type build", "[Editor][Managed][Performance]")
{
    std::promise<void> entered, release;
    auto gate = release.get_future().share();
    auto started = entered.get_future();
    std::atomic_int calls = 0;
    const auto owner = std::this_thread::get_id();
    Types types([&](const Types::Source& source) {
        if (++calls == 1) entered.set_value();
        if (std::this_thread::get_id() == owner || !source.loadPrior ||
            gate.wait_for(10s) != std::future_status::ready)
            throw std::runtime_error("expected a background request");
        return WithType("delivered");
    });
    types.Request("First.antproject", "First", false);
    CHECK(started.wait_for(5s) == std::future_status::ready);
    for (int i=0; i<120; ++i)
    {
        types.Poll();
        types.Request("First.antproject", "First", false);
    }
    CHECK(types.Pending());
    CHECK(types.Schema().m_Types.empty());
    CHECK_FALSE(types.CacheHit().has_value());
    CHECK(calls == 1);
    release.set_value();

    // A command may immediately request the same declaration. It must use the
    // current job and return a complete schema without scheduling a second job.
    types.Require("First.antproject", "First", false);
    REQUIRE_FALSE(types.Pending());
    CHECK(types.Schema().FindType("delivered"));
    REQUIRE(types.CacheHit().has_value());
    CHECK_FALSE(*types.CacheHit());
    CHECK(types.ElapsedMs() == 12.25);
    types.Request("First.antproject", "First", false);
    CHECK_FALSE(types.Pending());
    CHECK(calls == 1);
}

TEST_CASE("Switching projects rejects both active and queued managed types", "[Editor][Managed]")
{
    std::promise<void> release;
    auto gate = release.get_future().share();
    std::atomic_int calls = 0;
    Types types([&](const Types::Source& source) {
        const int n = ++calls;
        if (gate.wait_for(10s) != std::future_status::ready)
            throw std::runtime_error("the editor waited while changing projects");
        if (source.file != "First.antproject" || source.root != "First")
            throw std::runtime_error("obsolete project was built");
        return WithType(n==1 ? "obsolete" : "latest", true);
    });

    types.Request("First.antproject", "First", false);
    types.Reset();
    CHECK_FALSE(types.Pending());
    types.Request("Other.antproject", "Other", false);
    types.Reset();
    types.Request("First.antproject", "First", false);
    CHECK(types.Schema().m_Types.empty());
    CHECK(types.Pending());
    release.set_value();
    PollUntilReady(types);
    CHECK(types.Schema().FindType("latest"));
    CHECK_FALSE(types.Schema().FindType("obsolete"));
    REQUIRE(types.CacheHit().has_value());
    CHECK(*types.CacheHit());
    CHECK(calls == 2);
    types.Reset();
    CHECK_FALSE(types.Pending());
    CHECK_FALSE(types.CacheHit().has_value());
    CHECK(types.Schema().m_Types.empty());
}

TEST_CASE("A failed refresh retains last good types and requires an explicit retry", "[Editor][Managed]")
{
    std::atomic_int calls = 0;
    Types types([&](const Types::Source& source) {
        if (++calls == 1) return WithType("verified");
        if (calls == 2) throw std::runtime_error("bad build");
        if (source.loadPrior) throw std::runtime_error("lost valid schema");
        return WithType("recovered");
    });
    types.Require("Example.antproject", "Example", true);
    REQUIRE(types.Schema().FindType("verified"));
    types.Request("Example.antproject", "Example", true);
    PollUntilReady(types);
    CHECK(types.Diagnostic() == "bad build");
    CHECK(types.Schema().FindType("verified"));
    CHECK_FALSE(types.CacheHit().has_value());
    types.Request("Example.antproject", "Example", false);
    CHECK_FALSE(types.Pending());
    CHECK(calls == 2);
    types.Request("Example.antproject", "Example", true);
    PollUntilReady(types);
    CHECK(types.Diagnostic().empty());
    CHECK(types.Schema().FindType("recovered"));
    CHECK_FALSE(types.Schema().FindType("verified"));
    CHECK(calls == 3);
}
