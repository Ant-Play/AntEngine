#include "AssetImporter.h"

#include "AntMeshLoader.h"
#include "TextureAsset.h"
#include "Templates/SharedPtr.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <exception>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Asset
{
    namespace
    {
        std::string LowerExtension(std::string extension)
        {
            std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char value)
            {
                return static_cast<char>(std::tolower(value));
            });
            return extension;
        }

        AssetImportResult ImportStaticMesh(const AssetImportRequest& request)
        {
            AntMeshLoadResult mesh;
            if (request.m_bHasAuthoritativeContent)
            {
                auto text = request.ReadText();
                std::istringstream input(std::move(text.GetValue()));
                mesh = LoadAntMesh(input);
            }
            else
            {
                mesh = LoadAntMesh(request.m_Data.m_SourceFile);
            }
            if (!mesh.IsValid())
            {
                return AssetImportResult{
                    .m_bSuccess = false,
                    .m_ErrorMessage = mesh.GetErrorMessage(),
                };
            }

            LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<StaticMeshAsset>(mesh.GetAsset());
            return AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        }

        bool ParseNamedUInt(const std::string& text, const char* name, std::uint32_t& outValue)
        {
            const std::string marker = std::string(name) + " = ";
            const std::size_t start = text.find(marker);
            if (start == std::string::npos)
            {
                return false;
            }
            std::istringstream parser(text.substr(start + marker.size()));
            parser >> outValue;
            return static_cast<bool>(parser);
        }

        bool ParsePixels(const std::string& text, std::vector<std::uint8_t>& outPixels)
        {
            const std::string marker = "PixelsRGBA8 = ";
            const std::size_t start = text.find(marker);
            if (start == std::string::npos)
            {
                return false;
            }
            std::string pixelsText = text.substr(start + marker.size());
            std::replace(pixelsText.begin(), pixelsText.end(), ',', ' ');
            std::istringstream parser(pixelsText);
            int value = 0;
            while (parser >> value)
            {
                if (value < 0 || value > 255)
                {
                    return false;
                }
                outPixels.push_back(static_cast<std::uint8_t>(value));
            }
            return !outPixels.empty();
        }

        AssetImportResult ImportTexture(const AssetImportRequest& request)
        {
            auto content = request.ReadText();
            if (!content.HasValue())
            {
                return AssetImportResult{ .m_ErrorMessage = std::move(content.GetError()) };
            }
            const std::string& text = content.GetValue();
            if (text.starts_with("ANTTEX 2\n"))
            {
                auto texture = LoadAntTexture(text, request.m_Data.m_DisplayName);
                if (!texture)
                {
                    return AssetImportResult{ .m_ErrorMessage = std::move(texture.GetError()) };
                }
                LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = AssetType::Texture;
                loaded.m_Texture = Ant::MakeShared<TextureAsset>(std::move(texture.GetValue()));
                return AssetImportResult{ .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
            }
            if (text.find("ANTTEX 1") == std::string::npos ||
                text.find("Format = R8G8B8A8Unorm") == std::string::npos)
            {
                return AssetImportResult{ .m_ErrorMessage = "unsupported .anttex format" };
            }

            std::uint32_t width = 0;
            std::uint32_t height = 0;
            std::vector<std::uint8_t> pixels;
            if (!ParseNamedUInt(text, "Width", width) ||
                !ParseNamedUInt(text, "Height", height) ||
                !ParsePixels(text, pixels))
            {
                return AssetImportResult{ .m_ErrorMessage = "malformed .anttex document" };
            }

            LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = AssetType::Texture;
            loaded.m_Texture = Ant::MakeShared<TextureAsset>(
                width,
                height,
                TexturePixelFormat::R8G8B8A8Unorm,
                width * 4,
                std::move(pixels),
                request.m_Data.m_DisplayName);
            return AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        }
    }

    Ant::Result<std::string, std::string> AssetImportRequest::ReadText() const
    {
        using ReadResult = Ant::Result<std::string, std::string>;
        if (m_bHasAuthoritativeContent)
        {
            if (m_AuthoritativeContent.empty())
            {
                return ReadResult::Success({});
            }
            return ReadResult::Success(std::string(
                reinterpret_cast<const char*>(m_AuthoritativeContent.data()),
                m_AuthoritativeContent.size()));
        }

        return ReadAssetSourceFile(m_Data.m_SourceFile);
    }

    Ant::Result<std::string, std::string> ReadAssetSourceFile(const std::filesystem::path& source)
    {
        using ReadResult = Ant::Result<std::string, std::string>;
        std::ifstream input(source, std::ios::binary | std::ios::ate);
        if (!input)
        {
            return ReadResult::Failure("could not open asset file " + source.string());
        }
        const std::streamoff size = input.tellg();
        if (!std::in_range<std::size_t>(size) || !std::in_range<std::streamsize>(size))
        {
            return ReadResult::Failure("invalid asset file size for " + source.string());
        }
        std::string text(static_cast<std::size_t>(size), '\0');
        if (!input.seekg(0) || !input.read(text.data(), static_cast<std::streamsize>(size)) ||
            input.peek() != std::char_traits<char>::eof() || input.bad())
        {
            return ReadResult::Failure("could not read complete asset file " + source.string());
        }
        return ReadResult::Success(std::move(text));
    }

    AssetImporter AssetImporter::CreateDefault()
    {
        AssetImporter importer;
        importer.Register(AssetType::StaticMesh, ".antmesh", ImportStaticMesh);
        importer.Register(AssetType::Texture, ".anttex", ImportTexture);
        return importer;
    }

    void AssetImporter::Register(AssetType type, std::string extension, AssetImportCallback callback)
    {
        if (!extension.empty() && extension.front() != '.')
        {
            extension.insert(extension.begin(), '.');
        }
        m_Callbacks[std::string(AssetTypeToString(type)) + "|" + LowerExtension(std::move(extension))] =
            std::move(callback);
    }

    AssetImportResult AssetImporter::Import(
        const AssetData& data,
        std::optional<std::span<const std::byte>> authoritativeContent) const
    {
        const std::string key = MakeKey(data.m_Type, data.m_SourceFile);
        const auto found = m_Callbacks.find(key);
        if (found == m_Callbacks.end())
        {
            return AssetImportResult{
                .m_bSuccess = false,
                .m_ErrorMessage = "missing importer for " + std::string(AssetTypeToString(data.m_Type)) +
                    " asset '" + data.m_SourceFile.string() + "'",
            };
        }
        try
        {
            if (!authoritativeContent && data.m_StagedContent)
            {
                authoritativeContent = std::as_bytes(std::span(*data.m_StagedContent));
            }
            if (data.m_bPackageEntry && !authoritativeContent)
            {
                return { .m_ErrorMessage = "package decoder requires verified payload bytes for " + data.m_Path.ToString() };
            }
            return found->second(AssetImportRequest{
                .m_Data = data,
                .m_AuthoritativeContent = authoritativeContent.value_or(std::span<const std::byte>{}),
                .m_bHasAuthoritativeContent = authoritativeContent.has_value(),
            });
        }
        catch (const std::exception& exception)
        {
            return AssetImportResult{
                .m_ErrorMessage = "importer exception for " + data.m_Path.ToString() +
                    " (expected " + std::string(AssetTypeToString(data.m_Type)) + "): " +
                    exception.what(),
            };
        }
    }

    bool AssetImporter::HasImporter(AssetType type, const std::filesystem::path& sourceFile) const
    {
        return m_Callbacks.contains(MakeKey(type, sourceFile));
    }

    std::string AssetImporter::MakeKey(AssetType type, const std::filesystem::path& sourceFile) const
    {
        return std::string(AssetTypeToString(type)) + "|" + LowerExtension(sourceFile.extension().string());
    }
}
