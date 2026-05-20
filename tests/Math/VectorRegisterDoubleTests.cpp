#include <Ant/Math/VectorRegister.h>

#include <catch_amalgamated.hpp>

#include <array>
#include <bit>
#include <cstdint>
#include <type_traits>

namespace
{
    template <typename RegisterT>
    std::array<double, 4> ToDoubleArray(const RegisterT& value)
    {
        std::array<double, 4> lanes{};
        value.Store(lanes.data());
        return lanes;
    }

    void CheckDoubleLanes(const std::array<double, 4>& lanes, double x, double y, double z, double w)
    {
        CHECK(lanes[0] == Catch::Approx(x));
        CHECK(lanes[1] == Catch::Approx(y));
        CHECK(lanes[2] == Catch::Approx(z));
        CHECK(lanes[3] == Catch::Approx(w));
    }
}

TEST_CASE("VectorMask4d exposes stable all-bits lanes", "[Math][VectorRegister]")
{
    constexpr Ant::Math::VectorMask4d mask = Ant::Math::VectorMask4d::Make(true, false, true, false);

    STATIC_CHECK(Ant::Math::VectorMask4d::AllTrue().Bits(1) == 0xffffffffffffffffull);
    STATIC_CHECK(Ant::Math::VectorMask4d::AllFalse().Bits(1) == 0ull);
    CHECK(mask.Lane(0));
    CHECK_FALSE(mask.Lane(1));
    CHECK(mask.Bits(0) == 0xffffffffffffffffull);
    CHECK(mask.Bits(1) == 0ull);
    CHECK(mask.Bits(4) == 0xffffffffffffffffull);
}

TEST_CASE("ScalarVectorRegister4d supports UE-shaped load replicate swizzle and shuffle helpers", "[Math][VectorRegister]")
{
    alignas(16) const double source[4] = { 1.0, 2.0, 3.0, 4.0 };
    const double one = 9.0;
    const Ant::Math::ScalarVectorRegister4d a = Ant::Math::ScalarVectorRegister4d::Make(10.0, 20.0, 30.0, 40.0);
    const Ant::Math::ScalarVectorRegister4d b = Ant::Math::ScalarVectorRegister4d::Make(50.0, 60.0, 70.0, 80.0);

    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::LoadAligned(source)), 1.0, 2.0, 3.0, 4.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Load1(&one)), 9.0, 9.0, 9.0, 9.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Load2(source)), 1.0, 2.0, 0.0, 0.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Load3(source)), 1.0, 2.0, 3.0, 0.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Load3W1(source)), 1.0, 2.0, 3.0, 1.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Replicate(7.0)), 7.0, 7.0, 7.0, 7.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Swizzle<2, 1, 0, 3>(a)), 30.0, 20.0, 10.0, 40.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Shuffle<0, 3, 1, 2>(a, b)), 10.0, 40.0, 60.0, 70.0);
}

TEST_CASE("ScalarVectorRegister4d supports compare select and vector helpers", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4d a = Ant::Math::ScalarVectorRegister4d::Make(1.0, 4.0, 2.0, 8.0);
    const Ant::Math::ScalarVectorRegister4d b = Ant::Math::ScalarVectorRegister4d::Make(2.0, 3.0, 2.0, 1.0);
    const Ant::Math::ScalarVectorRegister4d trueValue = Ant::Math::ScalarVectorRegister4d::Make(10.0, 10.0, 10.0, 10.0);
    const Ant::Math::ScalarVectorRegister4d falseValue = Ant::Math::ScalarVectorRegister4d::Make(-1.0, -1.0, -1.0, -1.0);

    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareGreater(a, b), trueValue, falseValue)), -1.0, 10.0, -1.0, 10.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareGreaterEqual(a, b), trueValue, falseValue)), -1.0, 10.0, 10.0, 10.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareLess(a, b), trueValue, falseValue)), 10.0, -1.0, -1.0, -1.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareLessEqual(a, b), trueValue, falseValue)), 10.0, -1.0, 10.0, -1.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareEqual(a, b), trueValue, falseValue)), -1.0, -1.0, 10.0, -1.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Select(Ant::Math::ScalarVectorRegister4d::CompareNotEqual(a, b), trueValue, falseValue)), 10.0, 10.0, -1.0, 10.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Cross3(
                         Ant::Math::ScalarVectorRegister4d::Make(1.0, 0.0, 0.0, 9.0),
                         Ant::Math::ScalarVectorRegister4d::Make(0.0, 1.0, 0.0, 9.0))),
        0.0,
        0.0,
        1.0,
        0.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Normalize3(Ant::Math::ScalarVectorRegister4d::Make(0.0, 0.0, 0.0, 9.0))), 0.0, 0.0, 0.0, 0.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Normalize3(Ant::Math::ScalarVectorRegister4d::Make(0.0, 3.0, 4.0, 9.0))), 0.0, 0.6, 0.8, 0.0);
}

