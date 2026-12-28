#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace Ant::RHI
{
    class IRHIBuffer;
    class IRHIShaderResourceView;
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
        R32G32B32A32Float,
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
        case Format::R32G32B32A32Float:
            return FormatInfo{16, false};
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
        bool m_bCameraDepth = false;
        bool m_bPrepassedDepth = false;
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
        // Optional opaque surface attachments. All four must be present
        // together and have the same extent as the HDR primary target.
        std::array<IRHITexture*, 4> m_SurfaceTargets{};
    };

    struct SurfaceMaterial
    {
        float m_Specular[4] = {1, 1, 1, 1};
        float m_Emission[4]{};
    };
    static_assert(sizeof(SurfaceMaterial) == 32);
    inline constexpr std::size_t MaxSurfaceMaterials = 2048;

    struct FrameStatistics
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
    };

    // Added to TonemapConstants.ExposureAndFlags.y alongside the existing output mode.
    inline constexpr float TonemapSpatialAntialiasing = 4.0f;
    inline constexpr float TonemapFilmic = 8.0f;

    enum class GraphicsPipeline
    {
        Surface,
        DepthOnly,
    };

    // Shared predicate for asset-side streaming, material bindings and PSO creation.
    // The base BRDF still supports metallic, roughness, colored specular and emission.
    template<class Material>
    [[nodiscard]] constexpr bool RequiresExtendedSurface(const Material& material) noexcept
    {
        return material.m_bThinGlass || material.m_ClearcoatFactor != 0 || material.m_DiffuseWrap != 0 ||
            material.m_FabricSheen != 0 || material.m_FiberAnisotropy != 0 || material.m_IrisDepth != 0 ||
            material.m_SurfaceRipple != 0 || material.m_VaporDensity != 0 || material.m_PortraitResponse != 0;
    }

    struct MeshPipelinePrecacheDesc
    {
        Format m_ColorFormat = Format::Unknown;
        Format m_DepthFormat = Format::Unknown;
        bool m_bSkinned = false;
        bool m_bTextured = false;
        bool m_bVirtualTexture = false;
        bool m_bDoubleSided = false;
        bool m_bThinGlass = false;
        bool m_bAlphaMasked = false;
        bool m_bCameraDepth = false;
        bool m_bExtendedSurface = false;
        bool m_bPrepassedDepth = false;
        bool m_bInstanced = false;

        friend bool operator==(const MeshPipelinePrecacheDesc&, const MeshPipelinePrecacheDesc&) = default;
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

    inline constexpr std::uint32_t CountSurfaceFragments = 0x800u;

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
        float m_MaterialSpecular[4] = {1, 1, 1, 1};
        float m_MaterialClearcoat[4] = {};
        float m_MaterialTransmission[4] = {};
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
        float m_DiffuseGIOriginAndSpacing[4] = {};
        std::uint32_t m_DiffuseGIGrid[4] = {};
        std::uint32_t m_DiffuseGIGridOffset[4] = {};
        float m_WorldToVirtualShadow[16] = {};
        std::uint32_t m_VirtualShadowInfo[4] = {};
        float m_VirtualShadowBias[4] = {};
        float m_LocalLightBufferOrigin[4] = {}; // xyz origin, w = emissive radiance multiplier minus one.
        float m_SunShadowParameters[4] = {};
        float m_ReflectionCenterAndLayer[4] = {};
        float m_ReflectionExtentAndCount[4] = {};
        float m_InteriorCenters[4][4] = {};
        float m_InteriorExtents[4][4] = {};
        std::uint32_t m_ReflectionGrid[4] = {};
    };

    struct MeshUniformData
    {
        MeshViewUniformData m_View;
        MeshPrimitiveUniformData m_Primitive;
        MeshForwardLightUniformData m_ForwardLight;
    };

    struct SceneLightingBinding
    {
        IRHIBuffer* m_DiffuseProbes = nullptr;
        IRHIBuffer* m_VirtualShadowPages = nullptr;
        const IRHIShaderResourceView* m_VirtualShadowAtlas = nullptr;
        IRHIBuffer* m_LocalLights = nullptr;
        IRHIBuffer* m_ScreenOcclusion = nullptr;
        const IRHIShaderResourceView* m_LocalShadowAtlas = nullptr;
        const IRHIShaderResourceView* m_RadianceHistory = nullptr;
    };

    inline constexpr std::uint32_t MaxSkinJoints = 64;
    struct MeshSkinPalette
    {
        float m_Matrices[MaxSkinJoints][16] = {};
        float m_NormalMatrices[MaxSkinJoints][16] = {};
    };

    inline constexpr std::uint32_t MaxMeshInstances = 64;
    struct MeshInstanceTransforms
    {
        float m_LocalToWorld[MaxMeshInstances][16];
        float m_NormalToWorld[MaxMeshInstances][16];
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
        // Copied at record time. Only direct, rigid surface draws accept an instance batch.
        const MeshInstanceTransforms* m_Instances = nullptr;
        std::uint32_t m_InstanceCount = 1;
    };

    [[nodiscard]] constexpr bool ValidMeshInstances(const DrawMeshDesc& draw) noexcept
    {
        return draw.m_Instances ? !draw.m_SkinPalette && draw.m_InstanceCount >= 2 &&
            draw.m_InstanceCount <= MaxMeshInstances : draw.m_InstanceCount == 1;
    }
}
