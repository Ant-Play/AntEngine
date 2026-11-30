#pragma once

#include "AssetId.h"
#include "AssetPath.h"
#include "AssetType.h"

#include <string>
#include <string_view>
#include <utility>

namespace Ant::Asset
{
    class AssetReference final
    {
    public:
        AssetReference() = default;
        explicit AssetReference(std::string path);

        [[nodiscard]] static Ant::Result<AssetReference, std::string> Parse(std::string_view text);
        [[nodiscard]] static AssetReference FromIdAndPath(
            AssetId id,
            AssetPath path,
            AssetType typeHint = AssetType::Unknown);

        [[nodiscard]] const std::string& GetPath() const noexcept;
        [[nodiscard]] const AssetId& GetId() const noexcept;
        [[nodiscard]] const AssetPath& GetAssetPath() const noexcept;
        [[nodiscard]] AssetType GetTypeHint() const noexcept;
        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] bool IsPersistent() const noexcept;
        [[nodiscard]] std::string ToSerializedString() const;

        friend bool operator==(const AssetReference&, const AssetReference&) noexcept = default;
        friend void swap(AssetReference& left, AssetReference& right) noexcept
        {
            using std::swap;
            swap(left.m_Id, right.m_Id);
            swap(left.m_AssetPath, right.m_AssetPath);
            swap(left.m_TypeHint, right.m_TypeHint);
            swap(left.m_Path, right.m_Path);
        }

        static std::string NormalizePath(std::string_view path);

    private:
        AssetId m_Id;
        AssetPath m_AssetPath;
        AssetType m_TypeHint = AssetType::Unknown;
        std::string m_Path;
    };
}
