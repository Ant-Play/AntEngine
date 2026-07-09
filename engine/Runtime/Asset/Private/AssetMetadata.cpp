#include "AssetMetadata.h"

#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>

namespace Ant::Asset
{
    namespace
    {
        bool LooksLikeJsonObject(const std::string& text)
        {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            const std::size_t last = text.find_last_not_of(" \t\r\n");
            return first != std::string::npos && text[first] == '{' && text[last] == '}';
        }

        bool ExtractString(const std::string& text, const char* name, std::string& outValue)
        {
            const std::regex pattern(std::string("\"") + name + R"REGEX("\s*:\s*"([^"]*)")REGEX");
            std::smatch match;
            if (!std::regex_search(text, match, pattern))
            {
                return false;
            }
            outValue = match[1].str();
            return true;
        }

        bool ExtractInt(const std::string& text, const char* name, int& outValue)
        {
            const std::regex pattern(std::string("\"") + name + R"("\s*:\s*([0-9]+))");
            std::smatch match;
            if (!std::regex_search(text, match, pattern))
            {
                return false;
            }
            outValue = std::stoi(match[1].str());
            return true;
        }

        std::map<std::string, std::string> ExtractTags(const std::string& text)
        {
            std::map<std::string, std::string> tags;
            const std::regex tagsPattern(R"("Tags"\s*:\s*\{([^}]*)\})");
            std::smatch tagsMatch;
            if (!std::regex_search(text, tagsMatch, tagsPattern))
            {
                return tags;
            }

            const std::string body = tagsMatch[1].str();
            const std::regex pairPattern(R"REGEX("([^"]+)"\s*:\s*"([^"]*)")REGEX");
            for (std::sregex_iterator it(body.begin(), body.end(), pairPattern), end; it != end; ++it)
            {
                tags[(*it)[1].str()] = (*it)[2].str();
            }
            return tags;
        }

        std::vector<AssetReference> ExtractDependencies(const std::string& text)
        {
            std::vector<AssetReference> dependencies;
            const std::regex depsPattern(R"("Dependencies"\s*:\s*\[([\s\S]*)\])");
            std::smatch depsMatch;
            if (!std::regex_search(text, depsMatch, depsPattern))
            {
                return dependencies;
            }

            const std::string body = depsMatch[1].str();
            const std::regex objectPattern(R"(\{([^}]*)\})");
            for (std::sregex_iterator it(body.begin(), body.end(), objectPattern), end; it != end; ++it)
            {
                const std::string objectText = (*it)[1].str();
                std::string idText;
                std::string pathText;
                std::string typeText;
                if (!ExtractString(objectText, "Path", pathText))
                {
                    continue;
                }

                AssetReference reference(pathText);
                if (ExtractString(objectText, "Id", idText) && ExtractString(objectText, "Type", typeText))
                {
                    Ant::Result<AssetId, std::string> id = AssetId::Parse(idText);
                    Ant::Result<AssetPath, std::string> path = AssetPath::Parse(pathText);
                    Ant::Result<AssetType, std::string> type = ParseAssetType(typeText);
                    if (id.HasValue() && path.HasValue() && type.HasValue())
                    {
                        reference = AssetReference::FromIdAndPath(id.GetValue(), path.GetValue(), type.GetValue());
                    }
                }
                dependencies.push_back(std::move(reference));
            }
            return dependencies;
        }
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            return AssetMetadataLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = "could not open metadata file '" + path.string() + "'",
            };
        }

        return LoadFromText(
            std::string{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() },
            path.string());
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromText(
        const std::string& text,
        const std::string& sourceName)
    {
        if (!LooksLikeJsonObject(text))
        {
            return AssetMetadataLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = "malformed metadata json" + (sourceName.empty() ? std::string() : " in " + sourceName),
            };
        }

        AssetMetadata metadata;
        if (!ExtractInt(text, "FileVersion", metadata.m_FileVersion) || metadata.m_FileVersion != 1)
        {
            return AssetMetadataLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = "unsupported metadata FileVersion",
            };
        }

        std::string idText;
        if (!ExtractString(text, "Id", idText))
        {
            return AssetMetadataLoadResult{ .m_bSuccess = false, .m_ErrorMessage = "missing metadata Id" };
        }
        Ant::Result<AssetId, std::string> id = AssetId::Parse(idText);
        if (!id.HasValue())
        {
            return AssetMetadataLoadResult{ .m_bSuccess = false, .m_ErrorMessage = id.GetError() };
        }
        metadata.m_Id = id.GetValue();

        std::string typeText;
        if (!ExtractString(text, "Type", typeText))
        {
            return AssetMetadataLoadResult{ .m_bSuccess = false, .m_ErrorMessage = "missing metadata Type" };
        }
        Ant::Result<AssetType, std::string> type = ParseAssetType(typeText);
        if (!type.HasValue())
        {
            return AssetMetadataLoadResult{ .m_bSuccess = false, .m_ErrorMessage = type.GetError() };
        }
        metadata.m_Type = type.GetValue();
        metadata.m_Tags = ExtractTags(text);
        metadata.m_Dependencies = ExtractDependencies(text);

        return AssetMetadataLoadResult{
            .m_Metadata = std::move(metadata),
            .m_bSuccess = true,
        };
    }

    std::string AssetMetadataSerializer::SaveToText(const AssetMetadata& metadata)
    {
        std::ostringstream output;
        output << "{\n";
        output << "  \"FileVersion\": " << metadata.m_FileVersion << ",\n";
        output << "  \"Id\": \"" << metadata.m_Id.ToString() << "\",\n";
        output << "  \"Type\": \"" << AssetTypeToString(metadata.m_Type) << "\",\n";
        output << "  \"Tags\": {";
        bool bFirstTag = true;
        for (const auto& [key, value] : metadata.m_Tags)
        {
            output << (bFirstTag ? " " : ", ") << "\"" << key << "\": \"" << value << "\"";
            bFirstTag = false;
        }
        output << (metadata.m_Tags.empty() ? "" : " ") << "},\n";
        output << "  \"Dependencies\": []\n";
        output << "}\n";
        return output.str();
    }
}
