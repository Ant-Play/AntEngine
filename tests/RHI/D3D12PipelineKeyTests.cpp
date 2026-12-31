#include "D3D12Pipeline.h"
#include "D3D12PipelineLibrary.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Pipeline library keys include complete render state, root layout and shader contents",
          "[RHI][D3D12][PipelineLibrary]")
{
    using namespace Ant;
    using namespace Ant::D3D12;
    Sha256Digest root{};
    auto layout = root;
    layout[2] = 1;
    std::array<std::uint8_t, 4> shader{10,20,30,40};
    auto copy = shader;
    D3D12_INPUT_ELEMENT_DESC input{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                                    D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
    auto otherInput = input;
    std::string alias(input.SemanticName);
    otherInput.SemanticName = alias.c_str();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.InputLayout = {&input, 1};
    d.VS = {shader.data(), shader.size()};
    d.PS = {copy.data(), copy.size()};
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    const auto base = GraphicsLibraryKey(d, root);
    REQUIRE(base.has_value());
    d.InputLayout = {&otherInput, 1};
    CHECK(base == GraphicsLibraryKey(d, root));
    CHECK(base != GraphicsLibraryKey(d, layout));
    otherInput.AlignedByteOffset = 16;
    CHECK(base != GraphicsLibraryKey(d, root));
    otherInput = input;
    ++shader[0];
    CHECK(base != GraphicsLibraryKey(d, root));
    --shader[0];
    ++copy[1];
    CHECK(base != GraphicsLibraryKey(d, root));
    --copy[1];
    CHECK(base == GraphicsLibraryKey(d, root));
    const auto distinct = [&](const auto& change) {
        auto variant = d;
        change(variant);
        const auto id = GraphicsLibraryKey(variant, root);
        REQUIRE(id.has_value());
        CHECK(base != id);
    };
    distinct([](auto& x) { x.RasterizerState.DepthBiasClamp = .75f; });
    distinct([](auto& x) { x.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL; });
    distinct([](auto& x) { x.DepthStencilState.BackFace.StencilPassOp = D3D12_STENCIL_OP_KEEP; });
    distinct([](auto& x) { x.BlendState.RenderTarget[0].BlendEnable = TRUE; });
    distinct([](auto& x) { x.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB; });
    distinct([](auto& x) { x.DSVFormat = DXGI_FORMAT_D32_FLOAT; });
    distinct([](auto& x) { x.SampleDesc.Count = 2; });
    distinct([](auto& x) { x.NodeMask = 1; });
    d.StreamOutput.NumEntries = 1;
    CHECK_FALSE(GraphicsLibraryKey(d, root));
    D3D12_COMPUTE_PIPELINE_STATE_DESC c{};
    c.CS = {shader.data(),shader.size()};
    const auto compute = ComputeLibraryKey(c, root);
    REQUIRE(compute.has_value());
    CHECK(compute != base);
    CHECK(compute != ComputeLibraryKey(c, layout));
    c.CS = {copy.data(), copy.size()};
    CHECK(compute == ComputeLibraryKey(c, root));
    ++copy[3];
    CHECK(compute != ComputeLibraryKey(c, root));
    c.CachedPSO.CachedBlobSizeInBytes = 3;
    CHECK_FALSE(ComputeLibraryKey(c, root));
}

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
