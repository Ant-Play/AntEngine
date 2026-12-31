#pragma once

#include "TextureAsset.h"
#include <array>
#include <cstdint>
#include <optional>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    // Values in the source encoding. Display exposure and channel masks
    // must never change measurements or histogram bins.
    struct PixelProbe
    {
        std::uint32_t x=0,y=0;
        std::array<float,4> values{};
    };

    struct PixelDistribution
    {
        static constexpr unsigned Bins=96;
        std::array<std::array<unsigned,Bins>,4> histogram{};
        std::array<float,4> low{},high{};
        std::uint32_t samples=0;
        void Measure(const Asset::TextureMip& mip,unsigned stride);
    };

    [[nodiscard]] PixelProbe ReadPixel(const Asset::TextureMip& mip,unsigned stride,unsigned x,unsigned y);

#if defined(_WIN32)
    struct EditorTextureInspector final
    {
        int level=0,channel=0;
        ImVec2 pan{};
        bool alpha=false,grid=true,native=false;
        int measured=-1;
        unsigned probeX=0,probeY=0;
        bool pinned=false;
        PixelDistribution distribution;
        float magnification=1;
        void SetLevel(int next);
        void Toolbar(bool keys,bool compact);
        void Inspect(const Asset::TextureAsset& texture,float& exposure);
        void Crosshair(const Asset::TextureAsset& texture,ImVec2 origin,ImVec2 size,bool hover);
    };
#endif
}
