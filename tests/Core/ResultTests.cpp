#include "Misc/Result.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <string>

namespace
{
    struct InPlaceOnlyValue final
    {
        explicit InPlaceOnlyValue(int value) noexcept
            : m_Value(value)
        {
        }

        InPlaceOnlyValue(const InPlaceOnlyValue&) = delete;
        InPlaceOnlyValue& operator=(const InPlaceOnlyValue&) = delete;
        InPlaceOnlyValue(InPlaceOnlyValue&&) = delete;
        InPlaceOnlyValue& operator=(InPlaceOnlyValue&&) = delete;

        int m_Value = 0;
    };

    struct InPlaceOnlyError final
    {
        explicit InPlaceOnlyError(int value) noexcept
            : m_Value(value)
        {
        }

        InPlaceOnlyError(const InPlaceOnlyError&) = delete;
        InPlaceOnlyError& operator=(const InPlaceOnlyError&) = delete;
        InPlaceOnlyError(InPlaceOnlyError&&) = delete;
        InPlaceOnlyError& operator=(InPlaceOnlyError&&) = delete;

        int m_Value = 0;
    };
}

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

TEST_CASE("Result can construct a success value directly in place", "[Core][Result]")
{
    Ant::Result<InPlaceOnlyValue, std::string> result =
        Ant::Result<InPlaceOnlyValue, std::string>::SuccessInPlace(17);

    REQUIRE(result.HasValue());
    CHECK(result.GetValue().m_Value == 17);
}

TEST_CASE("Result can construct an error directly in place", "[Core][Result]")
{
    Ant::Result<int, InPlaceOnlyError> result =
        Ant::Result<int, InPlaceOnlyError>::FailureInPlace(23);

    REQUIRE_FALSE(result.HasValue());
    CHECK(result.GetError().m_Value == 23);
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