TEST_CASE("ScalarVectorRegister4d compare results use bitwise masks", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4d a = Ant::Math::ScalarVectorRegister4d::Make(1.0, 4.0, 2.0, 8.0);
    const Ant::Math::ScalarVectorRegister4d b = Ant::Math::ScalarVectorRegister4d::Make(2.0, 3.0, 2.0, 1.0);
    const std::array<double, 4> mask = ToDoubleArray(Ant::Math::ScalarVectorRegister4d::CompareGreater(a, b));

    CHECK(std::bit_cast<std::uint64_t>(mask[0]) == 0ull);
    CHECK(std::bit_cast<std::uint64_t>(mask[1]) == 0xffffffffffffffffull);
    CHECK(std::bit_cast<std::uint64_t>(mask[2]) == 0ull);
    CHECK(std::bit_cast<std::uint64_t>(mask[3]) == 0xffffffffffffffffull);
}

TEST_CASE("ScalarVectorRegister4d loads stores and performs lane arithmetic", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4d a = Ant::Math::ScalarVectorRegister4d::Make(1.0, 4.0, 9.0, 16.0);
    const Ant::Math::ScalarVectorRegister4d b = Ant::Math::ScalarVectorRegister4d::Make(2.0, 2.0, 3.0, 4.0);

    CHECK(a.Lane(0) == Catch::Approx(1.0));
    CHECK(a.Lane(3) == Catch::Approx(16.0));
    CheckDoubleLanes(ToDoubleArray(a + b), 3.0, 6.0, 12.0, 20.0);
    CheckDoubleLanes(ToDoubleArray(a - b), -1.0, 2.0, 6.0, 12.0);
    CheckDoubleLanes(ToDoubleArray(a * b), 2.0, 8.0, 27.0, 64.0);
    CheckDoubleLanes(ToDoubleArray(a / b), 0.5, 2.0, 3.0, 4.0);
    CheckDoubleLanes(ToDoubleArray(a.Sqrt()), 1.0, 2.0, 3.0, 4.0);
    CheckDoubleLanes(ToDoubleArray(b.Reciprocal()), 0.5, 0.5, 0.3333333333333333, 0.25);
    CheckDoubleLanes(ToDoubleArray(b.ReciprocalSqrt()), 0.70710678118, 0.70710678118, 0.57735026919, 0.5);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::MultiplyAdd(a, b, b)), 4.0, 10.0, 30.0, 68.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Min(a, b)), 1.0, 2.0, 3.0, 4.0);
    CheckDoubleLanes(ToDoubleArray(Ant::Math::ScalarVectorRegister4d::Max(a, b)), 2.0, 4.0, 9.0, 16.0);
}

TEST_CASE("VectorRegister4d is the scalar reference double register", "[Math][VectorRegister]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::VectorRegister4d, Ant::Math::ScalarVectorRegister4d>);

    const double source[4] = { 1.0, 2.0, 3.0, 4.0 };
    const Ant::Math::VectorRegister4d loaded = Ant::Math::VectorRegister4d::Load(source);
    const Ant::Math::VectorRegister4d doubled = loaded + loaded;

    CheckDoubleLanes(ToDoubleArray(loaded), 1.0, 2.0, 3.0, 4.0);
    CheckDoubleLanes(ToDoubleArray(doubled), 2.0, 4.0, 6.0, 8.0);
    CHECK(Ant::Math::VectorRegister4d::Dot3(loaded, doubled) == Catch::Approx(28.0));
    CHECK(Ant::Math::VectorRegister4d::Dot4(loaded, doubled) == Catch::Approx(60.0));
}
