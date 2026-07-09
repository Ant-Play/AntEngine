#include "AssetPath.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace Ant::Asset
{
    namespace
    {
        constexpr std::string_view Scheme = "asset://";

        std::string NormalizeSlashes(std::string_view text)
        {
            std::string normalized(text);
            std::replace(normalized.begin(), normalized.end(), '\\', '/');
            return normalized;
        }

        bool HasUnsafeSegment(std::string_view text)
        {
            std::size_t segmentBegin = 0;
            while (segmentBegin <= text.size())
            {
                const std::size_t segmentEnd = text.find('/', segmentBegin);
                const std::string_view segment =
                    segmentEnd == std::string_view::npos
                    ? text.substr(segmentBegin)
                    : text.substr(segmentBegin, segmentEnd - segmentBegin);

                if (segment.empty() || segment == "." || segment == ".." ||
                    segment.find(':') != std::string_view::npos)
                {
                    return true;
                }

                if (segmentEnd == std::string_view::npos)
                {
                    break;
                }
                segmentBegin = segmentEnd + 1;
            }
            return false;
        }
    }

    Ant::Result<AssetPath, std::string> AssetPath::Parse(std::string_view text)
    {
        std::string normalized = NormalizeSlashes(text);
        if (!normalized.starts_with(Scheme))
        {
            return Ant::Failure<AssetPath, std::string>("asset path must start with asset://");
        }

        const std::string body = normalized.substr(Scheme.size());
        const std::size_t rootEnd = body.find('/');
        if (rootEnd == std::string::npos)
        {
            return Ant::Failure<AssetPath, std::string>("asset path must include root and relative path");
        }

        std::string rootName = body.substr(0, rootEnd);
        std::string relativePath = body.substr(rootEnd + 1);
        return FromRootAndRelativePath(std::move(rootName), std::move(relativePath));
    }

    Ant::Result<AssetPath, std::string> AssetPath::FromRootAndRelativePath(
        std::string rootName,
        std::string relativePath)
    {
        rootName = NormalizeSlashes(rootName);
        relativePath = NormalizeSlashes(relativePath);

        if (rootName.empty())
        {
            return Ant::Failure<AssetPath, std::string>("asset path root cannot be empty");
        }
        if (relativePath.empty())
        {
            return Ant::Failure<AssetPath, std::string>("asset path relative path cannot be empty");
        }
        if (rootName.find('/') != std::string::npos || rootName.find(':') != std::string::npos)
        {
            return Ant::Failure<AssetPath, std::string>("asset path root is invalid");
        }
        if (relativePath.find("//") != std::string::npos || HasUnsafeSegment(relativePath))
        {
            return Ant::Failure<AssetPath, std::string>("asset path relative path is invalid");
        }

        AssetPath path;
        path.m_RootName = std::move(rootName);
        path.m_RelativePath = std::move(relativePath);
        path.m_Text = std::string(Scheme) + path.m_RootName + "/" + path.m_RelativePath;
        return Ant::Success<AssetPath, std::string>(std::move(path));
    }

    bool AssetPath::IsValid() const noexcept
    {
        return !m_RootName.empty() && !m_RelativePath.empty();
    }

    const std::string& AssetPath::GetRootName() const noexcept
    {
        return m_RootName;
    }

    const std::string& AssetPath::GetRelativePath() const noexcept
    {
        return m_RelativePath;
    }

    const std::string& AssetPath::ToString() const noexcept
    {
        return m_Text;
    }
}
