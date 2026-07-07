#pragma once

#include <string>
#include <string_view>

namespace Ant::Asset
{
    class AssetReference final
    {
    public:
        AssetReference() = default;
        explicit AssetReference(std::string path);

        [[nodiscard]] const std::string& GetPath() const noexcept;
        [[nodiscard]] bool IsValid() const noexcept;

        friend bool operator==(const AssetReference&, const AssetReference&) noexcept = default;

        static std::string NormalizePath(std::string_view path);

    private:
        std::string m_Path;
    };
}
