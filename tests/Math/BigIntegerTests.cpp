#include <Ant/Math/BigInt.h>
#include <Ant/Math/Int128.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>

TEST_CASE("UInt128 supports carry borrow and comparison", "[Math][UInt128]")
{
    const Ant::Math::UInt128 maxLow = Ant::Math::UInt128::FromParts(0, std::numeric_limits<uint64_t>::max());
    const Ant::Math::UInt128 carried = maxLow + Ant::Math::UInt128(1);
    const Ant::Math::UInt128 borrowed = carried - Ant::Math::UInt128(1);

    CHECK(carried.High() == 1);
    CHECK(carried.Low() == 0);
    CHECK(borrowed.High() == 0);
    CHECK(borrowed.Low() == std::numeric_limits<uint64_t>::max());
    CHECK(borrowed < carried);
    CHECK(carried > borrowed);
}

TEST_CASE("UInt128 supports bounded shifts and decimal conversion", "[Math][UInt128]")
{
    const Ant::Math::UInt128 one(1);
    const Ant::Math::UInt128 bit64 = one << 64;
    const Ant::Math::UInt128 highBit = one << 127;

    CHECK(bit64.High() == 1);
    CHECK(bit64.Low() == 0);
    CHECK(((bit64 >> 64) == one));
    CHECK(((Ant::Math::UInt128::FromParts(0x1234, 0x5678) << 128).IsZero()));
    CHECK(((Ant::Math::UInt128::FromParts(0x1234, 0x5678) >> 128).IsZero()));
    CHECK(highBit.ToString() == "170141183460469231731687303715884105728");
}

TEST_CASE("Int128 supports signed arithmetic comparison and string conversion", "[Math][Int128]")
{
    const Ant::Math::Int128 negative(-42);
    const Ant::Math::Int128 positive(17);
    const Ant::Math::Int128 large(Ant::Math::UInt128::FromParts(1, 0), false);

    CHECK(negative.IsNegative());
    CHECK(negative.Abs() == Ant::Math::UInt128(42));
    CHECK((negative + positive).ToString() == "-25");
    CHECK((positive - negative).ToString() == "59");
    CHECK((-negative).ToString() == "42");
    CHECK((large + negative).ToString() == "18446744073709551574");
    CHECK(negative < positive);
}

TEST_CASE("BigInt parses and formats signed decimal values", "[Math][BigInt]")
{
    CHECK(Ant::Math::BigInt::FromString("0").ToString() == "0");
    CHECK(Ant::Math::BigInt::FromString("00012345678901234567890").ToString() == "12345678901234567890");
    CHECK(Ant::Math::BigInt::FromString("-00012345678901234567890").ToString() == "-12345678901234567890");
    CHECK_FALSE(Ant::Math::BigInt::FromString("-0").IsNegative());
}

TEST_CASE("BigInt supports addition and subtraction with signs", "[Math][BigInt]")
{
    const Ant::Math::BigInt a = Ant::Math::BigInt::FromString("100000000000000000000");
    const Ant::Math::BigInt b = Ant::Math::BigInt::FromString("-99999999999999999999");

    CHECK((a + b).ToString() == "1");
    CHECK((b + a).ToString() == "1");
    CHECK((b - a).ToString() == "-199999999999999999999");
    CHECK((a - b).ToString() == "199999999999999999999");
}

TEST_CASE("BigInt supports multiplication by a bounded integer", "[Math][BigInt]")
{
    const Ant::Math::BigInt value = Ant::Math::BigInt::FromString("12345678901234567890");

    CHECK(value.MultiplyByInt(12).ToString() == "148148146814814814680");
    CHECK(value.MultiplyByInt(-12).ToString() == "-148148146814814814680");
    CHECK(Ant::Math::BigInt::FromString("-42").MultiplyByInt(-3).ToString() == "126");
    CHECK(value.MultiplyByInt(0).IsZero());
}
