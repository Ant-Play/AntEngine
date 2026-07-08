#include "Misc/Guid.h"

#include <array>
#include <charconv>
#include <iomanip>
#include <random>
#include <sstream>

namespace Ant
{
    namespace
    {
        bool IsHexDigit(char value) noexcept
        {
            return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f') ||
                   (value >= 'A' && value <= 'F');
        }

        std::uint32_t ParseHex32(std::string_view text)
        {
            std::uint32_t value = 0;
            for (const char digit : text)
            {
                value <<= 4u;
                if (digit >= '0' && digit <= '9')
                {
                    value |= static_cast<std::uint32_t>(digit - '0');
                }
                else if (digit >= 'a' && digit <= 'f')
                {
                    value |= static_cast<std::uint32_t>(digit - 'a' + 10);
                }
                else
                {
                    value |= static_cast<std::uint32_t>(digit - 'A' + 10);
                }
            }
            return value;
        }

        std::string ToFixedHex(std::uint32_t value, int width)
        {
            std::ostringstream output;
            output << std::hex << std::nouppercase << std::setfill('0') << std::setw(width)
                   << value;
            return output.str();
        }
    }

    Guid Guid::NewGuid()
    {
        std::random_device randomDevice;
        std::mt19937_64 generator(randomDevice());
        std::uniform_int_distribution<std::uint32_t> distribution;

        Guid guid;
        do
        {
            guid.m_A = distribution(generator);
            guid.m_B = distribution(generator);
            guid.m_C = distribution(generator);
            guid.m_D = distribution(generator);
        } while (guid.IsZero());

        return guid;
    }

    Result<Guid, std::string> Guid::Parse(std::string_view text)
    {
        if (text.size() != 36 || text[8] != '-' || text[13] != '-' || text[18] != '-' ||
            text[23] != '-')
        {
            return Failure<Guid, std::string>("invalid guid text");
        }

        std::array<char, 32> compact{};
        std::size_t writeIndex = 0;
        for (const char character : text)
        {
            if (character == '-')
            {
                continue;
            }

            if (!IsHexDigit(character))
            {
                return Failure<Guid, std::string>("invalid guid hex digit");
            }

            compact[writeIndex++] = character;
        }

        if (writeIndex != compact.size())
        {
            return Failure<Guid, std::string>("invalid guid text");
        }

        Guid guid;
        guid.m_A = ParseHex32(std::string_view(compact.data(), 8));
        guid.m_B = ParseHex32(std::string_view(compact.data() + 8, 8));
        guid.m_C = ParseHex32(std::string_view(compact.data() + 16, 8));
        guid.m_D = ParseHex32(std::string_view(compact.data() + 24, 8));
        return Success<Guid, std::string>(guid);
    }

    std::string Guid::ToString() const
    {
        std::string output;
        output.reserve(36);
        output += ToFixedHex(m_A, 8);
        output += '-';
        output += ToFixedHex((m_B >> 16u) & 0xffffu, 4);
        output += '-';
        output += ToFixedHex(m_B & 0xffffu, 4);
        output += '-';
        output += ToFixedHex((m_C >> 16u) & 0xffffu, 4);
        output += '-';
        output += ToFixedHex(m_C & 0xffffu, 4);
        output += ToFixedHex(m_D, 8);
        return output;
    }
}
