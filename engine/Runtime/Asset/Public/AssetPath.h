#pragma once

#include "Misc/Result.h"

#include <compare>
#include <string>
#include <string_view>
#include <utility>

namespace Ant::Asset
{
    class AssetPath final
    {
    public:
        AssetPath() = default;

        [[nodiscard]] static Ant::Result<AssetPath, std::string> Parse(std::string_view text);
        [[nodiscard]] static Ant::Result<AssetPath, std::string> FromRootAndRelativePath(
            std::string rootName,
            std::string relativePath);

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] const std::string& GetRootName() const noexcept;
        [[nodiscard]] const std::string& GetRelativePath() const noexcept;
        [[nodiscard]] const std::string& ToString() const noexcept;

        friend bool operator==(const AssetPath&, const AssetPath&) noexcept = default;
        friend auto operator<=>(const AssetPath&, const AssetPath&) noexcept = default;
        friend void swap(AssetPath& left, AssetPath& right) noexcept
        {
            using std::swap;
            swap(left.m_RootName, right.m_RootName);
            swap(left.m_RelativePath, right.m_RelativePath);
            swap(left.m_Text, right.m_Text);
        }

    private:
        std::string m_RootName;
        std::string m_RelativePath;
        std::string m_Text;
    };
}
