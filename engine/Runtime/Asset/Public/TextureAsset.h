#pragma once

#include "Misc/Result.h"
#include "Templates/SharedPtr.h"

#include <cstdint>
#include <iosfwd>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Game { class PackageAssetStream; }

namespace Ant::Asset
{
    enum class TexturePixelFormat
    {
        Unknown,
        R8G8B8A8Unorm,
        R8G8B8A8Srgb,
        R16G16B16A16Float,
    };

    std::uint32_t GetTexturePixelFormatBytesPerPixel(TexturePixelFormat format) noexcept;

    struct TextureMip final
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::uint32_t m_RowPitchInBytes = 0;
        std::vector<std::uint8_t> m_Pixels;
    };

    struct TextureTraceAlpha
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::vector<std::uint8_t> m_Texels;

        [[nodiscard]] std::span<const std::uint8_t> GetTexels() const noexcept { return m_Texels; }
    };

    struct TextureTraceAlphaLookup
    {
        Ant::SharedPtr<const TextureTraceAlpha> m_Alpha;
        std::uint64_t m_ExtractedBytes = 0;
        bool m_bReusedBackgroundPreparation = false;
    };

    class TextureAsset final
    {
    public:
        TextureAsset(
            std::uint32_t width,
            std::uint32_t height,
            TexturePixelFormat format,
            std::uint32_t rowPitchInBytes,
            std::vector<std::uint8_t> pixels,
            std::string debugName = {});
        TextureAsset(TexturePixelFormat format, std::vector<TextureMip> mips, std::string debugName = {});

        std::uint32_t GetWidth() const noexcept;
        std::uint32_t GetHeight() const noexcept;
        TexturePixelFormat GetFormat() const noexcept;
        std::uint32_t GetBytesPerPixel() const noexcept;
        std::uint32_t GetRowPitchInBytes() const noexcept;
        const std::vector<std::uint8_t>& GetPixels() const noexcept;
        const std::vector<TextureMip>& GetMips() const noexcept;
        const std::string& GetDebugName() const noexcept;
        // Assigned by the package decoder before it publishes an immutable payload.
        [[nodiscard]] std::string_view GetVerifiedNativePayloadSha256() const noexcept { return m_VerifiedPayloadSha256; }
        [[nodiscard]] TextureTraceAlphaLookup GetOrExtractTraceAlpha() const;

    private:
        friend class Ant::Game::PackageAssetStream;
        void SetVerifiedNativePayloadSha256(const std::string& sha256) { m_VerifiedPayloadSha256 = sha256; }
        [[nodiscard]] TextureTraceAlphaLookup PrepareTraceAlpha(bool background) const;

        struct TraceAlphaCache;

        TexturePixelFormat m_Format = TexturePixelFormat::Unknown;
        std::vector<TextureMip> m_Mips;
        std::string m_DebugName;
        std::string m_VerifiedPayloadSha256;
        Ant::SharedPtr<TraceAlphaCache> m_TraceAlphaCache;
    };

    [[nodiscard]] std::string SaveAntTexture(const TextureAsset& texture);
    [[nodiscard]] Ant::Result<TextureAsset, std::string> LoadAntTexture(
        std::string_view content, std::string debugName = {});
    // Seekable binary input, read from offset zero.
    [[nodiscard]] Ant::Result<TextureAsset, std::string> ReadAntTextureFile(
        std::istream& input, std::string debugName = {});
    struct TexturePreviewSource
    {
        std::uint32_t m_Width = 0, m_Height = 0;
        std::uint32_t m_Levels = 0, m_PreviewLevel = 0;
    };

    // One reduced mip for display only. Validates the chain and selected pixels.
    [[nodiscard]] Ant::Result<TextureAsset, std::string> ReadAntTexturePreview(
        std::istream& input, std::uint32_t edge, std::size_t byteBudget, TexturePreviewSource* source = nullptr);
}
