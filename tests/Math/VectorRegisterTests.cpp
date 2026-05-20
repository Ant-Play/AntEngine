#include <Ant/Math/VectorRegister.h>

#include <catch_amalgamated.hpp>

#include <array>
#include <bit>
#include <cstdint>

namespace
{
    template <typename RegisterT>
    std::array<float, 4> ToArray(const RegisterT& value)
    {
        std::array<float, 4> lanes{};
        value.Store(lanes.data());
        return lanes;
    }

    void CheckLanes(const std::array<float, 4>& lanes, float x, float y, float z, float w)
    {
        CHECK(lanes[0] == Catch::Approx(x));
        CHECK(lanes[1] == Catch::Approx(y));
        CHECK(lanes[2] == Catch::Approx(z));
        CHECK(lanes[3] == Catch::Approx(w));
    }

    void CheckFloatBits(const std::array<float, 4>& lanes, std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t w)
    {
        CHECK(std::bit_cast<std::uint32_t>(lanes[0]) == x);
        CHECK(std::bit_cast<std::uint32_t>(lanes[1]) == y);
        CHECK(std::bit_cast<std::uint32_t>(lanes[2]) == z);
        CHECK(std::bit_cast<std::uint32_t>(lanes[3]) == w);
    }

    template <typename RegisterT>
    std::array<std::int32_t, 4> ToIntArray(const RegisterT& value)
    {
        std::array<std::int32_t, 4> lanes{};
        value.Store(lanes.data());
        return lanes;
    }

    void CheckIntLanes(const std::array<std::int32_t, 4>& lanes, std::int32_t x, std::int32_t y, std::int32_t z, std::int32_t w)
    {
        CHECK(lanes[0] == x);
        CHECK(lanes[1] == y);
        CHECK(lanes[2] == z);
        CHECK(lanes[3] == w);
    }
}

TEST_CASE("VectorMask4f exposes stable all-bits lanes", "[Math][VectorRegister]")
{
    constexpr Ant::Math::VectorMask4f mask = Ant::Math::VectorMask4f::Make(false, true, false, true);

    STATIC_CHECK(Ant::Math::VectorMask4f::AllTrue().Bits(2) == 0xffffffffu);
    STATIC_CHECK(Ant::Math::VectorMask4f::AllFalse().Bits(2) == 0u);
    CHECK_FALSE(mask.Lane(0));
    CHECK(mask.Lane(1));
    CHECK(mask.Bits(0) == 0u);
    CHECK(mask.Bits(1) == 0xffffffffu);
    CHECK(mask.Bits(4) == 0u);
}

TEST_CASE("ScalarVectorRegister4i supports lane arithmetic bitwise compare and select", "[Math][VectorRegister]")
{
    const std::int32_t source[4] = { 1, 4, -8, 16 };
    const Ant::Math::ScalarVectorRegister4i loaded = Ant::Math::ScalarVectorRegister4i::Load(source);
    const Ant::Math::ScalarVectorRegister4i other = Ant::Math::ScalarVectorRegister4i::Make(2, 3, -4, 8);
    const Ant::Math::ScalarVectorRegister4i bitA = Ant::Math::ScalarVectorRegister4i::Make(0x0f0f, 0x00ff, 0xffff, 0xaaaa);
    const Ant::Math::ScalarVectorRegister4i bitB = Ant::Math::ScalarVectorRegister4i::Make(0x3333, 0x0f0f, 0x00ff, 0x5555);

    CHECK(loaded.Lane(0) == 1);
    CHECK(loaded.Lane(4) == 1);
    CheckIntLanes(ToIntArray(loaded + other), 3, 7, -12, 24);
    CheckIntLanes(ToIntArray(loaded - other), -1, 1, -4, 8);
    CheckIntLanes(ToIntArray(loaded * other), 2, 12, 32, 128);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Min(loaded, other)), 1, 3, -8, 8);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Max(loaded, other)), 2, 4, -4, 16);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::And(bitA, bitB)), 0x0303, 0x000f, 0x00ff, 0x0000);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Or(bitA, bitB)), 0x3f3f, 0x0fff, 0xffff, 0xffff);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Xor(bitA, bitB)), 0x3c3c, 0x0ff0, 0xff00, 0xffff);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::AndNot(bitA, bitB)), 0x3030, 0x0f00, 0x0000, 0x5555);

    const Ant::Math::ScalarVectorRegister4i greaterMask = Ant::Math::ScalarVectorRegister4i::CompareGreater(loaded, other);
    CheckIntLanes(ToIntArray(greaterMask), 0, -1, 0, -1);
    CheckIntLanes(
        ToIntArray(Ant::Math::ScalarVectorRegister4i::Select(greaterMask, loaded, other)),
        2,
        4,
        -4,
        16);
    CheckIntLanes(ToIntArray(Ant::Math::VectorRegister4i::Make(7, 8, 9, 10)), 7, 8, 9, 10);
}

