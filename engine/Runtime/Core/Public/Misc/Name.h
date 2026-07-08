#pragma once

#include <cstdint>
#include <string_view>

namespace Ant
{
    class Name final
    {
    public:
        Name() = default;
        explicit Name(std::string_view text);

        [[nodiscard]] bool IsNone() const noexcept { return m_Id == 0; }
        [[nodiscard]] std::uint32_t GetId() const noexcept { return m_Id; }
        [[nodiscard]] std::string_view ToString() const noexcept;

        friend bool operator==(const Name&, const Name&) noexcept = default;

    private:
        std::uint32_t m_Id = 0;
    };
}
