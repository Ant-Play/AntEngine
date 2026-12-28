#include "ImportInternals.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#endif

namespace Ant::ContentImport::Detail
{
    TextureMip DecodeSourceImage(std::string_view bytes, std::string_view mime)
    {
        const bool isPng = bytes.starts_with("\x89PNG\r\n\x1a\n");
        const bool isJpeg = bytes.starts_with("\xff\xd8\xff");
        if ((!isPng && !isJpeg) || (!mime.empty() && mime != (isPng ? "image/png" : "image/jpeg")))
        {
            Fail("Image signature must match its PNG or JPEG media type.");
        }
#if defined(_WIN32)
        if (bytes.size() > std::numeric_limits<DWORD>::max())
        {
            Fail("Image exceeds decoder size limits.");
        }
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
        {
            Fail("Could not initialize COM for image decoding.");
        }
        struct Apartment final
        {
            bool m_bUninitialize;
            ~Apartment()
            {
                if (m_bUninitialize)
                    CoUninitialize();
            }
        } scope{SUCCEEDED(apartment)};

        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        const auto require = [&](HRESULT result, const char* operation) {
            if (FAILED(result))
                Fail(std::format("WIC {} {} failed (HRESULT 0x{:08X}).", isPng ? "PNG" : "JPEG",
                                 operation, static_cast<std::uint32_t>(result)));
        };
        require(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(factory.GetAddressOf())), "factory");
        require(factory->CreateStream(stream.GetAddressOf()), "stream");
        require(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())),
                                             static_cast<DWORD>(bytes.size())), "memory source");
        // Signature and declared media type have already been checked. Pick the built-in
        // codec directly instead of probing installed third-party codecs for each image.
        require(CoCreateInstance(isPng ? CLSID_WICPngDecoder : CLSID_WICJpegDecoder, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(decoder.GetAddressOf())), "codec");
        require(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand), "decode");
        require(decoder->GetFrame(0, frame.GetAddressOf()), "frame");
        require(factory->CreateFormatConverter(converter.GetAddressOf()), "converter");
        require(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                      nullptr, 0, WICBitmapPaletteTypeCustom), "RGBA conversion");
        TextureMip image;
        if (FAILED(converter->GetSize(&image.m_Width, &image.m_Height)) || image.m_Width == 0 ||
            image.m_Height == 0 || image.m_Width > 8192 || image.m_Height > 8192)
        {
            Fail("Image dimensions must be between 1 and 8192.");
        }
        image.m_RowPitchInBytes = image.m_Width * 4;
        image.m_Pixels.resize(static_cast<std::size_t>(image.m_RowPitchInBytes) * image.m_Height);
        if (FAILED(converter->CopyPixels(nullptr, image.m_RowPitchInBytes,
                                         static_cast<UINT>(image.m_Pixels.size()),
                                         image.m_Pixels.data())))
        {
            Fail("Could not read RGBA pixels from image.");
        }
        return image;
#else
        Fail("Source image decoding requires Windows Imaging Component.");
