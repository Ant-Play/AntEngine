#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Ant::Render
{
    inline constexpr std::uint32_t BuiltinShaderArtifactVersion = 3;
    inline constexpr char BuiltinShaderArtifactRelativePath[] = "Shaders/AntBuiltin.ashlib";

    enum class BuiltinShader : std::uint32_t
    {
        BasePassVertex,
        BasePassPixel,
        TexturedBasePassPixel,
        ShadowVertex,
        ImGuiVertex,
        ImGuiPixel,
        FillUint32Compute,
        SkinnedBasePassVertex,
        SkinnedShadowVertex,
        TonemapVertex,
        TonemapPixel,
        ShadowAlphaVertex,
        SkinnedShadowAlphaVertex,
        ShadowPixelTextured,
        ShadowPixelConstant,
        DiffuseGIUpdate,
        DiffuseGIReduce,
        DiffuseGIRayReference,
        DiffuseGIInvalidateLocal,
        DaylightSkyVertex,
        DaylightSkyPixel,
        VirtualGeometrySelectCompute,
        VirtualTexturedBasePassPixel,
        ShadowPixelVirtualTextured,
        DaylightSkyPhotographedPixel,
        VirtualTextureResolveCompute,
        OpaqueVirtualTexturedBasePassPixel,
        ScreenOcclusionCompute,
        CameraDepthPixelVirtualTextured,
        TemporalResolvePixel,
        ScreenRadianceCompute,
        CameraMeterCompute,
        CameraScatterPixel,
        CameraFilmPixel,
        DiffuseGIPrepareShading,
        ObjectMotionVertex,
        SkinnedMotionVertex,
        ObjectMotionPixel,
        CoverageDepthCompute,
        GeometryCoverageCompute,
        StandardSurfacePixel,
        StandardTexturedSurfacePixel,
        StandardVirtualSurfacePixel,
        ThinGlassPixel,
        ThinGlassTexturedPixel,
        SurfaceStorePixel,
        SurfaceStoreTexturedPixel,
        SurfaceStoreVirtualPixel,
        SurfaceResolvePixel,
        LocalShadowRestorePixel,
        InstancedBasePassVertex,
        GameOverlayPixel,
        EditorSelectionPixel,
        EditorOutlinePixel,
        EditorGridPixel,
    };

    struct ShaderArtifactEntry
    {
        BuiltinShader m_Shader;
        std::uint64_t m_SourceHash = 0;
        std::uint64_t m_IncludeHash = 0;
        std::uint64_t m_DefineHash = 0;
        std::uint64_t m_CompilerHash = 0;
        std::uint64_t m_LayoutHash = 0;
        std::string m_Reflection;
        std::vector<std::uint8_t> m_Bytecode;
        std::uint64_t m_Sm6CompilerHash = 0;
        std::uint64_t m_Sm6IncludeHash = 0;
        std::vector<std::uint8_t> m_Sm6Bytecode;
    };

    struct BuiltinShaderDescription
    {
        BuiltinShader m_Shader;
        const char* m_Source;
        const char* m_EntryPoint;
        const char* m_Profile;
        const char* m_DefineValue;
        bool m_bSkinned = false;
        bool m_bVirtualTexture = false;

        // The compiler's reflection must match the canonical C++ layout exactly.
        [[nodiscard]] std::string GetLayout() const;
        [[nodiscard]] std::uint64_t HashLayout(const std::string& reflectedLayout) const;
        [[nodiscard]] std::uint64_t GetDefineHash() const;
    };

    [[nodiscard]] std::vector<BuiltinShaderDescription> DescribeBuiltinShaders();
    [[nodiscard]] std::uint64_t HashShaderBytes(const void* data, std::size_t size) noexcept;
    [[nodiscard]] std::uint64_t HashShaderText(const std::string& text) noexcept;

    void WriteBuiltinShaderArtifact(
        const std::filesystem::path& path,
        const std::vector<ShaderArtifactEntry>& entries);
    void ValidateBuiltinShaderArtifact(const std::filesystem::path& path);
    [[nodiscard]] std::vector<std::uint8_t> LoadBuiltinShaderBytecode(
        BuiltinShader shader, bool preferSm6 = false);
    [[nodiscard]] bool HasBuiltinSm6Shader(BuiltinShader shader);
}
