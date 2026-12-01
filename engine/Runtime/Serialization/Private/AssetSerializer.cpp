#include "AssetSerializer.h"

#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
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
            output.imbue(std::locale::classic());
            output << std::setprecision(9) << value;
            return output.str();
        }

        std::string FormatColor(const Ant::Math::LinearColor& color)
        {
            return "Color(" + FormatNumber(color.R()) + ", " + FormatNumber(color.G()) + ", "
                + FormatNumber(color.B()) + ", " + FormatNumber(color.A()) + ")";
        }

        bool IsFiniteColor(const Ant::Math::LinearColor& color) noexcept
        {
            return std::isfinite(color.R()) && std::isfinite(color.G()) &&
                std::isfinite(color.B()) && std::isfinite(color.A());
        }

        bool ParseColor(std::string_view text, Ant::Math::LinearColor& color)
        {
            if (!text.starts_with("Color(") || !text.ends_with(')'))
            {
                return false;
            }
            std::istringstream input(std::string(text.substr(6, text.size() - 7)));
            input.imbue(std::locale::classic());
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            float a = 1.0f;
            char rSeparator = 0;
            char gSeparator = 0;
            char bSeparator = 0;
            if (!(input >> r >> rSeparator >> g >> gSeparator >> b >> bSeparator >> a) ||
                rSeparator != ',' || gSeparator != ',' || bSeparator != ',')
            {
                return false;
            }
            input >> std::ws;
            const Ant::Math::LinearColor parsed(r, g, b, a);
            if (!input.eof() || !IsFiniteColor(parsed))
            {
                return false;
            }
            color = parsed;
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
                .m_FieldPath = propertyName,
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
            if (version > 2)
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
        const auto& surface = document.m_Surface;
        const auto checkScalar = [&](const char* name, float value, float maximum)
        {
            if (!std::isfinite(value) || value < 0.0f || value > maximum)
            {
                AddMaterialError(result.m_Diagnostics, {}, std::string("invalid ") + name, 0, 0, name);
            }
        };
        checkScalar("Metallic", surface.m_Metallic, 1.0f);
        checkScalar("Roughness", surface.m_Roughness, 1.0f);
        checkScalar("NormalScale", surface.m_NormalScale, std::numeric_limits<float>::max());
        if (!IsFiniteColor(document.m_BaseColor))
        {
            AddMaterialError(result.m_Diagnostics, {}, "invalid BaseColor", 0, 0, "BaseColor");
        }
        if (!IsFiniteColor(surface.m_Emissive) ||
            surface.m_Emissive.R() < 0.0f || surface.m_Emissive.G() < 0.0f || surface.m_Emissive.B() < 0.0f)
        {
            AddMaterialError(result.m_Diagnostics, {}, "invalid Emissive", 0, 0, "Emissive");
        }
        if (result.m_Diagnostics.HasErrors())
        {
            return result;
        }
        const Ant::Asset::MaterialSurfaceParameters defaults;
        const bool hasSurface = document.m_NormalTexture.IsValid() || document.m_OrmTexture.IsValid() ||
            surface.m_Metallic != defaults.m_Metallic || surface.m_Roughness != defaults.m_Roughness ||
            surface.m_NormalScale != defaults.m_NormalScale ||
            surface.m_Emissive.R() != defaults.m_Emissive.R() || surface.m_Emissive.G() != defaults.m_Emissive.G() ||
            surface.m_Emissive.B() != defaults.m_Emissive.B() || surface.m_Emissive.A() != defaults.m_Emissive.A();
        output << "AntMaterial " << (hasSurface ? 2 : 1) << "\n";
        output << "DebugName = \"" << EscapeString(document.m_DebugName) << "\"\n";
        output << "BaseColor = " << FormatColor(document.m_BaseColor) << "\n";
        const auto writeTexture = [&](const char* name, const Ant::Asset::AssetReference& reference)
        {
            output << name << " = " << reference.ToSerializedString() << "\n";
            if (reference.IsValid() && !reference.IsPersistent())
            {
                result.m_Diagnostics.Add(SerializationDiagnostic{
                    .m_Severity = SerializationDiagnosticSeverity::Warning,
                    .m_TypeName = "MaterialAsset",
                    .m_PropertyPath = BuildMaterialPath(name),
                    .m_Message = std::string("saving non-persistent ") + name + " reference as path-only",
                });
            }
        };
        writeTexture("AlbedoTexture", document.m_AlbedoTexture);
        if (hasSurface)
        {
            writeTexture("NormalTexture", document.m_NormalTexture);
            writeTexture("OrmTexture", document.m_OrmTexture);
            output << "Metallic = " << FormatNumber(surface.m_Metallic) << "\n";
            output << "Roughness = " << FormatNumber(surface.m_Roughness) << "\n";
            output << "NormalScale = " << FormatNumber(surface.m_NormalScale) << "\n";
            output << "Emissive = " << FormatColor(surface.m_Emissive) << "\n";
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
        if (!std::getline(input, rawLine))
        {
            AddMaterialError(result.m_Diagnostics, sourceName, "missing material header", 1, 1);
            return result;
        }
        const auto version = ParseMaterialHeader(Trim(rawLine), result.m_Diagnostics, sourceName);
        if (!version)
        {
            return result;
        }
        const int documentVersion = *version;
        std::size_t lineNumber = 1;

        while (std::getline(input, rawLine))
        {
            ++lineNumber;
            const std::string line = Trim(rawLine);
            if (line.empty())
            {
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
            else if (name == "BaseColor" || (documentVersion == 2 && name == "Emissive"))
            {
                Ant::Math::LinearColor color;
                if (!ParseColor(value, color) ||
                    (name == "Emissive" && (color.R() < 0.0f || color.G() < 0.0f || color.B() < 0.0f)))
                {
                    AddMaterialError(
                        result.m_Diagnostics,
                        sourceName,
                        "invalid " + name,
                        lineNumber,
                        FindColumn(rawLine, rawName),
                        name);
                    continue;
                }
                if (name == "BaseColor")
                {
                    result.m_Document.m_BaseColor = color;
                }
                else
                {
                    result.m_Document.m_Surface.m_Emissive = color;
                }
            }
            else if (name == "AlbedoTexture" ||
                (documentVersion == 2 && (name == "NormalTexture" || name == "OrmTexture")))
            {
                Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                    Ant::Asset::AssetReference::Parse(value);
                if (!reference.HasValue())
                {
                    AddMaterialError(
                        result.m_Diagnostics,
                        sourceName,
                        "invalid " + name + ": " + reference.GetError(),
                        lineNumber,
                        FindColumn(rawLine, rawName),
                        name);
                    continue;
                }
                auto& slot = name == "AlbedoTexture" ? result.m_Document.m_AlbedoTexture :
                    name == "NormalTexture" ? result.m_Document.m_NormalTexture : result.m_Document.m_OrmTexture;
                slot = std::move(reference.GetValue());
            }
            else if (documentVersion == 2 && (name == "Metallic" || name == "Roughness" || name == "NormalScale"))
            {
                float scalar = 0.0f;
                const char* end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, scalar);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(scalar) ||
                    scalar < 0.0f || (name != "NormalScale" && scalar > 1.0f))
                {
                    AddMaterialError(result.m_Diagnostics, sourceName, "invalid " + name, lineNumber,
                        FindColumn(rawLine, rawName), name);
                    continue;
                }
                auto& surface = result.m_Document.m_Surface;
                auto& field = name == "Metallic" ? surface.m_Metallic :
                    name == "Roughness" ? surface.m_Roughness : surface.m_NormalScale;
                field = scalar;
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
