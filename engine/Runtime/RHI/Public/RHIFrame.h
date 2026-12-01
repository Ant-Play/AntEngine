#pragma once

#include <cstddef>
#include <cstdint>

namespace Ant::RHI
{
    class IRHIBuffer;
    class IRHITexture;

    enum class Format
    {
        Unknown,
        B8G8R8A8Unorm,
        R8G8B8A8Unorm,
        D24UnormS8Uint,
        D32Float,
        R8G8B8A8Srgb,
        R16G16B16A16Float,
    };

    struct FormatInfo
    {
        std::uint32_t m_BytesPerPixel = 0;
        bool m_bIsDepthStencil = false;
    };

    constexpr FormatInfo GetFormatInfo(Format format) noexcept
    {
        switch (format)
        {
        case Format::B8G8R8A8Unorm:
        case Format::R8G8B8A8Unorm:
        case Format::R8G8B8A8Srgb:
            return FormatInfo{4, false};
        case Format::R16G16B16A16Float:
            return FormatInfo{8, false};
        case Format::D24UnormS8Uint:
        case Format::D32Float:
            return FormatInfo{4, true};
        default:
            return FormatInfo{};
        }
    }

    struct ClearColor
    {
        constexpr ClearColor() noexcept = default;
        constexpr ClearColor(float r, float g, float b, float a) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        float m_R = 0.0f;
        float m_G = 0.0f;
        float m_B = 0.0f;
        float m_A = 1.0f;
    };

    struct ClearDepthStencil
    {
        constexpr ClearDepthStencil() noexcept = default;
        constexpr ClearDepthStencil(float depth, std::uint8_t stencil = 0) noexcept
            : m_Depth(depth)
            , m_Stencil(stencil)
        {
        }

        float m_Depth = 1.0f;
        std::uint8_t m_Stencil = 0;
    };

    struct DepthAttachmentDesc
    {
        bool m_bEnabled = false;
        Format m_Format = Format::D24UnormS8Uint;
        ClearDepthStencil m_Clear;
    };

    struct ViewportDesc
    {
        constexpr ViewportDesc() noexcept = default;
        constexpr ViewportDesc(float width, float height) noexcept
            : m_Width(width)
            , m_Height(height)
        {
        }

        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        float m_MinDepth = 0.0f;
        float m_MaxDepth = 1.0f;
    };

    enum class AttachmentLoadOp
    {
        Clear,
        Load,
    };

    enum class AttachmentStoreOp
    {
        Store,
        Discard,
    };

    struct SwapChainRenderPassDesc
    {
        ClearColor m_ColorClear;
        DepthAttachmentDesc m_DepthAttachment;
        ViewportDesc m_Viewport;
        AttachmentLoadOp m_ColorLoad = AttachmentLoadOp::Clear;
        AttachmentStoreOp m_ColorStore = AttachmentStoreOp::Store;
        bool m_bGraphManaged = false;
    };

    struct TextureRenderPassDesc
    {
        IRHITexture* m_ColorTarget = nullptr;
        ClearColor m_ColorClear;
        DepthAttachmentDesc m_DepthAttachment;
        ViewportDesc m_Viewport;
        IRHITexture* m_DepthTarget = nullptr;
        AttachmentLoadOp m_ColorLoad = AttachmentLoadOp::Clear;
        AttachmentStoreOp m_ColorStore = AttachmentStoreOp::Store;
        AttachmentLoadOp m_DepthLoad = AttachmentLoadOp::Clear;
        AttachmentStoreOp m_DepthStore = AttachmentStoreOp::Store;
        bool m_bGraphManaged = false;
    };

    struct FrameStatistics
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
    };

    enum class GraphicsPipeline
    {
        Surface,
        DepthOnly,
    };

    enum class IndexFormat
    {
        Uint32,
    };

    struct MeshTransformConstants
    {
        float m_LocalToWorld[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_NormalToWorld[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_ViewProjection[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
    };

    struct MeshViewUniformData
    {
        float m_View[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_Projection[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_ViewProjection[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_PreviousViewProjection[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_CameraWorldPosition[4] = {};
        float m_ViewportSize[4] = {};
        float m_TemporalJitter[4] = {};
    };

    struct MeshPrimitiveUniformData
    {
        float m_LocalToWorld[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_NormalToWorld[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_PreviousLocalToWorld[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_BoundsOrigin[4] = {};
        float m_BoundsExtent[4] = {};
        float m_BoundsRadius = 0.0f;
        float m_MaterialBaseColor[4] = {1.0f, 0.85f, 0.25f, 1.0f};
        std::uint32_t m_PrimitiveIndex = 0;
        std::uint32_t m_PrimitiveGeneration = 0;
        std::uint32_t m_Flags = 0;
        float m_MaterialParameters[4] = {0.0f, 0.5f, 1.0f, 0.0f};
        float m_MaterialEmissive[4] = {};
    };

    struct MeshForwardLightUniformData
    {
        static constexpr std::size_t MaxLocalLights = 8;
        float m_DirectionAndEnabled[4] = {1.0f, 0.0f, 0.0f, 0.0f};
        float m_ColorAndIntensity[4] = {1.0f, 1.0f, 1.0f, 0.0f};
        float m_WorldToShadowClip[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f,
        };
        float m_SkyColorAndIntensity[4] = {};
        float m_GroundColor[4] = {};
        float m_ShadowBiasAndEnabled[4] = {};
        std::uint32_t m_LightingOptions[4] = {};
        float m_LocalPositionAndRange[MaxLocalLights][4] = {};
        float m_LocalColorAndIntensity[MaxLocalLights][4] = {};
        float m_LocalDirectionAndOuterCosine[MaxLocalLights][4] = {};
        float m_LocalConeAndType[MaxLocalLights][4] = {};
    };

    struct MeshUniformData
    {
        MeshViewUniformData m_View;
        MeshPrimitiveUniformData m_Primitive;
        MeshForwardLightUniformData m_ForwardLight;
    };

    inline constexpr std::uint32_t MaxSkinJoints = 64;
    struct MeshSkinPalette
    {
        float m_Matrices[MaxSkinJoints][16] = {};
        float m_NormalMatrices[MaxSkinJoints][16] = {};
    };

    struct DrawMeshDesc
    {
        // Borrowed buffers must outlive command recording and GPU execution.
        IRHIBuffer* m_VertexBuffer = nullptr;
        IRHIBuffer* m_IndexBuffer = nullptr;
        std::uint32_t m_VertexStrideInBytes = 0;
        std::uint32_t m_VertexCount = 0;
        // Task 4 only defines uint32 indexed triangle-list draw packets.
        IndexFormat m_IndexFormat = IndexFormat::Uint32;
        std::uint32_t m_IndexCount = 0;
        std::uint32_t m_StartIndex = 0;
        std::int32_t m_BaseVertex = 0;
        const MeshSkinPalette* m_SkinPalette = nullptr;
    };
}
