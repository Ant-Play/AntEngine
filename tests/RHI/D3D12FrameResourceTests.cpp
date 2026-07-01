#include "D3D12FrameResources.h"

#include <catch_amalgamated.hpp>

#include <stdexcept>

TEST_CASE("D3D12 frame resource ring waits before reusing an in-flight frame", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12FrameResourceRingState ring(2);

    const std::size_t first = ring.Acquire(0);
    ring.MarkSubmitted(first, 5);
    const std::size_t second = ring.Acquire(0);
    ring.MarkSubmitted(second, 6);

    CHECK(ring.GetFenceToWaitBeforeAcquire(4) == 5u);
    CHECK_THROWS_AS(ring.Acquire(4), std::runtime_error);
}

TEST_CASE("D3D12 frame resource ring reuses a frame only after its fence completes", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12FrameResourceRingState ring(2);

    const std::size_t first = ring.Acquire(0);
    ring.MarkSubmitted(first, 5);
    const std::size_t second = ring.Acquire(0);
    ring.MarkSubmitted(second, 6);

    CHECK(ring.GetFenceToWaitBeforeAcquire(5) == 0u);
    CHECK(ring.Acquire(5) == first);
}

TEST_CASE("D3D12 frame resource ring rejects invalid submission ownership", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12FrameResourceRingState ring(3);

    CHECK_THROWS_AS(ring.MarkSubmitted(3, 1), std::out_of_range);
    CHECK_THROWS_AS(ring.MarkSubmitted(0, 0), std::runtime_error);
}

TEST_CASE("D3D12 frame resource ring reports the last submitted fence for destruction safety", "[RHI][D3D12]")
{
    Ant::D3D12::D3D12FrameResourceRingState ring(3);

    const std::size_t first = ring.Acquire(0);
    ring.MarkSubmitted(first, 5);
    const std::size_t second = ring.Acquire(0);
    ring.MarkSubmitted(second, 9);

    CHECK(ring.GetLastSubmittedFenceValue() == 9u);
}
