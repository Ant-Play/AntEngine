#pragma once

#include <Ant/Math/Color.h>

#include <array>
#include <cstddef>
#include <string_view>

namespace Ant::Math
{
    class ColorList
    {
    public:
        struct Entry
        {
            std::string_view Name;
            Color Value;
        };

        static constexpr std::size_t InvalidColorIndex = static_cast<std::size_t>(-1);

        static bool GetColorByName(std::string_view name, Color& outColor) noexcept
        {
            const std::size_t index = GetColorIndex(name);
            if (index == InvalidColorIndex)
            {
                return false;
            }

            outColor = Colors[index].Value;
            return true;
        }

        static bool GetLinearColorByName(std::string_view name, LinearColor& outColor) noexcept
        {
            Color color;
            if (!GetColorByName(name, color))
            {
                return false;
            }

            outColor = color.ReinterpretAsLinear();
            return true;
        }

        static bool IsValidColorName(std::string_view name) noexcept
        {
            return GetColorIndex(name) != InvalidColorIndex;
        }

        static std::size_t GetColorIndex(std::string_view name) noexcept
        {
            for (std::size_t index = 0; index < Colors.size(); ++index)
            {
                if (EqualsIgnoreCase(Colors[index].Name, name))
                {
                    return index;
                }
            }

            return InvalidColorIndex;
        }

        static std::string_view GetColorNameByIndex(std::size_t index) noexcept
        {
            return index < Colors.size() ? Colors[index].Name : std::string_view();
        }

        static constexpr std::size_t GetColorsNum() noexcept
        {
            return Colors.size();
        }

    private:
        static constexpr std::array<Entry, 24> Colors = {
            Entry{ "Black", Color(0, 0, 0) },
            Entry{ "White", Color(255, 255, 255) },
            Entry{ "Transparent", Color(0, 0, 0, 0) },
            Entry{ "Red", Color(255, 0, 0) },
            Entry{ "Green", Color(0, 255, 0) },
            Entry{ "Blue", Color(0, 0, 255) },
            Entry{ "Yellow", Color(255, 255, 0) },
            Entry{ "Cyan", Color(0, 255, 255) },
            Entry{ "Magenta", Color(255, 0, 255) },
            Entry{ "Orange", Color(243, 156, 18) },
            Entry{ "Purple", Color(169, 7, 228) },
            Entry{ "Turquoise", Color(26, 188, 156) },
            Entry{ "Silver", Color(189, 195, 199) },
            Entry{ "Emerald", Color(46, 204, 113) },
            Entry{ "PeterRiver", Color(52, 152, 219) },
            Entry{ "SunFlower", Color(241, 196, 15) },
            Entry{ "Alizarin", Color(231, 76, 60) },
            Entry{ "Clouds", Color(236, 240, 241) },
            Entry{ "Concrete", Color(149, 165, 166) },
            Entry{ "CornflowerBlue", Color(100, 149, 237) },
            Entry{ "Gray", Color(128, 128, 128) },
            Entry{ "Grey", Color(128, 128, 128) },
            Entry{ "Pink", Color(255, 192, 203) },
            Entry{ "Brown", Color(165, 42, 42) },
        };

        static constexpr char ToLowerAscii(char value) noexcept
        {
            return (value >= 'A' && value <= 'Z') ? static_cast<char>(value - 'A' + 'a') : value;
        }

        static constexpr bool EqualsIgnoreCase(std::string_view left, std::string_view right) noexcept
        {
            if (left.size() != right.size())
            {
                return false;
            }

            for (std::size_t index = 0; index < left.size(); ++index)
            {
                if (ToLowerAscii(left[index]) != ToLowerAscii(right[index]))
                {
                    return false;
                }
            }

            return true;
        }
    };
}
