#pragma once

#include "Misc/Result.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Asset
{
    enum class TexturePixelFormat
    {
        Unknown,
        R8G8B8A8Unorm,
        R8G8B8A8Srgb,
    };

    std::uint32_t GetTexturePixelFormatBytesPerPixel(TexturePixelFormat format) noexcept;

    struct TextureMip final
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::uint32_t m_RowPitchInBytes = 0;
        std::vector<std::uint8_t> m_Pixels;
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

    private:
        TexturePixelFormat m_Format = TexturePixelFormat::Unknown;
        std::vector<TextureMip> m_Mips;
        std::string m_DebugName;
    };

    [[nodiscard]] std::string SaveAntTexture(const TextureAsset& texture);
    [[nodiscard]] Ant::Result<TextureAsset, std::string> LoadAntTexture(
        std::string_view content, std::string debugName = {});
}
