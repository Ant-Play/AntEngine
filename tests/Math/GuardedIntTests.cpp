#include <Ant/Math/GuardedInt.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>

TEST_CASE("GuardedInt performs checked arithmetic for valid values", "[Math][GuardedInt]")
{
    const Ant::Math::GuardedInt<std::int32_t> a(40);
    const Ant::Math::GuardedInt<std::int32_t> b(2);

    const auto sum = a + b;
    const auto difference = a - b;
    const auto product = a * b;
    const auto quotient = a / b;

    REQUIRE(sum.IsValid());
    CHECK(sum.Value() == 42);
    REQUIRE(difference.IsValid());
    CHECK(difference.Value() == 38);
    REQUIRE(product.IsValid());
    CHECK(product.Value() == 80);
    REQUIRE(quotient.IsValid());
    CHECK(quotient.Value() == 20);
}

TEST_CASE("GuardedInt invalidates overflowing signed arithmetic", "[Math][GuardedInt]")
{
    using CheckedInt = Ant::Math::GuardedInt<std::int32_t>;

    CHECK_FALSE((CheckedInt(std::numeric_limits<std::int32_t>::max()) + CheckedInt(1)).IsValid());
    CHECK_FALSE((CheckedInt(std::numeric_limits<std::int32_t>::lowest()) - CheckedInt(1)).IsValid());
    CHECK_FALSE((CheckedInt(100000) * CheckedInt(100000)).IsValid());
    CHECK_FALSE((-CheckedInt(std::numeric_limits<std::int32_t>::lowest())).IsValid());
}

TEST_CASE("GuardedInt invalidates unsigned underflow and divide by zero", "[Math][GuardedInt]")
{
    using CheckedUnsigned = Ant::Math::GuardedInt<std::uint32_t>;

    CHECK_FALSE((CheckedUnsigned(0u) - CheckedUnsigned(1u)).IsValid());
    CHECK_FALSE((CheckedUnsigned(9u) / CheckedUnsigned(0u)).IsValid());
    CHECK((CheckedUnsigned(9u) / CheckedUnsigned(3u)).ValueOr(0u) == 3u);
}

TEST_CASE("GuardedInt propagates invalid values", "[Math][GuardedInt]")
{
    using CheckedInt = Ant::Math::GuardedInt<std::int32_t>;

    const CheckedInt invalid = CheckedInt::Invalid();
    CHECK_FALSE((invalid + CheckedInt(1)).IsValid());
    CHECK_FALSE((CheckedInt(1) * invalid).IsValid());
    CHECK(invalid.ValueOr(17) == 17);
}
