#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "AssetSerializer.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string_view>

namespace Ant::Serialization
{
    namespace
    {
        struct RedirectRule
        {
            int m_Version = 0;
            std::string_view m_Scope;
            std::string_view m_From;
            std::string_view m_To;
        };

        constexpr std::array<RedirectRule, 1> MaterialPropertyRedirects{
            RedirectRule{ .m_Version = 0, .m_Scope = "MaterialAsset", .m_From = "MaterialBaseColor", .m_To = "BaseColor" },
        };

        std::string Trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0)
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0)
            {
                text.remove_suffix(1);
            }
            return std::string(text);
        }

        std::string EscapeString(std::string_view text)
        {
            std::string escaped;
            escaped.reserve(text.size());
            for (const char character : text)
            {
                if (character == '"' || character == '\\')
                {
                    escaped.push_back('\\');
                }
                escaped.push_back(character);
            }
            return escaped;
        }

        std::string Unquote(std::string_view text)
        {
            std::string trimmed = Trim(text);
            if (trimmed.size() < 2 || trimmed.front() != '"' || trimmed.back() != '"')
            {
                return trimmed;
            }

            std::string output;
            for (std::size_t index = 1; index + 1 < trimmed.size(); ++index)
            {
                if (trimmed[index] == '\\' && index + 1 < trimmed.size() - 1)
                {
                    ++index;
                }
                output.push_back(trimmed[index]);
            }
            return output;
        }

        std::string FormatNumber(float value)
        {
            std::ostringstream output;
            output << std::setprecision(9) << value;
            return output.str();
        }

        std::string FormatColor(const Ant::Math::LinearColor& color)
        {
            return "Color(" + FormatNumber(color.R()) + ", " + FormatNumber(color.G()) + ", "
                + FormatNumber(color.B()) + ", " + FormatNumber(color.A()) + ")";
        }

        bool ParseColor(const std::string& text, Ant::Math::LinearColor& color)
        {
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            float a = 1.0f;
            if (std::sscanf(text.c_str(), "Color(%f, %f, %f, %f)", &r, &g, &b, &a) != 4)
            {
                return false;
            }
            color = Ant::Math::LinearColor(r, g, b, a);
            return true;
        }

        Ant::Reflection::PropertyPath BuildMaterialPath(const std::string& propertyName)
        {
            Ant::Reflection::PropertyPathParseResult path = Ant::Reflection::PropertyPath::Parse(
                "MaterialAsset." + propertyName);
            return path.m_Path;
        }

        void AddMaterialError(
            SerializationDiagnostics& diagnostics,
            const std::string& sourceName,
            std::string message,
            std::size_t line,
            std::size_t column,
            std::string propertyName = {})
        {
            diagnostics.Add(SerializationDiagnostic{
                .m_Severity = SerializationDiagnosticSeverity::Error,
                .m_FilePath = sourceName,
                .m_Line = line,
                .m_Column = column,
                .m_TypeName = "MaterialAsset",
                .m_PropertyPath = propertyName.empty() ? Ant::Reflection::PropertyPath{} : BuildMaterialPath(propertyName),
                .m_Message = std::move(message),
            });
        }

        std::size_t FindColumn(const std::string& rawLine, const std::string& token)
        {
            const std::size_t column = rawLine.find(token);
            return column == std::string::npos ? 1 : column + 1;
        }

        std::optional<int> ParseMaterialHeader(
            const std::string& line,
            SerializationDiagnostics& diagnostics,
            const std::string& sourceName)
        {
            std::istringstream header(line);
            std::string kind;
            int version = -1;
            header >> kind >> version;
            if (kind != "AntMaterial" || version < 0)
            {
                AddMaterialError(diagnostics, sourceName, "material document must start with 'AntMaterial <version>'", 1, 1);
                return std::nullopt;
            }
            if (version > 1)
            {
                AddMaterialError(diagnostics, sourceName, "unsupported material document version: " + std::to_string(version), 1, 1);
                return std::nullopt;
            }
            return version;
        }

        std::string ResolveMaterialPropertyRedirect(int version, std::string propertyName)
        {
            for (const RedirectRule& redirect : MaterialPropertyRedirects)
            {
                if (redirect.m_Version == version
                    && redirect.m_Scope == "MaterialAsset"
                    && redirect.m_From == propertyName)
                {
                    return std::string(redirect.m_To);
                }
            }
            return propertyName;
        }
    }

    AssetSaveResult AssetSerializer::SaveMaterial(const MaterialAssetDocument& document)
    {
        AssetSaveResult result;
        std::ostringstream output;
        output << "AntMaterial 1\n";
        output << "DebugName = \"" << EscapeString(document.m_DebugName) << "\"\n";
        output << "BaseColor = " << FormatColor(document.m_BaseColor) << "\n";
        output << "AlbedoTexture = " << document.m_AlbedoTexture.ToSerializedString() << "\n";
        if (document.m_AlbedoTexture.IsValid() && !document.m_AlbedoTexture.IsPersistent())
        {
            result.m_Diagnostics.Add(SerializationDiagnostic{
                .m_Severity = SerializationDiagnosticSeverity::Warning,
                .m_TypeName = "MaterialAsset",
                .m_PropertyPath = BuildMaterialPath("AlbedoTexture"),
                .m_Message = "saving non-persistent AlbedoTexture reference as path-only",
            });
        }
        result.m_Text = output.str();
        return result;
    }

    MaterialAssetLoadResult AssetSerializer::LoadMaterial(const std::string& text)
    {
        return LoadMaterial(text, {});
    }

    MaterialAssetLoadResult AssetSerializer::LoadMaterial(const std::string& text, const std::string& sourceName)
    {
        MaterialAssetLoadResult result;
        std::istringstream input(text);
        std::string rawLine;
        std::size_t lineNumber = 0;
        int documentVersion = 1;

        while (std::getline(input, rawLine))
        {
            ++lineNumber;
            const std::string line = Trim(rawLine);
            if (line.empty())
            {
                continue;
            }

            if (lineNumber == 1)
            {
                if (std::optional<int> parsedVersion = ParseMaterialHeader(line, result.m_Diagnostics, sourceName))
                {
                    documentVersion = *parsedVersion;
                }
                else
                {
                    return result;
                }
                continue;
            }

            const std::size_t equals = line.find('=');
            if (equals == std::string::npos)
            {
                AddMaterialError(result.m_Diagnostics, sourceName, "malformed material property", lineNumber, 1);
                continue;
            }

            const std::string rawName = Trim(std::string_view(line).substr(0, equals));
            const std::string name = ResolveMaterialPropertyRedirect(documentVersion, rawName);
            const std::string value = Trim(std::string_view(line).substr(equals + 1));
            if (name == "DebugName")
            {
                result.m_Document.m_DebugName = Unquote(value);
            }
            else if (name == "BaseColor")
            {
                Ant::Math::LinearColor color;
                if (!ParseColor(value, color))
                {
                    AddMaterialError(
                        result.m_Diagnostics,
                        sourceName,
                        "invalid BaseColor",
                        lineNumber,
                        FindColumn(rawLine, rawName),
                        "BaseColor");
                    continue;
                }
                result.m_Document.m_BaseColor = color;
            }
            else if (name == "AlbedoTexture")
            {
                Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                    Ant::Asset::AssetReference::Parse(value);
                if (!reference.HasValue())
                {
                    AddMaterialError(
                        result.m_Diagnostics,
                        sourceName,
                        "invalid AlbedoTexture: " + reference.GetError(),
                        lineNumber,
                        FindColumn(rawLine, rawName),
                        "AlbedoTexture");
                    continue;
                }
                result.m_Document.m_AlbedoTexture = reference.GetValue();
            }
            else
            {
                AddMaterialError(
                    result.m_Diagnostics,
                    sourceName,
                    "unknown material property: " + rawName,
                    lineNumber,
                    FindColumn(rawLine, rawName),
                    rawName);
            }
        }

        return result;
    }
}
