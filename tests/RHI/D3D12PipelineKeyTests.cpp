#include "D3D12Pipeline.h"

#include <catch_amalgamated.hpp>

TEST_CASE("D3D12 mesh pipeline key distinguishes depth state", "[RHI][D3D12][Depth]")
{
    const Ant::D3D12::D3D12MeshPipelineKey colorOnly{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
    };
    const Ant::D3D12::D3D12MeshPipelineKey withDepth{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
        .m_DepthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT,
        .m_bDepthEnabled = true,
        .m_bDepthWriteEnabled = true,
        .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
    };

    CHECK_FALSE(colorOnly == withDepth);
    CHECK(withDepth == withDepth);
}

TEST_CASE("D3D12 mesh pipeline key has stable hashes for cache lookup", "[RHI][D3D12][Pipeline]")
{
    const Ant::D3D12::D3D12MeshPipelineKey colorOnly{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
    };
    const Ant::D3D12::D3D12MeshPipelineKey sameColorOnly{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
    };
    const Ant::D3D12::D3D12MeshPipelineKey withDepth{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
        .m_DepthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT,
        .m_bDepthEnabled = true,
        .m_bDepthWriteEnabled = true,
        .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
    };

    const Ant::D3D12::D3D12MeshPipelineKeyHash hash;

    CHECK(hash(colorOnly) == hash(sameColorOnly));
    CHECK(hash(colorOnly) != hash(withDepth));
}


TEST_CASE("D3D12 mesh pipeline key builds depth-stencil state", "[RHI][D3D12][Depth]")
{
    const Ant::D3D12::D3D12MeshPipelineKey withDepth{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
        .m_DepthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT,
        .m_bDepthEnabled = true,
        .m_bDepthWriteEnabled = true,
        .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
    };

    const D3D12_DEPTH_STENCIL_DESC depthState =
        Ant::D3D12::MakeD3D12DepthStencilStateDesc(withDepth);

    CHECK(depthState.DepthEnable == TRUE);
    CHECK(depthState.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ALL);
    CHECK(depthState.DepthFunc == D3D12_COMPARISON_FUNC_LESS_EQUAL);
    CHECK(depthState.StencilEnable == FALSE);

    const Ant::D3D12::D3D12MeshPipelineKey colorOnly{
        .m_RenderTargetFormat = DXGI_FORMAT_B8G8R8A8_UNORM,
    };
    const D3D12_DEPTH_STENCIL_DESC noDepthState =
        Ant::D3D12::MakeD3D12DepthStencilStateDesc(colorOnly);

    CHECK(noDepthState.DepthEnable == FALSE);
    CHECK(noDepthState.DepthWriteMask == D3D12_DEPTH_WRITE_MASK_ZERO);
}

TEST_CASE("Only opaque virtual-textured depth-writing draws use early depth", "[RHI][D3D12][Depth][VirtualTexture]")
{
    using namespace Ant::D3D12;
    const D3D12MeshPipelineKey opaque{
        .m_RenderTargetFormat = DXGI_FORMAT_R16G16B16A16_FLOAT,
        .m_DepthStencilFormat = DXGI_FORMAT_D24_UNORM_S8_UINT,
        .m_bDepthEnabled = true,
        .m_bDepthWriteEnabled = true,
        .m_bTextured = true,
        .m_bVirtualTexture = true,
    };
    CHECK(CanUseEarlyVirtualTextureDepth(opaque, false, true));
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(opaque, true, true));
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(opaque, false, false));

    auto key = opaque;
    key.m_bEarlyVirtualTextureDepth = true;
    CHECK_FALSE(key == opaque);
    key = opaque;
    key.m_bBlendEnabled = true;
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, false, true));
    key = opaque;
    key.m_bDepthEnabled = false;
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, false, true));
    key = opaque;
    key.m_bDepthWriteEnabled = false;
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, false, true));
    key.m_DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
    CHECK(CanUseEarlyVirtualTextureDepth(key, false, true));
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, true, true));
    key = opaque;
    key.m_bVirtualTexture = false;
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, false, true));
    key = opaque;
    key.m_bTextured = false;
    CHECK_FALSE(CanUseEarlyVirtualTextureDepth(key, false, true));
}
