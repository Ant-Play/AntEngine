#pragma once

#include <cstdint>
#include <source_location>

namespace Ant
{
    class SourceLocation final
    {
    public:
        constexpr SourceLocation() noexcept = default;

        constexpr SourceLocation(
            const char* file,
            std::uint_least32_t line,
            const char* function) noexcept
            : m_File(file)
            , m_Line(line)
            , m_Function(function)
        {
        }

        static consteval SourceLocation Current(
            const std::source_location location = std::source_location::current()) noexcept
        {
            return SourceLocation(location.file_name(), location.line(), location.function_name());
        }

        [[nodiscard]] constexpr const char* GetFile() const noexcept { return m_File; }
        [[nodiscard]] constexpr std::uint_least32_t GetLine() const noexcept { return m_Line; }
        [[nodiscard]] constexpr const char* GetFunction() const noexcept { return m_Function; }

    private:
        const char* m_File = "";
        std::uint_least32_t m_Line = 0;
        const char* m_Function = "";
    };
}
