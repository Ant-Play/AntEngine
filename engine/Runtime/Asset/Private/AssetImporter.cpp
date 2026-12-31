#include "AssetImporter.h"

#include "AntMeshLoader.h"
#include "HeightfieldAsset.h"
#include "IO/NativeIoPath.h"
#include "TextureAsset.h"
#include "Templates/SharedPtr.h"

#include <algorithm>
#include <array>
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
                auto content = request.m_AuthoritativeContent;
                mesh = LoadAntMeshBytes(content.empty() ? std::string_view{} :
                    std::string_view(reinterpret_cast<const char*>(content.data()), content.size()));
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
            loaded.m_StaticMesh = Ant::MakeShared<StaticMeshAsset>(mesh.TakeAsset());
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
            const auto publish = [&](Ant::Result<TextureAsset, std::string> texture)
            {
                if (!texture)
                    return AssetImportResult{ .m_ErrorMessage = std::move(texture.GetError()) };
                LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = AssetType::Texture;
                loaded.m_Texture = Ant::MakeShared<TextureAsset>(std::move(texture.GetValue()));
                return AssetImportResult{ .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
            };
            constexpr std::string_view native = "ANTTEX 2\n";
            if (request.m_bHasAuthoritativeContent)
            {
                const auto bytes = request.m_AuthoritativeContent;
                if (bytes.size() >= native.size())
                {
                    const std::string_view image(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                    if (image.starts_with(native)) return publish(LoadAntTexture(image, request.m_Data.m_DisplayName));
                }
            }
            else
            {
                std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
                std::array<char, native.size()> magic;
                if (input.read(magic.data(), magic.size()) && std::string_view(magic.data(), magic.size()) == native)
                    return publish(ReadAntTextureFile(input, request.m_Data.m_DisplayName));
            }
            auto content = request.ReadText();
            if (!content.HasValue())
                return AssetImportResult{ .m_ErrorMessage = std::move(content.GetError()) };
            const auto& text = content.GetValue();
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

        AssetImportResult ImportHeightfield(const AssetImportRequest& request)
        {
            std::string source;
            std::string_view bytes;
            if (request.m_bHasAuthoritativeContent)
            {
                if (!request.m_AuthoritativeContent.empty())
                    bytes = { reinterpret_cast<const char*>(request.m_AuthoritativeContent.data()),
                        request.m_AuthoritativeContent.size() };
            }
            else
            {
                auto read = ReadAssetSourceFile(Ant::Core::ToNativeIoPath(request.m_Data.m_SourceFile),
                    MaxAntHeightfieldBytes);
                if (!read)
                    return { .m_ErrorMessage = std::move(read.GetError()) };
                source = std::move(read.GetValue());
                bytes = source;
            }

            auto heightfield = LoadAntHeightfield(bytes);
            if (!heightfield)
                return { .m_ErrorMessage = std::move(heightfield.GetError()) };
            LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = AssetType::Heightfield;
            loaded.m_Heightfield = Ant::MakeShared<const HeightfieldAsset>(std::move(heightfield.GetValue()));
            return { .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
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

    Ant::Result<std::string, std::string> ReadAssetSourceFile(
        const std::filesystem::path& source, std::size_t maxBytes)
    {
        using ReadResult = Ant::Result<std::string, std::string>;
        std::ifstream input(source, std::ios::binary | std::ios::ate);
        if (!input)
        {
            return ReadResult::Failure("could not open asset file " + source.string());
        }
        const std::streamoff size = input.tellg();
        if (!std::in_range<std::size_t>(size) || !std::in_range<std::streamsize>(size) ||
            static_cast<std::size_t>(size) > maxBytes)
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
        importer.Register(AssetType::Heightfield, ".antheight", ImportHeightfield);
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
