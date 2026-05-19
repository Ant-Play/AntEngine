#include <Ant/Math/Random.h>

#include <catch_amalgamated.hpp>

TEST_CASE("RandomStream exposes UE-style seed lifecycle helpers", "[Math][Random]")
{
    Ant::Math::RandomStream stream(123);
    CHECK(stream.GetInitialSeed() == 123ull);

    const std::uint64_t initialCurrentSeed = stream.GetCurrentSeed();
    const std::uint32_t firstValue = stream.GetUnsignedInt();
    CHECK(stream.GetCurrentSeed() != initialCurrentSeed);

    stream.Reset();
    CHECK(stream.GetInitialSeed() == 123ull);
    CHECK(stream.GetUnsignedInt() == firstValue);

    stream.Initialize(77);
    CHECK(stream.GetInitialSeed() == 77ull);
    const std::uint64_t currentSeedAfterInitialize = stream.GetCurrentSeed();
    stream.GenerateNewSeed();
    CHECK(stream.GetInitialSeed() != 77ull);
    CHECK(stream.GetCurrentSeed() != currentSeedAfterInitialize);
}

TEST_CASE("RandomStream supports 64-bit helper ranges", "[Math][Random]")
{
    Ant::Math::RandomStream stream(2026);
    CHECK(stream.RandHelper64(0ull) == 0ull);
    CHECK(stream.RandHelper64(1ull) == 0ull);

    for (int i = 0; i < 32; ++i)
    {
        const std::uint64_t value = stream.RandHelper64(1000000000000ull);
        CHECK(value < 1000000000000ull);
    }
}

TEST_CASE("Namespace random wrappers mirror RandomStream surface", "[Math][Random]")
{
    const int helper = Ant::Math::RandHelper(8);
    CHECK(helper >= 0);
    CHECK(helper < 8);

    const int rangedInt = Ant::Math::RandRange(-3, 3);
    CHECK(rangedInt >= -3);
    CHECK(rangedInt <= 3);

    const float fraction = Ant::Math::FRand();
    CHECK(fraction >= 0.0f);
    CHECK(fraction < 1.0f);

    const double rangedReal = Ant::Math::FRandRange(-1.0, 2.0);
    CHECK(rangedReal >= -1.0);
    CHECK(rangedReal < 2.0);

    const bool coin = Ant::Math::RandBool();
    CHECK((coin == true || coin == false));

    const Ant::Math::Vector3 unit = Ant::Math::VRand();
    CHECK(unit.Length() == Catch::Approx(1.0).epsilon(0.000001));

    const Ant::Math::Vector3 cone = Ant::Math::VRandCone(Ant::Math::Vector3(0.0, 0.0, 1.0), Ant::Math::ToRadians(15.0f));
    CHECK(cone.Length() == Catch::Approx(1.0).epsilon(0.000001));

    const Ant::Math::Vector2 circle = Ant::Math::RandPointInCircle(3.0);
    CHECK(circle.Length() <= 3.0);

    const Ant::Math::Box box(Ant::Math::Vector3(-1.0, -2.0, -3.0), Ant::Math::Vector3(1.0, 2.0, 3.0));
    const Ant::Math::Vector3 point = Ant::Math::RandPointInBox(box);
    CHECK(point.X() >= -1.0);
    CHECK(point.X() < 1.0);
    CHECK(point.Y() >= -2.0);
    CHECK(point.Y() < 2.0);
    CHECK(point.Z() >= -3.0);
    CHECK(point.Z() < 3.0);
}
