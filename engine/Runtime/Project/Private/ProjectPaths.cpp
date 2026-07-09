#include "ProjectPaths.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace Ant::Project
{
    namespace
    {
        std::string NormalizeComparablePath(const std::filesystem::path& path)
        {
            std::string text = NormalizeProjectPath(path).generic_string();
#if defined(_WIN32)
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char value)
            {
                return static_cast<char>(std::tolower(value));
            });
#endif
            return text;
        }
    }

    std::filesystem::path NormalizeProjectPath(const std::filesystem::path& path)
    {
        std::error_code error;
        std::filesystem::path normalized = std::filesystem::weakly_canonical(path, error);
        if (error)
        {
            normalized = std::filesystem::absolute(path, error);
            if (error)
            {
                normalized = path;
            }
            normalized = normalized.lexically_normal();
        }
        return normalized;
    }

    bool IsPathInsideDirectory(
        const std::filesystem::path& path,
        const std::filesystem::path& directory)
    {
        const std::string pathText = NormalizeComparablePath(path);
        const std::string directoryText = NormalizeComparablePath(directory);
        if (pathText == directoryText)
        {
            return true;
        }

        std::string prefix = directoryText;
        if (!prefix.empty() && prefix.back() != '/')
        {
            prefix.push_back('/');
        }
        return pathText.starts_with(prefix);
    }
}