#endif
    }

    namespace
    {
        double DecodeColor(double value)
        {
            return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
        }

        double EncodeColor(double value)
        {
            return value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
        }

        TextureMip Downsample(const TextureMip& source, bool bSrgb, bool alphaWeighted)
        {
            static const auto linear = [] {
                std::array<double, 256> lut{};
                for (std::size_t i = 0; i < lut.size(); ++i) lut[i] = DecodeColor(i / 255.0);
                return lut;
            }();
            TextureMip target;
            target.m_Width = std::max(1u, source.m_Width / 2);
            target.m_Height = std::max(1u, source.m_Height / 2);
            target.m_RowPitchInBytes = target.m_Width * 4;
            target.m_Pixels.resize(static_cast<std::size_t>(target.m_RowPitchInBytes) *
                                   target.m_Height);
            for (std::uint32_t y = 0; y < target.m_Height; ++y)
            {
                const auto firstY = y * source.m_Height / target.m_Height;
                const auto lastY = (y + 1) * source.m_Height / target.m_Height;
                for (std::uint32_t x = 0; x < target.m_Width; ++x)
                {
                    const auto firstX = x * source.m_Width / target.m_Width;
                    const auto lastX = (x + 1) * source.m_Width / target.m_Width;
                    double sums[4]{};
                    for (auto sourceY = firstY; sourceY < lastY; ++sourceY)
                    {
                        for (auto sourceX = firstX; sourceX < lastX; ++sourceX)
                        {
                            const std::size_t offset =
                                static_cast<std::size_t>(sourceY) * source.m_RowPitchInBytes +
                                sourceX * 4;
                            const double opacity = source.m_Pixels[offset + 3] / 255.0;
                            for (std::size_t c = 0; c < 3; ++c)
                            {
                                const auto channel = source.m_Pixels[offset + c];
                                const double value = bSrgb ? linear[channel] : channel / 255.0;
                                sums[c] += alphaWeighted ? value * opacity : value;
                            }
                            sums[3] += opacity;
                        }
                    }
                    const std::size_t offset =
                        static_cast<std::size_t>(y) * target.m_RowPitchInBytes + x * 4;
                    const double count = (lastX - firstX) * (lastY - firstY);
                    for (std::size_t c = 0; c < 4; ++c)
                    {
                        const double weight = alphaWeighted && c < 3 ? sums[3] : count;
                        const double average = weight > 0 ? sums[c] / weight : 0.0;
                        const double value = bSrgb && c < 3 ? EncodeColor(average) : average;
                        target.m_Pixels[offset + c] = static_cast<std::uint8_t>(
                            std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
                    }
                }
            }
            return target;
        }

        std::array<std::int64_t, 257> PassingTexels(const TextureMip& mip)
        {
            std::array<std::int64_t, 257> counts{};
            for (std::size_t i = 3; i < mip.m_Pixels.size(); i += 4) ++counts[mip.m_Pixels[i]];
            for (int i = 254; i >= 0; --i) counts[i] += counts[i + 1];
            return counts;
        }

        void PreserveCoverage(TextureMip& mip, int threshold, double fraction)
        {
            const auto passing = PassingTexels(mip);
            const auto wanted = std::llround(fraction * static_cast<double>(passing[0]));
            int best = threshold;
            for (int candidate = 1; candidate <= 256; ++candidate)
            {
                const auto difference = std::abs(passing[candidate] - wanted);
                const auto previous = std::abs(passing[best] - wanted);
                if (difference < previous || (difference == previous &&
                    std::abs(candidate - threshold) < std::abs(best - threshold))) best = candidate;
            }
            if (best != threshold)
                for (std::size_t i = 3; i < mip.m_Pixels.size(); i += 4)
                    mip.m_Pixels[i] = static_cast<std::uint8_t>(std::min(255, mip.m_Pixels[i] * threshold / best));
        }
    } // namespace

    TextureAsset BuildTexture(TextureMip base, TexturePixelFormat format, std::optional<float> coverageCutoff)
    {
        const bool masked = coverageCutoff && *coverageCutoff > 0 && *coverageCutoff <= 1;
        const int threshold = masked ? static_cast<int>(std::ceil(static_cast<double>(*coverageCutoff) * 255)) : 0;
        const double coverage = masked ? static_cast<double>(PassingTexels(base)[threshold]) /
            (static_cast<double>(base.m_Width) * base.m_Height) : 0.0;
        std::vector<TextureMip> levels;
        levels.push_back(std::move(base));
        while (levels.back().m_Width > 1 || levels.back().m_Height > 1)
        {
            auto next = Downsample(levels.back(), format == TexturePixelFormat::R8G8B8A8Srgb, masked);
            // Filter the original alpha distribution before compensating the preceding level.
            if (masked && levels.size() > 1) PreserveCoverage(levels.back(), threshold, coverage);
            levels.push_back(std::move(next));
        }
        if (masked && levels.size() > 1) PreserveCoverage(levels.back(), threshold, coverage);
        return TextureAsset(format, std::move(levels));
    }
} // namespace Ant::ContentImport::Detail
