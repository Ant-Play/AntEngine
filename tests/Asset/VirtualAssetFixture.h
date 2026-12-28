#pragma once

#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <cmath>

namespace Ant::Tests
{
    inline Asset::StaticMeshAsset VirtualGrid(std::uint32_t cells = 16)
    {
        const auto row = cells + 1;
        std::vector<Asset::StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        for (std::uint32_t y = 0; y <= cells; ++y)
            for (std::uint32_t x = 0; x <= cells; ++x)
            {
                const double u = static_cast<double>(x) / cells;
                const double v = static_cast<double>(y) / cells;
                const double z = 0.025 * std::sin(u * 16) * std::sin(v * 16);
                vertices.push_back({{2 * u - 1, 2 * v - 1, z}, {u, 1 - v},
                    {0, 0, -1}, {1, 0, 0, 1}});
            }
        for (std::uint32_t y = 0; y < cells; ++y)
            for (std::uint32_t x = 0; x < cells; ++x)
            {
                const auto a = y * row + x;
                indices.insert(indices.end(), {a, a + row, a + row + 1, a, a + row + 1, a + 1});
            }
        return {std::move(vertices), std::move(indices)};
    }

    inline Asset::TextureMip PatternMip(std::uint32_t width, std::uint32_t height,
        std::uint8_t firstChannel, std::uint8_t lastChannel)
    {
        Asset::TextureMip mip{width, height, width * 4, std::vector<std::uint8_t>(width * height * 4)};
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t x = 0; x < width; ++x)
            {
                const auto address = 4 * (y * width + x);
                mip.m_Pixels[address] = firstChannel - static_cast<std::uint8_t>(x % 31);
                mip.m_Pixels[address + 1] = static_cast<std::uint8_t>(y % 97);
                mip.m_Pixels[address + 2] = lastChannel;
                mip.m_Pixels[address + 3] = 255;
            }
        return mip;
    }
}
