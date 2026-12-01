#include "TextureAsset.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::Asset
{
    namespace
    {
        constexpr std::string_view TextureHeader = "ANTTEX 2\n";

        void ValidateMip(const TextureMip& mip, std::uint32_t bytesPerPixel)
        {
            if (mip.m_Width == 0 || mip.m_Height == 0 ||
                mip.m_Width > std::numeric_limits<std::uint32_t>::max() / bytesPerPixel)
            {
                throw std::invalid_argument("Invalid texture mip dimensions.");
            }
            if (mip.m_RowPitchInBytes < mip.m_Width * bytesPerPixel ||
                static_cast<std::uint64_t>(mip.m_RowPitchInBytes) * mip.m_Height != mip.m_Pixels.size())
            {
                throw std::invalid_argument("Texture mip pitch and byte count are inconsistent.");
            }
        }

        void AppendUInt(std::string& output, std::uint32_t value)
        {
            for (unsigned shift = 0; shift < 32; shift += 8)
            {
                output.push_back(static_cast<char>((value >> shift) & 0xff));
            }
        }

        bool ReadUInt(std::string_view& content, std::uint32_t& value)
        {
            if (content.size() < 4)
            {
                return false;
            }
            value = 0;
            for (unsigned index = 0; index < 4; ++index)
            {
                value |= static_cast<std::uint32_t>(static_cast<unsigned char>(content[index])) << (index * 8);
            }
            content.remove_prefix(4);
            return true;
        }
    }

    std::uint32_t GetTexturePixelFormatBytesPerPixel(TexturePixelFormat format) noexcept
    {
        switch (format)
        {
        case TexturePixelFormat::R8G8B8A8Unorm:
        case TexturePixelFormat::R8G8B8A8Srgb:
            return 4;
        default:
            return 0;
        }
    }

    TextureAsset::TextureAsset(
        std::uint32_t width, std::uint32_t height, TexturePixelFormat format,
        std::uint32_t rowPitchInBytes, std::vector<std::uint8_t> pixels, std::string debugName)
        : TextureAsset(format, std::vector<TextureMip>{{ width, height, rowPitchInBytes, std::move(pixels) }},
            std::move(debugName))
    {
    }

    TextureAsset::TextureAsset(TexturePixelFormat format, std::vector<TextureMip> mips, std::string debugName)
        : m_Format(format)
        , m_Mips(std::move(mips))
        , m_DebugName(std::move(debugName))
    {
        const auto bytesPerPixel = GetTexturePixelFormatBytesPerPixel(m_Format);
        if (m_Mips.empty() || bytesPerPixel == 0)
        {
            throw std::invalid_argument("Texture requires a supported format and at least one mip.");
        }
        for (std::size_t index = 0; index < m_Mips.size(); ++index)
        {
            const auto& mip = m_Mips[index];
            ValidateMip(mip, bytesPerPixel);
            if (index > 0)
            {
                const auto& previous = m_Mips[index - 1];
                if ((previous.m_Width == 1 && previous.m_Height == 1) ||
                    mip.m_Width != std::max(1u, previous.m_Width / 2) ||
                    mip.m_Height != std::max(1u, previous.m_Height / 2))
                {
                    throw std::invalid_argument("Invalid texture mip chain.");
                }
            }
        }
    }

    std::uint32_t TextureAsset::GetWidth() const noexcept { return m_Mips.front().m_Width; }
    std::uint32_t TextureAsset::GetHeight() const noexcept { return m_Mips.front().m_Height; }
    TexturePixelFormat TextureAsset::GetFormat() const noexcept { return m_Format; }
    std::uint32_t TextureAsset::GetBytesPerPixel() const noexcept { return GetTexturePixelFormatBytesPerPixel(m_Format); }
    std::uint32_t TextureAsset::GetRowPitchInBytes() const noexcept { return m_Mips.front().m_RowPitchInBytes; }
    const std::vector<std::uint8_t>& TextureAsset::GetPixels() const noexcept { return m_Mips.front().m_Pixels; }
    const std::vector<TextureMip>& TextureAsset::GetMips() const noexcept { return m_Mips; }
    const std::string& TextureAsset::GetDebugName() const noexcept { return m_DebugName; }

    std::string SaveAntTexture(const TextureAsset& texture)
    {
        std::string output(TextureHeader);
        AppendUInt(output, texture.GetFormat() == TexturePixelFormat::R8G8B8A8Srgb ? 1u : 0u);
        AppendUInt(output, static_cast<std::uint32_t>(texture.GetMips().size()));
        for (const auto& mip : texture.GetMips())
        {
            AppendUInt(output, mip.m_Width);
            AppendUInt(output, mip.m_Height);
            AppendUInt(output, mip.m_RowPitchInBytes);
            output.append(reinterpret_cast<const char*>(mip.m_Pixels.data()), mip.m_Pixels.size());
        }
        return output;
    }

    Ant::Result<TextureAsset, std::string> LoadAntTexture(std::string_view content, std::string debugName)
    {
        using Result = Ant::Result<TextureAsset, std::string>;
        if (!content.starts_with(TextureHeader))
        {
            return Result::Failure("Unsupported texture format.");
        }
        content.remove_prefix(TextureHeader.size());
        std::uint32_t format = 0, levels = 0;
        if (!ReadUInt(content, format) || format > 1 || !ReadUInt(content, levels) || levels == 0 || levels > 32)
        {
            return Result::Failure("Invalid texture header.");
        }
        std::vector<TextureMip> mips;
        for (std::uint32_t index = 0; index < levels; ++index)
        {
            TextureMip mip;
            if (!ReadUInt(content, mip.m_Width) || !ReadUInt(content, mip.m_Height) ||
                !ReadUInt(content, mip.m_RowPitchInBytes))
            {
                return Result::Failure("Truncated texture mip header.");
            }
            const std::uint64_t size = static_cast<std::uint64_t>(mip.m_Height) * mip.m_RowPitchInBytes;
            if (size > content.size())
            {
                return Result::Failure("Truncated texture mip data.");
            }
            mip.m_Pixels.resize(static_cast<std::size_t>(size));
            if (size > 0)
            {
                std::memcpy(mip.m_Pixels.data(), content.data(), mip.m_Pixels.size());
            }
            content.remove_prefix(mip.m_Pixels.size());
            mips.push_back(std::move(mip));
        }
        if (!content.empty())
        {
            return Result::Failure("Unexpected data after final texture mip.");
        }
        try
        {
            const auto pixelFormat = format == 1 ? TexturePixelFormat::R8G8B8A8Srgb :
                TexturePixelFormat::R8G8B8A8Unorm;
            return Result::Success(TextureAsset(pixelFormat, std::move(mips), std::move(debugName)));
        }
        catch (const std::invalid_argument& error)
        {
            return Result::Failure(error.what());
        }
    }
}