TEST_CASE("ScalarVectorRegister4f supports UE-shaped load replicate swizzle and shuffle helpers", "[Math][VectorRegister]")
{
    alignas(16) const float source[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    const float one = 9.0f;
    const Ant::Math::ScalarVectorRegister4f a = Ant::Math::ScalarVectorRegister4f::Make(10.0f, 20.0f, 30.0f, 40.0f);
    const Ant::Math::ScalarVectorRegister4f b = Ant::Math::ScalarVectorRegister4f::Make(50.0f, 60.0f, 70.0f, 80.0f);

    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::LoadAligned(source)), 1.0f, 2.0f, 3.0f, 4.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Load1(&one)), 9.0f, 9.0f, 9.0f, 9.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Load2(source)), 1.0f, 2.0f, 0.0f, 0.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Load3(source)), 1.0f, 2.0f, 3.0f, 0.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Load3W1(source)), 1.0f, 2.0f, 3.0f, 1.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Replicate(7.0f)), 7.0f, 7.0f, 7.0f, 7.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Swizzle<2, 1, 0, 3>(a)), 30.0f, 20.0f, 10.0f, 40.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Shuffle<0, 3, 1, 2>(a, b)), 10.0f, 40.0f, 60.0f, 70.0f);
}

TEST_CASE("ScalarVectorRegister4i supports UE-shaped load replicate swizzle and shuffle helpers", "[Math][VectorRegister]")
{
    alignas(16) const std::int32_t source[4] = { 1, 2, 3, 4 };
    const std::int32_t one = 9;
    const Ant::Math::ScalarVectorRegister4i a = Ant::Math::ScalarVectorRegister4i::Make(10, 20, 30, 40);
    const Ant::Math::ScalarVectorRegister4i b = Ant::Math::ScalarVectorRegister4i::Make(50, 60, 70, 80);

    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::LoadAligned(source)), 1, 2, 3, 4);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Load1(&one)), 9, 9, 9, 9);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Load2(source)), 1, 2, 0, 0);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Load3(source)), 1, 2, 3, 0);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Load3W1(source)), 1, 2, 3, 1);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Replicate(7)), 7, 7, 7, 7);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Swizzle<2, 1, 0, 3>(a)), 30, 20, 10, 40);
    CheckIntLanes(ToIntArray(Ant::Math::ScalarVectorRegister4i::Shuffle<0, 3, 1, 2>(a, b)), 10, 40, 60, 70);
}

