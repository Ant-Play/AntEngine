#include "Serialization/Json.h"

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>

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

TEST_CASE("Json accepts signed 64-bit boundaries and rejects negative overflow", "[Core][Json]")
{
    const Ant::Json::ParseResult minimum = Ant::Json::Parse("-9223372036854775808");
    const Ant::Json::ParseResult maximum = Ant::Json::Parse("9223372036854775807");

    REQUIRE(minimum.HasValue());
    REQUIRE(maximum.HasValue());
    CHECK(minimum.GetValue().GetInteger() == INT64_MIN);
    CHECK(maximum.GetValue().GetInteger() == INT64_MAX);

    const Ant::Json::ParseResult firstUnsigned =
        Ant::Json::Parse("9223372036854775808");
    REQUIRE(firstUnsigned.HasValue());
    CHECK(firstUnsigned.GetValue().IsUnsignedInteger());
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

TEST_CASE("Json public builders preserve the complete typed value model", "[Core][Json][SceneV2]")
{
    Ant::Json::Value::Array array;
    array.push_back(Ant::Json::Value::Null());
    array.push_back(Ant::Json::Value::FromBool(true));

    Ant::Json::Value::Object object;
    object.emplace("Array", Ant::Json::Value::FromArray(std::move(array)));
    object.emplace("Signed", Ant::Json::Value::FromInt64(INT64_MIN));
    object.emplace("Unsigned", Ant::Json::Value::FromUInt64(UINT64_MAX));
    object.emplace("Float", Ant::Json::Value::FromFloat(-0.0F));
    object.emplace("Double", Ant::Json::Value::FromDouble(-0.0));
    object.emplace("String", Ant::Json::Value::FromString("value"));

    const Ant::Json::Value root = Ant::Json::Value::FromObject(std::move(object));
    const Ant::Json::Value::Object& values = root.GetObject();
    CHECK(values.at("Unsigned").IsUnsignedInteger());
    CHECK(values.at("Unsigned").GetUnsignedInteger() == UINT64_MAX);
    CHECK(values.at("Float").GetNumberPrecision() ==
          Ant::Json::NumberPrecision::Float32);
    CHECK(values.at("Double").GetNumberPrecision() ==
          Ant::Json::NumberPrecision::Float64);
    CHECK(std::signbit(values.at("Float").GetNumber()));
    CHECK(std::signbit(values.at("Double").GetNumber()));
}

TEST_CASE("Json narrows signed and unsigned integer storage with a range diagnostic", "[Core][Json]")
{
    const auto small = Ant::Json::Value::FromUInt64(1).ReadInt();
    REQUIRE(small.HasValue());
    CHECK(small.GetValue() == 1);
    const auto large = Ant::Json::Value::FromUInt64(UINT64_MAX).ReadInt();
    REQUIRE_FALSE(large.HasValue());
    CHECK(large.GetError().find("range") != std::string::npos);
    const auto text = Ant::Json::Value::FromString("1").ReadInt();
    REQUIRE_FALSE(text.HasValue());
    CHECK(text.GetError() != large.GetError());
}

TEST_CASE("Json parses the full unsigned 64-bit range without a double round trip", "[Core][Json][SceneV2]")
{
    const Ant::Json::ParseResult firstUnsigned =
        Ant::Json::Parse("9223372036854775808");
    const Ant::Json::ParseResult maximumUnsigned =
        Ant::Json::Parse("18446744073709551615");

    REQUIRE(firstUnsigned.HasValue());
    REQUIRE(maximumUnsigned.HasValue());
    CHECK(firstUnsigned.GetValue().IsUnsignedInteger());
    CHECK(firstUnsigned.GetValue().GetUnsignedInteger() ==
          std::uint64_t{9223372036854775808ull});
    CHECK(maximumUnsigned.GetValue().IsUnsignedInteger());
    CHECK(maximumUnsigned.GetValue().GetUnsignedInteger() == UINT64_MAX);
    CHECK(Ant::Json::Write(maximumUnsigned.GetValue(), false) ==
          "18446744073709551615");

    CheckFailure("18446744073709551616", "unsigned 64-bit");
    CheckFailure("-9223372036854775809", "signed 64-bit");
}

TEST_CASE("Json retains exact value and object-key source spans", "[Core][Json][SceneV2]")
{
    const std::string text =
        "{\n"
        "  \"Alpha\": 12,\n"
        "  \"Nested\": {\"Value\": true}\n"
        "}";
    const Ant::Json::ParseResult parsed = Ant::Json::Parse(text, "Spans.json");
    REQUIRE(parsed.HasValue());

    const Ant::Json::Value& root = parsed.GetValue();
    CHECK(root.GetSourceSpan().m_Begin.m_Offset == 0);
    CHECK(root.GetSourceSpan().m_Begin.m_Line == 1);
    CHECK(root.GetSourceSpan().m_Begin.m_Column == 1);
    CHECK(root.GetSourceSpan().m_End.m_Offset == text.size());
    CHECK(root.GetSourceSpan().m_End.m_Line == 4);
    CHECK(root.GetSourceSpan().m_End.m_Column == 2);

    const Ant::Json::SourceSpan* alphaKey = root.FindObjectKeySpan("Alpha");
    REQUIRE(alphaKey != nullptr);
    CHECK(alphaKey->m_Begin.m_Line == 2);
    CHECK(alphaKey->m_Begin.m_Column == 3);
    CHECK(alphaKey->m_End.m_Line == 2);
    CHECK(alphaKey->m_End.m_Column == 10);

    const Ant::Json::Value& alpha = root.GetObject().at("Alpha");
    CHECK(alpha.GetSourceSpan().m_Begin.m_Line == 2);
    CHECK(alpha.GetSourceSpan().m_Begin.m_Column == 12);
    CHECK(alpha.GetSourceSpan().m_End.m_Line == 2);
    CHECK(alpha.GetSourceSpan().m_End.m_Column == 14);
    CHECK(root.FindObjectKeySpan("Missing") == nullptr);
    CHECK(alpha.FindObjectKeySpan("Alpha") == nullptr);
}

TEST_CASE("Json writer preserves float precision and negative zero", "[Core][Json][SceneV2]")
{
    CHECK(Ant::Json::Write(Ant::Json::Value::FromFloat(1.2345678F), false) ==
          "1.23456776");
    CHECK(Ant::Json::Write(
              Ant::Json::Value::FromDouble(1.2345678901234567),
              false) == "1.2345678901234567");
    CHECK(Ant::Json::Write(Ant::Json::Value::FromFloat(-0.0F), false) ==
          "-0.0");
    CHECK(Ant::Json::Write(Ant::Json::Value::FromDouble(-0.0), false) ==
          "-0.0");
}

TEST_CASE("Json fallible writer rejects invalid UTF-8 and excessive depth", "[Core][Json][SceneV2]")
{
    const Ant::Json::WriteResult invalidUtf8 = Ant::Json::TryWrite(
        Ant::Json::Value::FromString(std::string("\xC3\x28", 2)),
        false);
    REQUIRE_FALSE(invalidUtf8.HasValue());
    CHECK(invalidUtf8.GetError().m_Path == "$");
    CHECK(invalidUtf8.GetError().m_Message.find("UTF-8") != std::string::npos);

    Ant::Json::Value nested = Ant::Json::Value::Null();
    for (std::size_t depth = 0; depth < 65; ++depth)
    {
        Ant::Json::Value::Array child;
        child.push_back(std::move(nested));
        nested = Ant::Json::Value::FromArray(std::move(child));
    }

    const Ant::Json::WriteResult tooDeep = Ant::Json::TryWrite(nested, false);
    REQUIRE_FALSE(tooDeep.HasValue());
    CHECK(tooDeep.GetError().m_Message.find("depth") != std::string::npos);
}
