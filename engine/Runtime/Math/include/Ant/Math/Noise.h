#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <cstdint>
#include <type_traits>

namespace Ant::Math
{
    namespace Detail
    {
        inline int PerlinFastFloor(float value) noexcept
        {
            const int truncated = static_cast<int>(value);
            return value < static_cast<float>(truncated) ? truncated - 1 : truncated;
        }

        constexpr float PerlinFade(float value) noexcept
        {
            return value * value * value * ((value * ((value * 6.0f) - 15.0f)) + 10.0f);
        }

        constexpr std::uint32_t PerlinHash(int x, int y = 0, int z = 0) noexcept
        {
            std::uint32_t hash = 2166136261u;
            const auto mix = [&hash](int value) constexpr
            {
                hash ^= static_cast<std::uint32_t>(value);
                hash *= 16777619u;
            };

            mix(x);
            mix(y);
            mix(z);
            hash ^= hash >> 16u;
            hash *= 2246822519u;
            hash ^= hash >> 13u;
            hash *= 3266489917u;
            hash ^= hash >> 16u;
            return hash;
        }

        constexpr float PerlinGrad1(std::uint32_t hash, float x) noexcept
        {
            const float gradient = 1.0f + static_cast<float>(hash & 7u);
            return (hash & 8u) != 0u ? -gradient * x : gradient * x;
        }

        constexpr float PerlinGrad2(std::uint32_t hash, float x, float y) noexcept
        {
            switch (hash & 7u)
            {
            case 0u: return x + y;
            case 1u: return -x + y;
            case 2u: return x - y;
            case 3u: return -x - y;
            case 4u: return x;
            case 5u: return -x;
            case 6u: return y;
            default: return -y;
            }
        }

        constexpr float PerlinGrad3(std::uint32_t hash, float x, float y, float z) noexcept
        {
            const std::uint32_t h = hash & 15u;
            const float u = h < 8u ? x : y;
            const float v = h < 4u ? y : ((h == 12u || h == 14u) ? x : z);
            return (((h & 1u) != 0u) ? -u : u) + (((h & 2u) != 0u) ? -v : v);
        }
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline float PerlinNoise1D(T value) noexcept
    {
        const float x = static_cast<float>(value);
        const int ix0 = Detail::PerlinFastFloor(x);
        const int ix1 = ix0 + 1;
        const float fx0 = x - static_cast<float>(ix0);
        const float fx1 = fx0 - 1.0f;
        const float u = Detail::PerlinFade(fx0);
        const float n0 = Detail::PerlinGrad1(Detail::PerlinHash(ix0), fx0);
        const float n1 = Detail::PerlinGrad1(Detail::PerlinHash(ix1), fx1);
        return Clamp(Lerp(n0, n1, u) * 0.25f, -1.0f, 1.0f);
    }

    template <SupportedReal T>
    inline float PerlinNoise2D(const TVector2<T>& location) noexcept
    {
        const float x = static_cast<float>(location.X());
        const float y = static_cast<float>(location.Y());
        const int ix0 = Detail::PerlinFastFloor(x);
        const int iy0 = Detail::PerlinFastFloor(y);
        const int ix1 = ix0 + 1;
        const int iy1 = iy0 + 1;
        const float fx0 = x - static_cast<float>(ix0);
        const float fy0 = y - static_cast<float>(iy0);
        const float fx1 = fx0 - 1.0f;
        const float fy1 = fy0 - 1.0f;
        const float u = Detail::PerlinFade(fx0);
        const float v = Detail::PerlinFade(fy0);

        const float x0 = Lerp(
            Detail::PerlinGrad2(Detail::PerlinHash(ix0, iy0), fx0, fy0),
            Detail::PerlinGrad2(Detail::PerlinHash(ix1, iy0), fx1, fy0),
            u);
        const float x1 = Lerp(
            Detail::PerlinGrad2(Detail::PerlinHash(ix0, iy1), fx0, fy1),
            Detail::PerlinGrad2(Detail::PerlinHash(ix1, iy1), fx1, fy1),
            u);
        return Clamp(Lerp(x0, x1, v) * 0.7f, -1.0f, 1.0f);
    }

    template <SupportedReal T>
    inline float PerlinNoise3D(const TVector3<T>& location) noexcept
    {
        const float x = static_cast<float>(location.X());
        const float y = static_cast<float>(location.Y());
        const float z = static_cast<float>(location.Z());
        const int ix0 = Detail::PerlinFastFloor(x);
        const int iy0 = Detail::PerlinFastFloor(y);
        const int iz0 = Detail::PerlinFastFloor(z);
        const int ix1 = ix0 + 1;
        const int iy1 = iy0 + 1;
        const int iz1 = iz0 + 1;
        const float fx0 = x - static_cast<float>(ix0);
        const float fy0 = y - static_cast<float>(iy0);
        const float fz0 = z - static_cast<float>(iz0);
        const float fx1 = fx0 - 1.0f;
        const float fy1 = fy0 - 1.0f;
        const float fz1 = fz0 - 1.0f;
        const float u = Detail::PerlinFade(fx0);
        const float v = Detail::PerlinFade(fy0);
        const float w = Detail::PerlinFade(fz0);

        const float x00 = Lerp(
            Detail::PerlinGrad3(Detail::PerlinHash(ix0, iy0, iz0), fx0, fy0, fz0),
            Detail::PerlinGrad3(Detail::PerlinHash(ix1, iy0, iz0), fx1, fy0, fz0),
            u);
        const float x10 = Lerp(
            Detail::PerlinGrad3(Detail::PerlinHash(ix0, iy1, iz0), fx0, fy1, fz0),
            Detail::PerlinGrad3(Detail::PerlinHash(ix1, iy1, iz0), fx1, fy1, fz0),
            u);
        const float x01 = Lerp(
            Detail::PerlinGrad3(Detail::PerlinHash(ix0, iy0, iz1), fx0, fy0, fz1),
            Detail::PerlinGrad3(Detail::PerlinHash(ix1, iy0, iz1), fx1, fy0, fz1),
            u);
        const float x11 = Lerp(
            Detail::PerlinGrad3(Detail::PerlinHash(ix0, iy1, iz1), fx0, fy1, fz1),
            Detail::PerlinGrad3(Detail::PerlinHash(ix1, iy1, iz1), fx1, fy1, fz1),
            u);
        const float y0 = Lerp(x00, x10, v);
        const float y1 = Lerp(x01, x11, v);
        return Clamp(Lerp(y0, y1, w) * 0.65f, -1.0f, 1.0f);
    }
}
