#include "AssetReference.h"

#include <utility>

namespace Ant::Asset
{
    AssetReference::AssetReference(std::string path)
        : m_Path(NormalizePath(path))
    {
    }

    const std::string& AssetReference::GetPath() const noexcept
    {
        return m_Path;
    }

    bool AssetReference::IsValid() const noexcept
    {
        return !m_Path.empty();
    }

    std::string AssetReference::NormalizePath(std::string_view path)
    {
        std::string normalized;
        normalized.reserve(path.size());

        char previousOutput = '\0';
        for (const char character : path)
        {
            char output = character == '\\' ? '/' : character;
            if (output == '/' && previousOutput == '/' && normalized.size() >= 2 && normalized[normalized.size() - 2] != ':')
            {
                continue;
            }

            normalized.push_back(output);
            previousOutput = output;
        }

        return normalized;
    }
}
