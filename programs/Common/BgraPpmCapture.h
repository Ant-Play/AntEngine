#pragma once

#include "D3D12RHI.h"
#include "IO/NativeIoPath.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace Ant::Program
{
    struct PpmCaptureStats
    {
        std::uint64_t m_PixelsDifferentFromFirst = 0;
    };

    inline PpmCaptureStats WriteBgra8Ppm(const std::filesystem::path& path, const D3D12::D3D12TextureReadback& image)
    {
        if (image.m_Width == 0 || image.m_Height == 0 || image.m_Width > image.m_RowPitchInBytes / 4 ||
            image.m_RowPitchInBytes > image.m_Pixels.size() / image.m_Height)
        {
            throw std::runtime_error("invalid BGRA8 data for D3D12 frame capture");
        }

        std::ofstream file(Core::ToNativeIoPath(path), std::ios::binary);
        file << "P6\n" << image.m_Width << ' ' << image.m_Height << "\n255\n";
        PpmCaptureStats stats;
        const auto* first = image.m_Pixels.data();
        std::vector<char> row(static_cast<std::size_t>(image.m_Width) * 3);
        for (std::uint32_t y = 0; y < image.m_Height; ++y)
        {
            const auto* pixel = first + static_cast<std::size_t>(y) * image.m_RowPitchInBytes;
            for (std::uint32_t x = 0; x < image.m_Width; ++x, pixel += 4)
            {
                const auto offset = static_cast<std::size_t>(x) * 3;
                row[offset] = static_cast<char>(pixel[2]);
                row[offset + 1] = static_cast<char>(pixel[1]);
                row[offset + 2] = static_cast<char>(pixel[0]);
                stats.m_PixelsDifferentFromFirst += pixel[0] != first[0] || pixel[1] != first[1] || pixel[2] != first[2];
            }
            file.write(row.data(), static_cast<std::streamsize>(row.size()));
        }
        file.close();
        if (!file) throw std::runtime_error("could not write requested D3D12 frame capture");
        return stats;
    }
}
