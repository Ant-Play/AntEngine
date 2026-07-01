#include "D3D12DepthBuffer.h"
#include "D3D12Device.h"
#include "D3D12RHI.h"

#include <catch_amalgamated.hpp>

TEST_CASE("D3D12 depth buffer creates a DSV-backed texture and resizes it", "[RHI][D3D12][Depth]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;
    std::unique_ptr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    auto* d3d12Device = dynamic_cast<Ant::D3D12::D3D12Device*>(device.get());
    REQUIRE(d3d12Device != nullptr);

    Ant::D3D12::D3D12DepthBuffer depthBuffer;

    depthBuffer.Init(
        d3d12Device->GetNativeDevice(),
        640,
        360,
        Ant::RHI::Format::D24UnormS8Uint,
        "TestDepth");

    CHECK(depthBuffer.IsValid());
    CHECK(depthBuffer.GetWidth() == 640u);
    CHECK(depthBuffer.GetHeight() == 360u);
    CHECK(depthBuffer.GetFormat() == DXGI_FORMAT_D24_UNORM_S8_UINT);
    CHECK(depthBuffer.GetResource() != nullptr);
    CHECK(depthBuffer.GetDepthStencilView().ptr != 0u);

    depthBuffer.Resize(1280, 720);

    CHECK(depthBuffer.IsValid());
    CHECK(depthBuffer.GetWidth() == 1280u);
    CHECK(depthBuffer.GetHeight() == 720u);
    CHECK(depthBuffer.GetResource() != nullptr);
    CHECK(depthBuffer.GetDepthStencilView().ptr != 0u);
}
