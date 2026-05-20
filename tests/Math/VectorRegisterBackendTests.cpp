#include <Ant/Math/SimdDetection.h>
#include <Ant/Math/VectorRegister.h>

#include <catch_amalgamated.hpp>

#include <cstring>

TEST_CASE("SimdDetection exposes compile time backend features", "[Math][VectorRegister]")
{
    CHECK(Ant::Math::SimdDetection::HasSse2 == (ANT_MATH_SIMD_HAS_SSE2 != 0));
    CHECK(Ant::Math::SimdDetection::HasNeon == (ANT_MATH_SIMD_HAS_NEON != 0));
}

TEST_CASE("VectorRegister backend reports the selected implementation", "[Math][VectorRegister]")
{
    const Ant::Math::VectorRegisterBackend backend = Ant::Math::GetVectorRegisterBackend();
    const char* backendName = Ant::Math::GetVectorRegisterBackendName();

    REQUIRE(backendName != nullptr);

    if constexpr (Ant::Math::SimdDetection::HasSse2)
    {
        CHECK(backend == Ant::Math::VectorRegisterBackend::Sse2);
        CHECK(std::strcmp(backendName, "SSE2") == 0);
    }
    else if constexpr (Ant::Math::SimdDetection::HasNeon)
    {
        CHECK(backend == Ant::Math::VectorRegisterBackend::NeonScalar);
        CHECK(std::strcmp(backendName, "NEON-Scalar") == 0);
    }
    else
    {
        CHECK(backend == Ant::Math::VectorRegisterBackend::Scalar);
        CHECK(std::strcmp(backendName, "Scalar") == 0);
    }
}
