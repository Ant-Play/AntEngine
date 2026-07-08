#include "Misc/Result.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <string>

TEST_CASE("Result carries a value or an error", "[Core][Result]")
{
    Ant::Result<int, std::string> ok = Ant::Success<int, std::string>(42);
    REQUIRE(ok.HasValue());
    CHECK(ok);
    CHECK(ok.GetValue() == 42);

    Ant::Result<int, std::string> error = Ant::Failure<int, std::string>("broken");
    REQUIRE(!error.HasValue());
    CHECK(!error);
    CHECK(error.GetError() == "broken");
}

TEST_CASE("Result supports move-only values", "[Core][Result]")
{
    Ant::Result<std::unique_ptr<int>, std::string> result =
        Ant::Success<std::unique_ptr<int>, std::string>(std::make_unique<int>(7));

    REQUIRE(result.HasValue());
    CHECK(*result.GetValue() == 7);
}

TEST_CASE("Status carries success or an error message", "[Core][Result]")
{
    Ant::Status ok = Ant::Status::Success();
    CHECK(ok.HasValue());
    CHECK(ok);

    Ant::Status error = Ant::Status::Failure("missing file");
    CHECK(!error.HasValue());
    CHECK(!error);
    CHECK(error.GetError() == "missing file");
}
