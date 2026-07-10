#include "AssetImporter.h"

#include "AntMeshLoader.h"
#include "TextureAsset.h"
#include "Templates/SharedPtr.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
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
            AntMeshLoadResult mesh = LoadAntMesh(request.m_Data.m_SourceFile);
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
            std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
            if (!input)
            {
                return AssetImportResult{ .m_ErrorMessage = "could not open texture file" };
            }
            const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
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

    AssetImportResult AssetImporter::Import(const AssetData& data) const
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
            return found->second(AssetImportRequest{ .m_Data = data });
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
