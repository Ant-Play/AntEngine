#include "TextureAsset.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::Asset
{
    std::uint32_t GetTexturePixelFormatBytesPerPixel(TexturePixelFormat format) noexcept
    {
        switch (format)
        {
        case TexturePixelFormat::R8G8B8A8Unorm:
            return 4;
        default:
            return 0;
        }
    }

    TextureAsset::TextureAsset(
        std::uint32_t width,
        std::uint32_t height,
        TexturePixelFormat format,
        std::uint32_t rowPitchInBytes,
        std::vector<std::uint8_t> pixels,
        std::string debugName)
        : m_Width(width)
        , m_Height(height)
        , m_Format(format)
        , m_RowPitchInBytes(rowPitchInBytes)
        , m_Pixels(std::move(pixels))
        , m_DebugName(std::move(debugName))
    {
        if (m_Width == 0 || m_Height == 0)
        {
            throw std::invalid_argument("TextureAsset dimensions must be non-zero.");
        }

        const std::uint32_t bytesPerPixel = GetTexturePixelFormatBytesPerPixel(m_Format);
        if (bytesPerPixel == 0)
        {
            throw std::invalid_argument("TextureAsset format must be supported.");
        }

        if (m_Width > (std::numeric_limits<std::uint32_t>::max() / bytesPerPixel))
        {
            throw std::invalid_argument("TextureAsset row byte count overflows uint32.");
        }

        const std::uint32_t minimumRowPitch = m_Width * bytesPerPixel;
        if (m_RowPitchInBytes < minimumRowPitch)
        {
            throw std::invalid_argument("TextureAsset row pitch is smaller than one tightly packed row.");
        }

        if (m_Height > (std::numeric_limits<std::uint64_t>::max() / m_RowPitchInBytes))
        {
            throw std::invalid_argument("TextureAsset pixel byte count overflows uint64.");
        }

        const std::uint64_t expectedByteCount =
            static_cast<std::uint64_t>(m_RowPitchInBytes) * m_Height;
        if (expectedByteCount > std::numeric_limits<std::size_t>::max() ||
            m_Pixels.size() != static_cast<std::size_t>(expectedByteCount))
        {
            throw std::invalid_argument("TextureAsset pixel byte count must match row pitch times height.");
        }
    }

    std::uint32_t TextureAsset::GetWidth() const noexcept
    {
        return m_Width;
    }

    std::uint32_t TextureAsset::GetHeight() const noexcept
    {
        return m_Height;
    }

    TexturePixelFormat TextureAsset::GetFormat() const noexcept
    {
        return m_Format;
    }

    std::uint32_t TextureAsset::GetBytesPerPixel() const noexcept
    {
        return GetTexturePixelFormatBytesPerPixel(m_Format);
    }

    std::uint32_t TextureAsset::GetRowPitchInBytes() const noexcept
    {
        return m_RowPitchInBytes;
    }

    const std::vector<std::uint8_t>& TextureAsset::GetPixels() const noexcept
    {
        return m_Pixels;
    }

    const std::string& TextureAsset::GetDebugName() const noexcept
    {
        return m_DebugName;
    }
}
