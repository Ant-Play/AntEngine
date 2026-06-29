#include "D3D12MeshTransformState.h"

#include <catch_amalgamated.hpp>

#include <limits>
#include <stdexcept>

TEST_CASE("D3D12 mesh transform state rejects missing constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state rejects non-finite constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[0] = std::numeric_limits<float>::quiet_NaN();

    state.Set(constants);

    CHECK_THROWS_AS(state.GetForDraw(), std::runtime_error);
}

TEST_CASE("D3D12 mesh transform state accepts finite constants", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12MeshTransformState state;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[12] = 1.0f;

    state.Set(constants);

    CHECK(state.GetForDraw().m_LocalToWorld[12] == Catch::Approx(1.0f));
}
