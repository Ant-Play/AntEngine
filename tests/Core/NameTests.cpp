#include "Misc/Name.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <string>
#include <string_view>
#include <thread>

TEST_CASE("Name interns stable ids", "[Core][Name]")
{
    const Ant::Name first("LogCore");
    const Ant::Name second("LogCore");
    const Ant::Name third("LogRenderer");

    CHECK(first == second);
    CHECK(first.GetId() == second.GetId());
    CHECK(first != third);
    CHECK(first.ToString() == "LogCore");
}

TEST_CASE("Name default is none", "[Core][Name]")
{
    const Ant::Name none;

    CHECK(none.IsNone());
    CHECK(none.GetId() == 0);
    CHECK(none.ToString().empty());
}

TEST_CASE("Name string views remain valid after more names are interned", "[Core][Name]")
{
    const Ant::Name stable("Stable");
    const std::string_view firstView = stable.ToString();
    const char* firstData = firstView.data();

    for (int index = 0; index < 2048; ++index)
    {
        const Ant::Name generated("GeneratedName" + std::to_string(index));
        CHECK(!generated.IsNone());
    }

    const std::string_view secondView = stable.ToString();
    CHECK(firstView == "Stable");
    CHECK(secondView == "Stable");
    CHECK(secondView.data() == firstData);
}

TEST_CASE("Name lookup is thread-safe", "[Core][Name]")
{
    std::array<Ant::Name, 8> names;
    std::array<std::thread, 8> threads;

    for (std::size_t index = 0; index < threads.size(); ++index)
    {
        threads[index] = std::thread([&names, index] { names[index] = Ant::Name("ThreadedName"); });
    }

    for (std::thread& thread : threads)
    {
        thread.join();
    }

    for (const Ant::Name& name : names)
    {
        CHECK(name == names.front());
        CHECK(name.ToString() == "ThreadedName");
    }
}
