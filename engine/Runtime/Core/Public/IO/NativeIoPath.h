#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Ant::Core
{
    // Use this at an OS I/O boundary. Keep the ordinary path for comparisons,
    // diagnostics and serialization.
    [[nodiscard]] inline std::filesystem::path ToNativeIoPath(const std::filesystem::path& path)
    {
#if defined(_WIN32)
        if (path.empty())
        {
            return path;
        }

        namespace fs = std::filesystem;
        fs::path full;
        if (path.is_absolute())
        {
            full = path;
        }
        else if (!path.has_root_path())
        {
            full = fs::current_path() / path;
        }
        else
        {
            full = fs::absolute(path);
        }
        full = full.lexically_normal().make_preferred();

        constexpr std::wstring_view Extended = LR"(\\?\)";
        constexpr std::wstring_view ExtendedUnc = LR"(\\?\UNC\)";
        constexpr std::wstring_view Network = LR"(\\)";
        const auto& native = full.native();
        if (native.starts_with(Extended) || native.starts_with(LR"(\\.\)"))
        {
            return full;
        }
        if (native.starts_with(Network))
        {
            return fs::path(std::wstring(ExtendedUnc) + native.substr(Network.size()));
        }
        return fs::path(std::wstring(Extended) + native);
#else
        return path;
#endif
    }
}