TEST_CASE("ScalarVectorRegister4f loads stores and performs lane arithmetic", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f a = Ant::Math::ScalarVectorRegister4f::Make(1.0f, 4.0f, 9.0f, 16.0f);
    const Ant::Math::ScalarVectorRegister4f b = Ant::Math::ScalarVectorRegister4f::Make(2.0f, 2.0f, 3.0f, 4.0f);

    CHECK(a.Lane(0) == Catch::Approx(1.0f));
    CHECK(a.Lane(3) == Catch::Approx(16.0f));
    CheckLanes(ToArray(a + b), 3.0f, 6.0f, 12.0f, 20.0f);
    CheckLanes(ToArray(a - b), -1.0f, 2.0f, 6.0f, 12.0f);
    CheckLanes(ToArray(a * b), 2.0f, 8.0f, 27.0f, 64.0f);
    CheckLanes(ToArray(a / b), 0.5f, 2.0f, 3.0f, 4.0f);
    CheckLanes(ToArray(a.Sqrt()), 1.0f, 2.0f, 3.0f, 4.0f);
    CheckLanes(ToArray(b.Reciprocal()), 0.5f, 0.5f, 0.3333333f, 0.25f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Min(a, b)), 1.0f, 2.0f, 3.0f, 4.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Max(a, b)), 2.0f, 4.0f, 9.0f, 16.0f);
}

TEST_CASE("ScalarVectorRegister4f computes dot products", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f a = Ant::Math::ScalarVectorRegister4f::Make(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::ScalarVectorRegister4f b = Ant::Math::ScalarVectorRegister4f::Make(5.0f, 6.0f, 7.0f, 8.0f);

    CHECK(Ant::Math::ScalarVectorRegister4f::Dot3(a, b) == Catch::Approx(38.0f));
    CHECK(Ant::Math::ScalarVectorRegister4f::Dot4(a, b) == Catch::Approx(70.0f));
}

TEST_CASE("ScalarVectorRegister4f supports compare select and vector helpers", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f a = Ant::Math::ScalarVectorRegister4f::Make(1.0f, 4.0f, 2.0f, 8.0f);
    const Ant::Math::ScalarVectorRegister4f b = Ant::Math::ScalarVectorRegister4f::Make(2.0f, 3.0f, 2.0f, 1.0f);
    const Ant::Math::ScalarVectorRegister4f trueValue = Ant::Math::ScalarVectorRegister4f::Make(10.0f, 10.0f, 10.0f, 10.0f);
    const Ant::Math::ScalarVectorRegister4f falseValue = Ant::Math::ScalarVectorRegister4f::Make(-1.0f, -1.0f, -1.0f, -1.0f);

    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::MultiplyAdd(a, b, trueValue)), 12.0f, 22.0f, 14.0f, 18.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Select(Ant::Math::ScalarVectorRegister4f::CompareGreater(a, b), trueValue, falseValue)), -1.0f, 10.0f, -1.0f, 10.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Select(Ant::Math::ScalarVectorRegister4f::CompareGreaterEqual(a, b), trueValue, falseValue)), -1.0f, 10.0f, 10.0f, 10.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Select(Ant::Math::ScalarVectorRegister4f::CompareLess(a, b), trueValue, falseValue)), 10.0f, -1.0f, -1.0f, -1.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Select(Ant::Math::ScalarVectorRegister4f::CompareEqual(a, b), trueValue, falseValue)), -1.0f, -1.0f, 10.0f, -1.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Cross3(
                   Ant::Math::ScalarVectorRegister4f::Make(1.0f, 0.0f, 0.0f, 9.0f),
                   Ant::Math::ScalarVectorRegister4f::Make(0.0f, 1.0f, 0.0f, 9.0f))),
        0.0f,
        0.0f,
        1.0f,
        0.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Normalize3(Ant::Math::ScalarVectorRegister4f::Make(0.0f, 3.0f, 4.0f, 9.0f))), 0.0f, 0.6f, 0.8f, 0.0f);
    CheckLanes(ToArray(Ant::Math::ScalarVectorRegister4f::Make(4.0f, 9.0f, 16.0f, 25.0f).ReciprocalSqrt()), 0.5f, 0.3333333f, 0.25f, 0.2f);
}

