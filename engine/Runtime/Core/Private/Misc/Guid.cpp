#include "Misc/Guid.h"

#include <array>
#include <charconv>
#include <iomanip>
#include <sstream>
#include <stdexcept>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <random>
#endif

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
        std::array<std::uint32_t, 4> words{};
#if defined(_WIN32)
        const NTSTATUS status = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(words.data()),
            static_cast<ULONG>(sizeof(words)), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        if (!BCRYPT_SUCCESS(status)) throw std::runtime_error("system random source failed to generate a GUID");
#else
        thread_local std::random_device entropy;
        std::uniform_int_distribution<std::uint32_t> sample;
        for (auto& word : words) word = sample(entropy);
#endif
        // Preserve all 122 random bits outside the UUID version and variant fields.
        return {words[0], (words[1] & 0xffff0fffu) | 0x00004000u,
            (words[2] & 0x3fffffffu) | 0x80000000u, words[3]};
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
