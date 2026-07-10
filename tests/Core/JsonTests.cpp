#include "Serialization/Json.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <string>

namespace
{
    void CheckFailure(
        std::string_view text,
        std::string_view expectedMessage,
        std::size_t expectedLine = 1,
        std::size_t expectedColumn = 1,
        std::string_view expectedPath = "$",
        std::string_view sourceName = "Broken.json",
        std::size_t maximumDepth = 64)
    {
        const Ant::Json::ParseResult result =
            Ant::Json::Parse(text, std::string(sourceName), maximumDepth);

        REQUIRE(!result.HasValue());
        CHECK(result.GetError().m_SourceName == sourceName);
        CHECK(result.GetError().m_Path == expectedPath);
        CHECK(result.GetError().m_Message.find(expectedMessage) != std::string::npos);
        CHECK(result.GetError().m_Line == expectedLine);
        CHECK(result.GetError().m_Column == expectedColumn);
    }
}

TEST_CASE("Json parses the complete value model", "[Core][Json]")
{
    const Ant::Json::ParseResult result = Ant::Json::Parse(
        R"({"Name":"A\"B","Roots":[{"Path":"Content"}],"Enabled":true,"Missing":null,"Count":-42,"Scale":1.25e2})",
        "Sample.antproject");

    REQUIRE(result.HasValue());
    const Ant::Json::Value::Object& object = result.GetValue().GetObject();
    CHECK(object.at("Name").GetString() == "A\"B");
    CHECK(object.at("Roots").GetArray().at(0).GetObject().at("Path").GetString() == "Content");
    CHECK(object.at("Enabled").GetBool());
    CHECK(object.at("Missing").IsNull());
    CHECK(object.at("Count").GetInteger() == -42);
    CHECK(object.at("Scale").GetNumber() == Catch::Approx(125.0));
}

TEST_CASE("Json decodes escapes and Unicode surrogate pairs to UTF-8", "[Core][Json]")
{
    const Ant::Json::ParseResult result = Ant::Json::Parse(
        R"("quote:\" slash:\\ controls:\b\f\n\r\t latin:\u00E9 emoji:\uD83D\uDE03")");

    REQUIRE(result.HasValue());
    CHECK(result.GetValue().GetString() ==
          "quote:\" slash:\\ controls:\b\f\n\r\t latin:\xC3\xA9 emoji:\xF0\x9F\x98\x83");
}

TEST_CASE("Json rejects lone and malformed Unicode surrogates", "[Core][Json]")
{
    CheckFailure(R"("\uD800")", "surrogate", 1, 2);
    CheckFailure(R"("\uDC00")", "surrogate", 1, 2);
    CheckFailure(R"("\uD83D\u0041")", "surrogate", 1, 8);
}

TEST_CASE("Json accepts signed 64-bit boundaries and rejects integer overflow", "[Core][Json]")
{
    const Ant::Json::ParseResult minimum = Ant::Json::Parse("-9223372036854775808");
    const Ant::Json::ParseResult maximum = Ant::Json::Parse("9223372036854775807");

    REQUIRE(minimum.HasValue());
    REQUIRE(maximum.HasValue());
    CHECK(minimum.GetValue().GetInteger() == INT64_MIN);
    CHECK(maximum.GetValue().GetInteger() == INT64_MAX);

    CheckFailure("9223372036854775808", "range");
    CheckFailure("-9223372036854775809", "range");
}

TEST_CASE("Json rejects non-finite results and non-RFC number grammar", "[Core][Json]")
{
    CheckFailure("1e309", "finite");

    for (const std::string_view invalid : {"+1", "01", "1.", "1e", "--1"})
    {
        INFO("input: " << invalid);
        CHECK_FALSE(Ant::Json::Parse(invalid).HasValue());
    }
}

TEST_CASE("Json rejects duplicate object keys", "[Core][Json]")
{
    CheckFailure(
        R"({"Name":1,"Name":2})",
        "duplicate",
        1,
        11,
        "$.Name",
        "Duplicate.json");
}