TEST_CASE("ScalarVectorRegister4f compare results use bitwise masks", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f a = Ant::Math::ScalarVectorRegister4f::Make(1.0f, 4.0f, 2.0f, 8.0f);
    const Ant::Math::ScalarVectorRegister4f b = Ant::Math::ScalarVectorRegister4f::Make(2.0f, 3.0f, 2.0f, 1.0f);
    const std::array<float, 4> mask = ToArray(Ant::Math::ScalarVectorRegister4f::CompareGreater(a, b));

    CHECK(std::bit_cast<std::uint32_t>(mask[0]) == 0u);
    CHECK(std::bit_cast<std::uint32_t>(mask[1]) == 0xffffffffu);
    CHECK(std::bit_cast<std::uint32_t>(mask[2]) == 0u);
    CHECK(std::bit_cast<std::uint32_t>(mask[3]) == 0xffffffffu);
}

TEST_CASE("VectorRegister4f matches scalar reference output", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f scalarA = Ant::Math::ScalarVectorRegister4f::Make(3.0f, 8.0f, 15.0f, 24.0f);
    const Ant::Math::ScalarVectorRegister4f scalarB = Ant::Math::ScalarVectorRegister4f::Make(2.0f, 4.0f, 5.0f, 6.0f);
    const Ant::Math::VectorRegister4f publicA = Ant::Math::VectorRegister4f::Make(3.0f, 8.0f, 15.0f, 24.0f);
    const Ant::Math::VectorRegister4f publicB = Ant::Math::VectorRegister4f::Make(2.0f, 4.0f, 5.0f, 6.0f);

    const Ant::Math::VectorRegisterBackend backend = Ant::Math::GetVectorRegisterBackend();
    const bool isKnownBackend = backend == Ant::Math::VectorRegisterBackend::Scalar
        || backend == Ant::Math::VectorRegisterBackend::Sse2;
    CHECK(isKnownBackend);
    CHECK(Ant::Math::GetVectorRegisterBackendName() != nullptr);

    CheckLanes(ToArray(publicA + publicB), ToArray(scalarA + scalarB)[0], ToArray(scalarA + scalarB)[1], ToArray(scalarA + scalarB)[2], ToArray(scalarA + scalarB)[3]);
    CheckLanes(ToArray(publicA * publicB), ToArray(scalarA * scalarB)[0], ToArray(scalarA * scalarB)[1], ToArray(scalarA * scalarB)[2], ToArray(scalarA * scalarB)[3]);
    CheckLanes(ToArray(publicA / publicB), ToArray(scalarA / scalarB)[0], ToArray(scalarA / scalarB)[1], ToArray(scalarA / scalarB)[2], ToArray(scalarA / scalarB)[3]);
    CheckLanes(ToArray(publicA.Sqrt()), ToArray(scalarA.Sqrt())[0], ToArray(scalarA.Sqrt())[1], ToArray(scalarA.Sqrt())[2], ToArray(scalarA.Sqrt())[3]);
    CheckLanes(ToArray(publicB.ReciprocalSqrt()), ToArray(scalarB.ReciprocalSqrt())[0], ToArray(scalarB.ReciprocalSqrt())[1], ToArray(scalarB.ReciprocalSqrt())[2], ToArray(scalarB.ReciprocalSqrt())[3]);
    CheckLanes(
        ToArray(Ant::Math::VectorRegister4f::MultiplyAdd(publicA, publicB, publicB)),
        ToArray(Ant::Math::ScalarVectorRegister4f::MultiplyAdd(scalarA, scalarB, scalarB))[0],
        ToArray(Ant::Math::ScalarVectorRegister4f::MultiplyAdd(scalarA, scalarB, scalarB))[1],
        ToArray(Ant::Math::ScalarVectorRegister4f::MultiplyAdd(scalarA, scalarB, scalarB))[2],
        ToArray(Ant::Math::ScalarVectorRegister4f::MultiplyAdd(scalarA, scalarB, scalarB))[3]);
    CheckLanes(
        ToArray(Ant::Math::VectorRegister4f::Select(Ant::Math::VectorRegister4f::CompareGreater(publicA, publicB), publicA, publicB)),
        3.0f,
        8.0f,
        15.0f,
        24.0f);
    CheckLanes(
        ToArray(Ant::Math::VectorRegister4f::Cross3(
            Ant::Math::VectorRegister4f::Make(1.0f, 0.0f, 0.0f, 0.0f),
            Ant::Math::VectorRegister4f::Make(0.0f, 1.0f, 0.0f, 0.0f))),
        0.0f,
        0.0f,
        1.0f,
        0.0f);
    CheckLanes(ToArray(Ant::Math::VectorRegister4f::Normalize3(Ant::Math::VectorRegister4f::Make(0.0f, 3.0f, 4.0f, 9.0f))), 0.0f, 0.6f, 0.8f, 0.0f);
    CHECK(Ant::Math::VectorRegister4f::Dot3(publicA, publicB) == Catch::Approx(Ant::Math::ScalarVectorRegister4f::Dot3(scalarA, scalarB)));
    CHECK(Ant::Math::VectorRegister4f::Dot4(publicA, publicB) == Catch::Approx(Ant::Math::ScalarVectorRegister4f::Dot4(scalarA, scalarB)));
}

