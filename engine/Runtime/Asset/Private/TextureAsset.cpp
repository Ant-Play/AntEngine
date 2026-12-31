#include "TextureAsset.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <istream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace Ant::Asset
{
    struct TextureAsset::TraceAlphaCache
    {
        std::mutex m_Mutex;
        Ant::SharedPtr<const TextureTraceAlpha> m_Alpha;
        bool m_bReady = false;
        bool m_bPreparedInBackground = false;
    };

    namespace
    {
        constexpr std::string_view TextureHeader = "ANTTEX 2\n";
        // ANTTEX 2 wire values are the index in this append-only table.
        constexpr std::array TextureFormats{TexturePixelFormat::R8G8B8A8Unorm,
            TexturePixelFormat::R8G8B8A8Srgb, TexturePixelFormat::R16G16B16A16Float};

        void ValidateLayout(const TextureMip& mip, std::uint32_t bytesPerPixel)
        {
            if (mip.m_Width == 0 || mip.m_Height == 0 ||
                mip.m_Width > std::numeric_limits<std::uint32_t>::max() / bytesPerPixel)
            {
                throw std::invalid_argument("Invalid texture mip dimensions.");
            }
            if (mip.m_RowPitchInBytes < mip.m_Width * bytesPerPixel)
                throw std::invalid_argument("Invalid texture row pitch.");
        }

        void ValidateMip(const TextureMip& mip, std::uint32_t bytesPerPixel)
        {
            ValidateLayout(mip, bytesPerPixel);
            if (static_cast<std::uint64_t>(mip.m_RowPitchInBytes) * mip.m_Height != mip.m_Pixels.size())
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

        bool FollowsMip(const TextureMip& mip, const TextureMip& previous)
        {
            return (previous.m_Width != 1 || previous.m_Height != 1) &&
                mip.m_Width == std::max(1u, previous.m_Width / 2) &&
                mip.m_Height == std::max(1u, previous.m_Height / 2);
        }

        // Both memory and seekable inputs use the same wire format and bounds.
        // Full loads copy each payload once into the destination mip. Thumbnail
        // reads validate every descriptor but only fetch the requested pixels.
        class TextureReader
        {
        public:
            explicit TextureReader(std::string_view bytes) : m_Data(bytes), m_Size(bytes.size()) {}

            explicit TextureReader(std::istream& file) : m_File(&file)
            {
                file.seekg(0, std::ios::end);
                const std::streamoff size = file.tellg();
                if (size > 0 && file.seekg(0))
                    m_Size = static_cast<std::uint64_t>(size);
            }

            std::uint64_t Offset() const noexcept { return m_Offset; }
            std::uint64_t Remaining() const noexcept { return m_Size - m_Offset; }

            bool Seek(std::uint64_t offset)
            {
                if (offset > m_Size) return false;
                if (m_File && !m_File->seekg(static_cast<std::streamoff>(offset))) return false;
                m_Offset = offset;
                return true;
            }

            bool Read(void* out, std::size_t count)
            {
                if (count > Remaining()) return false;
                if (m_File)
                {
                    if (!std::in_range<std::streamsize>(count) ||
                        !m_File->read(static_cast<char*>(out), static_cast<std::streamsize>(count)))
                        return false;
                }
                else if (count)
                    std::memcpy(out, m_Data.data() + static_cast<std::size_t>(m_Offset), count);
                m_Offset += count;
                return true;
            }

            bool UInt(std::uint32_t& value)
            {
                std::array<unsigned char, 4> bytes;
                if (!Read(bytes.data(), bytes.size())) return false;
                value = 0;
                for (unsigned i = 0; i < 4; ++i)
                    value |= static_cast<std::uint32_t>(bytes[i]) << (i * 8);
                return true;
            }

            bool End() const
            {
                if (Remaining()) return false;
                return !m_File || (m_File->peek() == std::char_traits<char>::eof() && !m_File->bad());
            }

        private:
            std::string_view m_Data;
            std::istream* m_File = nullptr;
            std::uint64_t m_Size = 0;
            std::uint64_t m_Offset = 0;
        };

        using TextureResult = Ant::Result<TextureAsset, std::string>;

        TextureResult DecodeTexture(TextureReader input, std::string debugName,
            std::uint32_t previewEdge = 0, std::size_t previewBudget = 0, TexturePreviewSource* source = nullptr)
        {
            std::array<char, TextureHeader.size()> magic;
            if (!input.Read(magic.data(), magic.size()) ||
                std::string_view(magic.data(), magic.size()) != TextureHeader)
                return TextureResult::Failure("Unsupported texture format.");
            std::uint32_t format = 0, levels = 0;
            if (!input.UInt(format) || format >= TextureFormats.size() || !input.UInt(levels) ||
                levels == 0 || levels > 32)
                return TextureResult::Failure("Invalid texture header.");

            const auto bpp = GetTexturePixelFormatBytesPerPixel(TextureFormats[format]);
            std::vector<TextureMip> mips;
            mips.reserve(levels);
            std::size_t chosen = 0;
            std::uint64_t address = 0;
            try
            {
                for (std::uint32_t index = 0; index < levels; ++index)
                {
                    TextureMip mip;
                    if (!input.UInt(mip.m_Width) || !input.UInt(mip.m_Height) || !input.UInt(mip.m_RowPitchInBytes))
                        return TextureResult::Failure("Truncated texture mip header.");

                    const auto bytes = std::uint64_t(mip.m_Height) * mip.m_RowPitchInBytes;
                    if (bytes > input.Remaining() || !std::in_range<std::size_t>(bytes))
                        return TextureResult::Failure("Truncated texture mip data.");
                    ValidateLayout(mip, bpp);
                    if (!mips.empty() && !FollowsMip(mip, mips.back()))
                        return TextureResult::Failure("Invalid texture mip chain.");
                    if (previewEdge)
                    {
                        if (index == 0 || std::max(mip.m_Width, mip.m_Height) >= previewEdge)
                        {
                            chosen = index;
                            address = input.Offset();
                        }
                        if (!input.Seek(input.Offset() + bytes))
                            return TextureResult::Failure("Could not skip texture mip.");
                    }
                    else
                    {
                        mip.m_Pixels.resize(static_cast<std::size_t>(bytes));
                        if (!input.Read(mip.m_Pixels.data(), mip.m_Pixels.size()))
                            return TextureResult::Failure("Truncated texture mip data.");
                    }
                    mips.push_back(std::move(mip));
                }
                if (!input.End()) return TextureResult::Failure("Unexpected data after final texture mip.");
                if (previewEdge)
                {
                    const TexturePreviewSource info{mips[0].m_Width, mips[0].m_Height, levels,
                        static_cast<std::uint32_t>(chosen)};
                    TextureMip mip = std::move(mips[chosen]);
                    const auto bytes = static_cast<std::size_t>(mip.m_Height) * mip.m_RowPitchInBytes;
                    if (bytes > previewBudget) return TextureResult::Failure("Preview exceeds the texture budget.");
                    mip.m_Pixels.resize(bytes);
                    if (!input.Seek(address) || !input.Read(mip.m_Pixels.data(), bytes))
                        return TextureResult::Failure("Could not read texture preview mip.");
                    mips.clear();
                    mips.push_back(std::move(mip));
                    if (source) *source = info;
                }
                return TextureResult::Success(TextureAsset(TextureFormats[format], std::move(mips), std::move(debugName)));
            }
            catch (const std::invalid_argument& error)
            {
                return TextureResult::Failure(error.what());
            }
        }
    }

    std::uint32_t GetTexturePixelFormatBytesPerPixel(TexturePixelFormat format) noexcept
    {
        switch (format)
        {
        case TexturePixelFormat::R8G8B8A8Unorm:
        case TexturePixelFormat::R8G8B8A8Srgb:
            return 4;
        case TexturePixelFormat::R16G16B16A16Float:
            return 8;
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
        , m_TraceAlphaCache(Ant::MakeShared<TraceAlphaCache>())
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
            if (m_Format == TexturePixelFormat::R16G16B16A16Float)
            {
                for (std::uint32_t y = 0; y < mip.m_Height; ++y)
                {
                    const auto* row = mip.m_Pixels.data() + static_cast<std::size_t>(mip.m_RowPitchInBytes) * y;
                    for (std::uint32_t byte = 1; byte < mip.m_Width * bytesPerPixel; byte += 2)
                        if ((row[byte] & 0x7c) == 0x7c)
                            throw std::invalid_argument("HDR texture components must be finite little-endian binary16 values.");
                }
            }
            if (index > 0)
            {
                const auto& previous = m_Mips[index - 1];
                if (!FollowsMip(mip, previous))
                {
                    throw std::invalid_argument("Invalid texture mip chain.");
                }
            }
        }
    }

    TextureTraceAlphaLookup TextureAsset::GetOrExtractTraceAlpha() const
    {
        return PrepareTraceAlpha(false);
    }

    TextureTraceAlphaLookup TextureAsset::PrepareTraceAlpha(bool background) const
    {
        if (GetBytesPerPixel() != 4 || m_Mips.empty())
            return {};
        auto& cache = *m_TraceAlphaCache;
        std::lock_guard lock(cache.m_Mutex);
        if (cache.m_bReady)
            return {cache.m_Alpha, 0, cache.m_bPreparedInBackground};

        const auto& mip = m_Mips.front();
        const auto count = static_cast<std::size_t>(mip.m_Width) * mip.m_Height;
        auto alpha = Ant::MakeShared<TextureTraceAlpha>();
        alpha->m_Width = mip.m_Width;
        alpha->m_Height = mip.m_Height;
        alpha->m_Texels.resize(count);
        std::uint8_t commonBits = 0xff;
        for (std::uint32_t y = 0; y < mip.m_Height; ++y)
        {
            const auto* rgba = mip.m_Pixels.data() + static_cast<std::size_t>(y) * mip.m_RowPitchInBytes;
            auto* destination = alpha->m_Texels.data() + static_cast<std::size_t>(y) * mip.m_Width;
            for (std::uint32_t x = 0; x < mip.m_Width; ++x)
            {
                const auto value = rgba[x * 4 + 3];
                destination[x] = value;
                commonBits &= value;
            }
        }
        if (commonBits != 0xff)
            cache.m_Alpha = std::move(alpha);
        // An all-opaque texture needs only the material's base alpha and cutoff.
        cache.m_bReady = true;
        cache.m_bPreparedInBackground = background;
        return {cache.m_Alpha, count, false};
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
        const auto format = std::find(TextureFormats.begin(), TextureFormats.end(), texture.GetFormat());
        AppendUInt(output, static_cast<std::uint32_t>(format - TextureFormats.begin()));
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
        return DecodeTexture(TextureReader(content), std::move(debugName));
    }

    Ant::Result<TextureAsset, std::string> ReadAntTextureFile(std::istream& input, std::string debugName)
    {
        return DecodeTexture(TextureReader(input), std::move(debugName));
    }

    Ant::Result<TextureAsset, std::string> ReadAntTexturePreview(std::istream& input,
        std::uint32_t edge, std::size_t byteBudget, TexturePreviewSource* source)
    {
        if (!edge || !byteBudget) return TextureResult::Failure("Invalid texture preview size.");
        TexturePreviewSource info;
        auto result = DecodeTexture(TextureReader(input), {}, edge, byteBudget, &info);
        if (source && result) *source = info;
        return result;
    }
}
