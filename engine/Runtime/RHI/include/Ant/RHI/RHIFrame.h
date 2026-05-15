#pragma once

#include <cstdint>

namespace Ant::RHI
{
    enum class Format
    {
        Unknown,
        B8G8R8A8Unorm,
        R8G8B8A8Unorm,
        D24UnormS8Uint
    };

    struct FormatInfo
    {
        std::uint32_t m_BytesPerPixel = 0;
        bool m_bIsDepthStencil = false;
    };

    constexpr FormatInfo GetFormatInfo(Format format) noexcept
    {
        switch (format)
        {
        case Format::B8G8R8A8Unorm:
        case Format::R8G8B8A8Unorm:
            return FormatInfo{4, false};
        case Format::D24UnormS8Uint:
            return FormatInfo{4, true};
        default:
            return FormatInfo{};
        }
    }

    struct ClearColor
    {
        constexpr ClearColor() noexcept = default;
        constexpr ClearColor(float r, float g, float b, float a) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        float m_R = 0.0f;
        float m_G = 0.0f;
        float m_B = 0.0f;
        float m_A = 1.0f;
    };

    struct ViewportDesc
    {
        constexpr ViewportDesc() noexcept = default;
        constexpr ViewportDesc(float width, float height) noexcept
            : m_Width(width)
            , m_Height(height)
        {
        }

        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        float m_MinDepth = 0.0f;
        float m_MaxDepth = 1.0f;
    };

    struct FrameStatistics
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
    };
}