TEST_CASE("VectorRegister4f public compare masks match scalar bit layout", "[Math][VectorRegister]")
{
    const Ant::Math::VectorRegister4f a = Ant::Math::VectorRegister4f::Make(1.0f, 4.0f, 2.0f, 8.0f);
    const Ant::Math::VectorRegister4f b = Ant::Math::VectorRegister4f::Make(2.0f, 3.0f, 2.0f, 1.0f);
    const std::array<float, 4> mask = ToArray(Ant::Math::VectorRegister4f::CompareGreater(a, b));

    CHECK(std::bit_cast<std::uint32_t>(mask[0]) == 0u);
    CHECK(std::bit_cast<std::uint32_t>(mask[1]) == 0xffffffffu);
    CHECK(std::bit_cast<std::uint32_t>(mask[2]) == 0u);
    CHECK(std::bit_cast<std::uint32_t>(mask[3]) == 0xffffffffu);
}

TEST_CASE("VectorRegister4f public API matches scalar load replicate swizzle and shuffle helpers", "[Math][VectorRegister]")
{
    alignas(16) const float source[4] = { 1.0f, 2.0f, 3.0f, 4.0f };
    const float one = 9.0f;
    const Ant::Math::ScalarVectorRegister4f scalarA = Ant::Math::ScalarVectorRegister4f::Make(10.0f, 20.0f, 30.0f, 40.0f);
    const Ant::Math::ScalarVectorRegister4f scalarB = Ant::Math::ScalarVectorRegister4f::Make(50.0f, 60.0f, 70.0f, 80.0f);
    const Ant::Math::VectorRegister4f publicA = Ant::Math::VectorRegister4f::Make(10.0f, 20.0f, 30.0f, 40.0f);
    const Ant::Math::VectorRegister4f publicB = Ant::Math::VectorRegister4f::Make(50.0f, 60.0f, 70.0f, 80.0f);

    CHECK(ToArray(Ant::Math::VectorRegister4f::LoadAligned(source)) == ToArray(Ant::Math::ScalarVectorRegister4f::LoadAligned(source)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Load1(&one)) == ToArray(Ant::Math::ScalarVectorRegister4f::Load1(&one)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Load2(source)) == ToArray(Ant::Math::ScalarVectorRegister4f::Load2(source)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Load3(source)) == ToArray(Ant::Math::ScalarVectorRegister4f::Load3(source)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Load3W1(source)) == ToArray(Ant::Math::ScalarVectorRegister4f::Load3W1(source)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Replicate(7.0f)) == ToArray(Ant::Math::ScalarVectorRegister4f::Replicate(7.0f)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Swizzle<2, 1, 0, 3>(publicA)) == ToArray(Ant::Math::ScalarVectorRegister4f::Swizzle<2, 1, 0, 3>(scalarA)));
    CHECK(ToArray(Ant::Math::VectorRegister4f::Shuffle<0, 3, 1, 2>(publicA, publicB)) == ToArray(Ant::Math::ScalarVectorRegister4f::Shuffle<0, 3, 1, 2>(scalarA, scalarB)));
}

