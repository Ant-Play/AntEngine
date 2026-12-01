#include "ImportInternals.h"

#include <algorithm>
#include <cmath>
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
    TextureMip DecodePng(std::string_view bytes)
    {
        if (!bytes.starts_with("\x89PNG\r\n\x1a\n"))
        {
            Fail("Expected PNG image bytes.");
        }
#if defined(_WIN32)
        if (bytes.size() > std::numeric_limits<DWORD>::max())
        {
            Fail("PNG input exceeds decoder size limits.");
        }
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE)
        {
            Fail("Could not initialize COM for PNG decoding.");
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
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(factory.GetAddressOf()))) ||
            FAILED(factory->CreateStream(stream.GetAddressOf())) ||
            FAILED(stream->InitializeFromMemory(
                reinterpret_cast<BYTE*>(const_cast<char*>(bytes.data())),
                static_cast<DWORD>(bytes.size()))) ||
            FAILED(factory->CreateDecoderFromStream(stream.Get(), &GUID_VendorMicrosoft,
                                                    WICDecodeMetadataCacheOnLoad,
                                                    decoder.GetAddressOf())) ||
            FAILED(decoder->GetFrame(0, frame.GetAddressOf())) ||
            FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                         WICBitmapDitherTypeNone, nullptr, 0,
                                         WICBitmapPaletteTypeCustom)))
        {
            Fail("Could not decode PNG through Windows Imaging Component.");
        }
        TextureMip image;
        if (FAILED(converter->GetSize(&image.m_Width, &image.m_Height)) || image.m_Width == 0 ||
            image.m_Height == 0 || image.m_Width > 8192 || image.m_Height > 8192)
        {
            Fail("PNG dimensions must be between 1 and 8192.");
        }
        image.m_RowPitchInBytes = image.m_Width * 4;
        image.m_Pixels.resize(static_cast<std::size_t>(image.m_RowPitchInBytes) * image.m_Height);
        if (FAILED(converter->CopyPixels(nullptr, image.m_RowPitchInBytes,
                                         static_cast<UINT>(image.m_Pixels.size()),
                                         image.m_Pixels.data())))
        {
            Fail("Could not read RGBA pixels from PNG.");
        }
        return image;
#else
        Fail("PNG source decoding requires Windows Imaging Component.");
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

        TextureMip Downsample(const TextureMip& source, bool bSrgb)
        {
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
                            for (std::size_t c = 0; c < 4; ++c)
                            {
                                const double value = source.m_Pixels[offset + c] / 255.0;
                                sums[c] += bSrgb && c < 3 ? DecodeColor(value) : value;
                            }
                        }
                    }
                    const std::size_t offset =
                        static_cast<std::size_t>(y) * target.m_RowPitchInBytes + x * 4;
                    const double count = (lastX - firstX) * (lastY - firstY);
                    for (std::size_t c = 0; c < 4; ++c)
                    {
                        const double average = sums[c] / count;
                        const double value = bSrgb && c < 3 ? EncodeColor(average) : average;
                        target.m_Pixels[offset + c] = static_cast<std::uint8_t>(
                            std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
                    }
                }
            }
            return target;
        }
    } // namespace

    TextureAsset BuildTexture(TextureMip base, TexturePixelFormat format)
    {
        std::vector<TextureMip> levels;
        levels.push_back(std::move(base));
        while (levels.back().m_Width > 1 || levels.back().m_Height > 1)
        {
            levels.push_back(Downsample(levels.back(), format == TexturePixelFormat::R8G8B8A8Srgb));
        }
        return TextureAsset(format, std::move(levels));
    }
} // namespace Ant::ContentImport::Detail
