#include "ContentImport.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace
{
    constexpr std::string_view Usage =
        "AntImport --source <asset.gltf|asset.glb|image.png|image.jpg> --destination <directory> "
        "--asset-prefix <asset://Root/directory> [--map <mapping.json>] "
        "[--identity-seed <seed.json>] [--linear]";

    constexpr std::string_view IdentitySeedPrefix = "--identity-seed=";

#if defined(_WIN32)
    std::string Utf8(const wchar_t* argument)
    {
        const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argument, -1, nullptr,
                                             0, nullptr, nullptr);
        if (size == 0)
        {
            throw std::invalid_argument("Invalid Unicode command argument.");
        }
        std::string result(static_cast<std::size_t>(size), '\0');
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, argument, -1, result.data(), size,
                                nullptr, nullptr) != size)
        {
            throw std::invalid_argument("Invalid Unicode command argument.");
        }
        result.pop_back();
        return result;
    }
#else
    std::string Utf8(const char* argument)
    {
        return argument;
    }
#endif

    template <class Character> int Run(int argc, Character** argv)
    {
        using namespace Ant::ContentImport;
        ImportResult result;
        int exitCode = 0;
        try
        {
            ImportRequest request;
            for (int index = 1; index < argc; ++index)
            {
                const std::string flag = Utf8(argv[index]);
                if (flag == "--help" && argc == 2)
                {
                    std::cout << Usage << '\n';
                    return 0;
                }
                if (flag == "--linear" && !request.m_bLinearTexture)
                {
                    request.m_bLinearTexture = true;
                    continue;
                }
                const auto value = [&]() -> const Character* {
                    if (++index == argc || Utf8(argv[index]).starts_with("--"))
                    {
                        throw std::invalid_argument("Missing value for " + flag + ".");
                    }
                    return argv[index];
                };
                if (flag == "--source" && request.m_Source.empty())
                {
                    request.m_Source = value();
                }
                else if (flag == "--destination" && request.m_Destination.empty())
                {
                    request.m_Destination = value();
                }
                else if (flag == "--asset-prefix" && request.m_AssetPrefix.empty())
                {
                    request.m_AssetPrefix = Utf8(value());
                }
                else if (flag == "--map" && request.m_MappingFile.empty())
                {
                    request.m_MappingFile = value();
                }
                else if (flag == "--identity-seed" && request.m_IdentitySeedFile.empty())
                {
                    request.m_IdentitySeedFile = value();
                }
                else if (flag.starts_with(IdentitySeedPrefix) && request.m_IdentitySeedFile.empty())
                {
                    if (flag.size() == IdentitySeedPrefix.size())
                        throw std::invalid_argument("Missing value for --identity-seed.");
                    request.m_IdentitySeedFile = argv[index] + IdentitySeedPrefix.size();
                }
                else
                {
                    throw std::invalid_argument("Unknown or duplicate option " + flag + ".");
                }
            }
            if (request.m_Source.empty() || request.m_Destination.empty() ||
                request.m_AssetPrefix.empty())
            {
                throw std::invalid_argument(std::string(Usage));
            }
            result = Import(request);
            exitCode = result.m_bPublished ? 0 : 1;
        }
        catch (const std::exception& error)
        {
            result.m_ErrorMessage = error.what();
            exitCode = 2;
        }
        std::cout << WriteImportResult(result) << '\n';
        return exitCode;
    }
} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv)
{
    return Run(argc, argv);
}
#else
int main(int argc, char** argv)
{
    return Run(argc, argv);
}
#endif
