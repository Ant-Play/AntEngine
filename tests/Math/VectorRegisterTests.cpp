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