TEST_CASE("VectorRegister4f public API matches scalar less-equal not-equal and bitwise helpers", "[Math][VectorRegister]")
{
    const Ant::Math::ScalarVectorRegister4f scalarA = Ant::Math::ScalarVectorRegister4f::Make(1.0f, 4.0f, 2.0f, 8.0f);
    const Ant::Math::ScalarVectorRegister4f scalarB = Ant::Math::ScalarVectorRegister4f::Make(2.0f, 3.0f, 2.0f, 1.0f);
    const Ant::Math::VectorRegister4f publicA = Ant::Math::VectorRegister4f::Make(1.0f, 4.0f, 2.0f, 8.0f);
    const Ant::Math::VectorRegister4f publicB = Ant::Math::VectorRegister4f::Make(2.0f, 3.0f, 2.0f, 1.0f);
    const Ant::Math::ScalarVectorRegister4f scalarBitA = Ant::Math::ScalarVectorRegister4f::Make(
        std::bit_cast<float>(0x0f0f0f0fu),
        std::bit_cast<float>(0x00ff00ffu),
        std::bit_cast<float>(0xffff0000u),
        std::bit_cast<float>(0xaaaaaaaau));
    const Ant::Math::ScalarVectorRegister4f scalarBitB = Ant::Math::ScalarVectorRegister4f::Make(
        std::bit_cast<float>(0x33333333u),
        std::bit_cast<float>(0x0f0f0f0fu),
        std::bit_cast<float>(0x00ff00ffu),
        std::bit_cast<float>(0x55555555u));
    const Ant::Math::VectorRegister4f publicBitA = Ant::Math::VectorRegister4f::Make(
        std::bit_cast<float>(0x0f0f0f0fu),
        std::bit_cast<float>(0x00ff00ffu),
        std::bit_cast<float>(0xffff0000u),
        std::bit_cast<float>(0xaaaaaaaau));
    const Ant::Math::VectorRegister4f publicBitB = Ant::Math::VectorRegister4f::Make(
        std::bit_cast<float>(0x33333333u),
        std::bit_cast<float>(0x0f0f0f0fu),
        std::bit_cast<float>(0x00ff00ffu),
        std::bit_cast<float>(0x55555555u));

    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::CompareLessEqual(publicA, publicB)), 0xffffffffu, 0u, 0xffffffffu, 0u);
    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::CompareNotEqual(publicA, publicB)), 0xffffffffu, 0xffffffffu, 0u, 0xffffffffu);
    CHECK(ToArray(Ant::Math::VectorRegister4f::Select(Ant::Math::VectorRegister4f::CompareLessEqual(publicA, publicB), publicA, publicB))
        == ToArray(Ant::Math::ScalarVectorRegister4f::Select(Ant::Math::ScalarVectorRegister4f::CompareLessEqual(scalarA, scalarB), scalarA, scalarB)));
    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::And(publicBitA, publicBitB)), 0x03030303u, 0x000f000fu, 0x00ff0000u, 0x00000000u);
    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::Or(publicBitA, publicBitB)), 0x3f3f3f3fu, 0x0fff0fffu, 0xffff00ffu, 0xffffffffu);
    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::Xor(publicBitA, publicBitB)), 0x3c3c3c3cu, 0x0ff00ff0u, 0xff0000ffu, 0xffffffffu);
    CheckFloatBits(ToArray(Ant::Math::VectorRegister4f::AndNot(publicBitA, publicBitB)), 0x30303030u, 0x0f000f00u, 0x000000ffu, 0x55555555u);
}