TEST_CASE("Json rejects duplicate decoded object keys", "[Core][Json]")
{
    CheckFailure(
        R"({"A":1,"\u0041":2})",
        "duplicate",
        1,
        8,
        "$.A",
        "DecodedDuplicate.json");
}

TEST_CASE("Json rejects trailing tokens", "[Core][Json]")
{
    CheckFailure("true false", "trailing", 1, 6);
}

TEST_CASE("Json enforces the configured container depth", "[Core][Json]")
{
    const Ant::Json::ParseResult allowed = Ant::Json::Parse(R"({"A":[]})", {}, 2);
    REQUIRE(allowed.HasValue());

    CheckFailure(R"({"A":[{}]})", "depth", 1, 7, "$.A[0]", "Depth.json", 2);
}

TEST_CASE("Json reports nested failure source path line and column", "[Core][Json]")
{
    CheckFailure(
        "{\n  \"Items\": [\n    true,\n    nope\n  ]\n}",
        "value",
        4,
        5,
        "$.Items[1]",
        "Scene.json");
}

TEST_CASE("Json escapes object keys in diagnostic paths", "[Core][Json]")
{
    CheckFailure(
        R"({"line\u000Abreak": nope})",
        "value",
        1,
        21,
        R"($["line\nbreak"])",
        "ControlKey.json");

    CheckFailure(
        R"({"\u0000\b\f\n\r\t\"\\\u001F": nope})",
        "value",
        1,
        32,
        R"($["\u0000\b\f\n\r\t\"\\\u001F"])",
        "AllControlKeys.json");
}

TEST_CASE("Json counts CR and CRLF as source line endings", "[Core][Json]")
{
    CheckFailure("{\r\"A\": nope}", "value", 2, 6, "$.A", "CR.json");
    CheckFailure("{\r\n\"A\": nope}", "value", 2, 6, "$.A", "CRLF.json");
}

TEST_CASE("Json rejects unescaped controls and malformed UTF-8", "[Core][Json]")
{
    CheckFailure(std::string("\"line\nfeed\""), "control", 1, 6);
    CheckFailure(std::string("\"\xC3\x28\"", 4), "UTF-8", 1, 2);
}

TEST_CASE("Json writer sorts keys escapes strings and round trips UTF-8", "[Core][Json]")
{
    const Ant::Json::ParseResult parsed = Ant::Json::Parse(
        R"({"z":"line\nquote\"slash\\","a":"\u00E9\uD83D\uDE03"})");
    REQUIRE(parsed.HasValue());

    const std::string compact = Ant::Json::Write(parsed.GetValue(), false);
    CHECK(compact ==
          "{\"a\":\"\xC3\xA9\xF0\x9F\x98\x83\",\"z\":\"line\\nquote\\\"slash\\\\\"}");

    const Ant::Json::ParseResult reparsed = Ant::Json::Parse(compact);
    REQUIRE(reparsed.HasValue());
    CHECK(Ant::Json::Write(reparsed.GetValue(), false) == compact);
}

TEST_CASE("Json writer produces deterministic pretty output", "[Core][Json]")
{
    const Ant::Json::ParseResult parsed = Ant::Json::Parse(R"({"z":1,"a":[true,null]})");
    REQUIRE(parsed.HasValue());

    CHECK(Ant::Json::Write(parsed.GetValue()) ==
          "{\n"
          "  \"a\": [\n"
          "    true,\n"
          "    null\n"
          "  ],\n"
          "  \"z\": 1\n"
          "}");
}

TEST_CASE("Json writer preserves finite double values as numbers", "[Core][Json]")
{
    const Ant::Json::ParseResult parsed = Ant::Json::Parse(R"({"Whole":1,"Real":1.0})");
    REQUIRE(parsed.HasValue());

    const std::string written = Ant::Json::Write(parsed.GetValue(), false);
    REQUIRE(written == R"({"Real":1.0,"Whole":1})");

    const Ant::Json::ParseResult reparsed = Ant::Json::Parse(written);
    REQUIRE(reparsed.HasValue());
    CHECK(reparsed.GetValue().GetObject().at("Real").GetNumber() == Catch::Approx(1.0));
    CHECK(reparsed.GetValue().GetObject().at("Whole").GetInteger() == 1);
}
