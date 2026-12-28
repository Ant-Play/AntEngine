#include "D3D12MeshTransformState.h"

#include <catch_amalgamated.hpp>

#include <limits>
#include <stdexcept>

TEST_CASE("D3D12 mesh transform state rejects missing uniform data", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 cached validation expires for each new payload and handles unaligned tails", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshUniformData data;
    state.Set(data);
    REQUIRE_NOTHROW(state.GetForDraw());
    REQUIRE_NOTHROW(state.GetForDraw());
    for (const float bad : {std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                             std::numeric_limits<float>::quiet_NaN()})
    {
        for (unsigned i = 0; i < 16; ++i)
        {
            const auto old = data.m_View.m_PreviousViewProjection[i];
            data.m_View.m_PreviousViewProjection[i] = bad;
            state.Set(data);
            CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
            data.m_View.m_PreviousViewProjection[i] = old;
            state.Set(data);
            CHECK_NOTHROW(state.GetForDraw());
        }
        float partial[] = {bad, -1.f, 0.f, std::numeric_limits<float>::max(), 3.f, .1f, bad};
        CHECK(Ant::D3D12::IsFiniteFloatArray(partial + 1, 5));
        CHECK_FALSE(Ant::D3D12::IsFiniteFloatArray(partial + 1, 6));
    }
}

TEST_CASE("D3D12 mesh transform state rejects non-finite uniform data", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_ForwardLight.m_ColorAndIntensity[0] = std::numeric_limits<float>::quiet_NaN();

    state.Set(uniformData);

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state rejects a non-finite normal matrix", "[RHI][D3D12][NormalTransform]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_Primitive.m_NormalToWorld[5] =
        std::numeric_limits<float>::infinity();

    state.Set(uniformData);

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state accepts finite uniform data", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_View.m_ViewProjection[0] = 2.0f;
    uniformData.m_Primitive.m_LocalToWorld[12] = 1.0f;
    uniformData.m_Primitive.m_PrimitiveIndex = 42u;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[3] = 1.0f;

    state.Set(uniformData);

    CHECK(state.GetForDraw().m_View.m_ViewProjection[0] == Catch::Approx(2.0f));
    CHECK(state.GetForDraw().m_Primitive.m_LocalToWorld[12] == Catch::Approx(1.0f));
    CHECK(state.GetForDraw().m_Primitive.m_PrimitiveIndex == 42u);
    CHECK(state.GetForDraw().m_ForwardLight.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
}

TEST_CASE("D3D12 mesh transform state adapts legacy transform constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[0] = 2.0f;
    constants.m_LocalToWorld[5] = 1.0f;
    constants.m_LocalToWorld[10] = 0.5f;
    constants.m_NormalToWorld[0] = 0.5f;
    constants.m_NormalToWorld[5] = 1.0f;
    constants.m_NormalToWorld[10] = 2.0f;
    constants.m_LocalToWorld[12] = 7.0f;
    constants.m_ViewProjection[5] = 3.0f;

    state.Set(constants);

    CHECK(state.GetForDraw().m_Primitive.m_LocalToWorld[12] == Catch::Approx(7.0f));
    CHECK(state.GetForDraw().m_Primitive.m_NormalToWorld[0] == Catch::Approx(0.5f));
    CHECK(state.GetForDraw().m_Primitive.m_NormalToWorld[5] == Catch::Approx(1.0f));
    CHECK(state.GetForDraw().m_Primitive.m_NormalToWorld[10] == Catch::Approx(2.0f));
    CHECK(state.GetForDraw().m_Primitive.m_PreviousLocalToWorld[12] == Catch::Approx(7.0f));
    CHECK(state.GetForDraw().m_View.m_ViewProjection[5] == Catch::Approx(3.0f));
}
