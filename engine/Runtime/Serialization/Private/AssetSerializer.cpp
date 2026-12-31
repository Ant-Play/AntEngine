#include "AssetSerializer.h"
#include "MaterialGraph.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <set>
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
            if (version > Ant::Asset::LatestMaterialFileVersion)
            {
                AddMaterialError(diagnostics, sourceName, "unsupported material document version: " + std::to_string(version), 1, 1);
                return std::nullopt;
            }
            return version;
        }

        Ant::Asset::MaterialOverride FindMaterialOverride(std::string_view name)
        {
            for (const auto& [label, flag] : Ant::Asset::MaterialOverrideNames)
                if (label == name)
                    return flag;
            return Ant::Asset::MaterialOverride::None;
        }

        bool IsClearcoatOverride(Ant::Asset::MaterialOverride field) noexcept
        {
            using enum Ant::Asset::MaterialOverride;
            return field == ClearcoatFactor || field == ClearcoatRoughness;
        }

        bool IsTransmissionOverride(Ant::Asset::MaterialOverride field) noexcept
        {
            using enum Ant::Asset::MaterialOverride;
            return field == GlassThickness || field == GlassIor || field == SurfaceRipple || field == VaporDensity;
        }

        bool IsOpticalOverride(Ant::Asset::MaterialOverride field) noexcept
        {
            using enum Ant::Asset::MaterialOverride;
            return field == FiberAnisotropy || field == IrisDepth;
        }

        bool IsFibreOverride(Ant::Asset::MaterialOverride field) noexcept
        {
            using enum Ant::Asset::MaterialOverride;
            return field == DiffuseWrap || field == FabricSheen;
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

        bool CompileMaterialGraph(MaterialAssetDocument& document, std::string& error)
        {
            if (document.m_Parent.IsValid())
            {
                error = "material graph requires a base material";
                return false;
            }
            try
            {
                auto graph = MaterialGraph::Parse(document.m_EditorGraph);
                if (const auto compiled = graph.Evaluate(document); !compiled)
                {
                    error = compiled.GetError();
                    return false;
                }
                document.m_EditorGraph = graph.Serialize();
                return true;
            }
            catch (const std::exception& failure)
            {
                error = failure.what();
                return false;
            }
        }
    }

    AssetSaveResult AssetSerializer::SaveMaterial(const MaterialAssetDocument& source)
    {
        AssetSaveResult result;
        std::optional<MaterialAssetDocument> resolved;
        if (!source.m_EditorGraph.empty())
        {
            std::string error;
            if (!CompileMaterialGraph(resolved.emplace(source), error))
            {
                AddMaterialError(result.m_Diagnostics, {}, error, 0, 0, "EditorGraph");
                return result;
            }
        }
        const auto& document = resolved ? *resolved : source;
        std::ostringstream output;
        const auto& surface = document.m_Surface;
        if (!document.m_Parent.IsValid() && document.m_Overrides != Ant::Asset::MaterialOverride::None)
            AddMaterialError(result.m_Diagnostics, {}, "material overrides require a parent", 0, 0, "Parent");
        const auto checkScalar = [&](const char* name, float value, float maximum)
        {
            if (!std::isfinite(value) || value < 0.0f || value > maximum)
            {
                AddMaterialError(result.m_Diagnostics, {}, std::string("invalid ") + name, 0, 0, name);
            }
        };
        checkScalar("Metallic", surface.m_Metallic, 1.0f);
        checkScalar("Roughness", surface.m_Roughness, 1.0f);
        checkScalar("SpecularFactor", surface.m_SpecularFactor, 1.0f);
        checkScalar("ClearcoatFactor", surface.m_ClearcoatFactor, 1.0f);
        checkScalar("ClearcoatRoughness", surface.m_ClearcoatRoughness, 1.0f);
        checkScalar("DiffuseWrap", surface.m_DiffuseWrap, 1.0f);
        checkScalar("FabricSheen", surface.m_FabricSheen, 1.0f);
        checkScalar("FiberAnisotropy", surface.m_FiberAnisotropy, 1.0f);
        checkScalar("IrisDepth", surface.m_IrisDepth, 1.0f);
        checkScalar("GlassThickness", surface.m_GlassThickness, 1.0f);
        checkScalar("GlassIor", surface.m_GlassIor, 2.5f);
        if (surface.m_GlassIor < 1.0f)
            AddMaterialError(result.m_Diagnostics, {}, "invalid GlassIor", 0, 0, "GlassIor");
        checkScalar("SurfaceRipple", surface.m_SurfaceRipple, 1.0f);
        checkScalar("VaporDensity", surface.m_VaporDensity, 1.0f);
        checkScalar("PortraitResponse", surface.m_PortraitResponse, 1.0f);
        if (!IsFiniteColor(surface.m_SpecularColor) || surface.m_SpecularColor.R() < 0 ||
            surface.m_SpecularColor.G() < 0 || surface.m_SpecularColor.B() < 0)
            AddMaterialError(result.m_Diagnostics, {}, "invalid SpecularColor", 0, 0, "SpecularColor");
        checkScalar("NormalScale", surface.m_NormalScale, std::numeric_limits<float>::max());
        checkScalar("AlphaCutoff", surface.m_AlphaCutoff, std::numeric_limits<float>::max());
        if (surface.m_bThinGlass && surface.m_bAlphaMasked)
            AddMaterialError(result.m_Diagnostics, {}, "Thin glass and alpha mask are distinct alpha modes", 0, 0, "AlphaMode");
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
        const bool hasCoverage = surface.m_bAlphaMasked || surface.m_bDoubleSided || surface.m_bThinGlass ||
            surface.m_AlphaCutoff != defaults.m_AlphaCutoff;
        const char* alphaMode = surface.m_bThinGlass ? "THIN_GLASS" : surface.m_bAlphaMasked ? "MASK" : "OPAQUE";
        const bool customSpecular = surface.m_SpecularFactor != 1.0f || surface.m_SpecularColor.R() != 1.0f ||
            surface.m_SpecularColor.G() != 1.0f || surface.m_SpecularColor.B() != 1.0f;
        const bool customClearcoat = surface.m_ClearcoatFactor != defaults.m_ClearcoatFactor ||
            surface.m_ClearcoatRoughness != defaults.m_ClearcoatRoughness;
        const auto writeReference = [&](std::string_view name, const Ant::Asset::AssetReference& reference)
        {
            output << name << " = " << reference.ToSerializedString() << "\n";
            if (reference.IsValid() && !reference.IsPersistent())
            {
                result.m_Diagnostics.Add(SerializationDiagnostic{
                    .m_Severity = SerializationDiagnosticSeverity::Warning,
                    .m_TypeName = "MaterialAsset",
                    .m_PropertyPath = BuildMaterialPath(std::string(name)),
                    .m_Message = "saving non-persistent " + std::string(name) + " reference as path-only",
                });
            }
        };
        if (document.m_Parent.IsValid())
        {
            using enum Ant::Asset::MaterialOverride;
            const bool overridesClearcoat = HasMaterialOverride(document.m_Overrides, ClearcoatFactor) ||
                HasMaterialOverride(document.m_Overrides, ClearcoatRoughness);
            const bool overridesFibre = HasMaterialOverride(document.m_Overrides, DiffuseWrap) ||
                HasMaterialOverride(document.m_Overrides, FabricSheen);
            const bool overridesOptics = HasMaterialOverride(document.m_Overrides, FiberAnisotropy) ||
                HasMaterialOverride(document.m_Overrides, IrisDepth);
            const bool transmission = HasMaterialOverride(document.m_Overrides, GlassThickness) ||
                HasMaterialOverride(document.m_Overrides, GlassIor) || HasMaterialOverride(document.m_Overrides, SurfaceRipple) ||
                HasMaterialOverride(document.m_Overrides, VaporDensity);
            output << "AntMaterial " << (HasMaterialOverride(document.m_Overrides, PortraitResponse) ? 15 : transmission ? 13 : overridesOptics ? 11 : overridesFibre ? 9 : overridesClearcoat ? 7 : 4) << "\n";
            output << "DebugName = \"" << EscapeString(document.m_DebugName) << "\"\n";
            writeReference("Parent", document.m_Parent);
            const auto write = [&](Ant::Asset::MaterialOverride field, std::string_view name, const auto& value) {
                if (HasMaterialOverride(document.m_Overrides, field))
                    output << "Override." << name << " = " << value << "\n";
            };
            const auto reference = [&](Ant::Asset::MaterialOverride field, std::string_view name, const auto& value) {
                if (HasMaterialOverride(document.m_Overrides, field))
                    writeReference("Override." + std::string(name), value);
            };
            write(BaseColor, "BaseColor", FormatColor(document.m_BaseColor));
            reference(AlbedoTexture, "AlbedoTexture", document.m_AlbedoTexture);
            reference(NormalTexture, "NormalTexture", document.m_NormalTexture);
            reference(OrmTexture, "OrmTexture", document.m_OrmTexture);
            write(Metallic, "Metallic", FormatNumber(surface.m_Metallic));
            write(Roughness, "Roughness", FormatNumber(surface.m_Roughness));
            write(NormalScale, "NormalScale", FormatNumber(surface.m_NormalScale));
            write(Emissive, "Emissive", FormatColor(surface.m_Emissive));
            write(AlphaMode, "AlphaMode", alphaMode);
            write(AlphaCutoff, "AlphaCutoff", FormatNumber(surface.m_AlphaCutoff));
            write(DoubleSided, "DoubleSided", surface.m_bDoubleSided ? "true" : "false");
            write(SpecularFactor, "SpecularFactor", FormatNumber(surface.m_SpecularFactor));
            write(SpecularColor, "SpecularColor", FormatColor(surface.m_SpecularColor));
            write(ClearcoatFactor, "ClearcoatFactor", FormatNumber(surface.m_ClearcoatFactor));
            write(ClearcoatRoughness, "ClearcoatRoughness", FormatNumber(surface.m_ClearcoatRoughness));
            write(DiffuseWrap, "DiffuseWrap", FormatNumber(surface.m_DiffuseWrap));
            write(FabricSheen, "FabricSheen", FormatNumber(surface.m_FabricSheen));
            write(FiberAnisotropy, "FiberAnisotropy", FormatNumber(surface.m_FiberAnisotropy));
            write(IrisDepth, "IrisDepth", FormatNumber(surface.m_IrisDepth));
            write(GlassThickness, "GlassThickness", FormatNumber(surface.m_GlassThickness));
            write(GlassIor, "GlassIor", FormatNumber(surface.m_GlassIor));
            write(SurfaceRipple, "SurfaceRipple", FormatNumber(surface.m_SurfaceRipple));
            write(VaporDensity, "VaporDensity", FormatNumber(surface.m_VaporDensity));
            write(PortraitResponse, "PortraitResponse", FormatNumber(surface.m_PortraitResponse));
            result.m_Text = output.str();
            return result;
        }
        const bool customFibre = surface.m_DiffuseWrap != 0 || surface.m_FabricSheen != 0;
        const bool optics = surface.m_FiberAnisotropy != 0 || surface.m_IrisDepth != 0;
        const bool transmission = surface.m_GlassThickness > 0 || surface.m_GlassIor != 1.5f ||
            surface.m_VaporDensity > 0 || surface.m_SurfaceRipple > 0;
        output << "AntMaterial " << (!document.m_EditorGraph.empty() ? 16 : surface.m_PortraitResponse > 0 ? 14 : transmission ? 12 : optics ? 10 : customFibre ? 8 : customClearcoat ? 6 : surface.m_bThinGlass || customSpecular ? 5 : hasCoverage ? 3 : hasSurface ? 2 : 1)
               << "\n";
        output << "DebugName = \"" << EscapeString(document.m_DebugName) << "\"\n";
        if (!document.m_EditorGraph.empty())
            output << "EditorGraph = " << document.m_EditorGraph << "\n";
        output << "BaseColor = " << FormatColor(document.m_BaseColor) << "\n";
        writeReference("AlbedoTexture", document.m_AlbedoTexture);
        if (hasSurface)
        {
            writeReference("NormalTexture", document.m_NormalTexture);
            writeReference("OrmTexture", document.m_OrmTexture);
            output << "Metallic = " << FormatNumber(surface.m_Metallic) << "\n";
            output << "Roughness = " << FormatNumber(surface.m_Roughness) << "\n";
            output << "NormalScale = " << FormatNumber(surface.m_NormalScale) << "\n";
            output << "Emissive = " << FormatColor(surface.m_Emissive) << "\n";
        }
        if (hasCoverage)
        {
            output << "AlphaMode = " << alphaMode << "\n";
            output << "AlphaCutoff = " << FormatNumber(surface.m_AlphaCutoff) << "\n";
            output << "DoubleSided = " << (surface.m_bDoubleSided ? "true" : "false") << "\n";
        }
        if (customSpecular)
        {
            output << "SpecularFactor = " << FormatNumber(surface.m_SpecularFactor) << "\n";
            output << "SpecularColor = " << FormatColor(surface.m_SpecularColor) << "\n";
        }
        if (customClearcoat)
        {
            output << "ClearcoatFactor = " << FormatNumber(surface.m_ClearcoatFactor) << "\n";
            output << "ClearcoatRoughness = " << FormatNumber(surface.m_ClearcoatRoughness) << "\n";
        }
        if (customFibre)
        {
            output << "DiffuseWrap = " << FormatNumber(surface.m_DiffuseWrap) << "\n";
            output << "FabricSheen = " << FormatNumber(surface.m_FabricSheen) << "\n";
        }
        if (optics)
        {
            output << "FiberAnisotropy = " << FormatNumber(surface.m_FiberAnisotropy) << "\n";
            output << "IrisDepth = " << FormatNumber(surface.m_IrisDepth) << "\n";
        }
        if (surface.m_PortraitResponse > 0)
            output << "PortraitResponse = " << FormatNumber(surface.m_PortraitResponse) << "\n";
        if (transmission)
        {
            output << "GlassThickness = " << FormatNumber(surface.m_GlassThickness) << "\n";
            output << "GlassIor = " << FormatNumber(surface.m_GlassIor) << "\n";
            output << "SurfaceRipple = " << FormatNumber(surface.m_SurfaceRipple) << "\n";
            output << "VaporDensity = " << FormatNumber(surface.m_VaporDensity) << "\n";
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
        const bool isInstance = documentVersion == 4 || documentVersion == 7 || documentVersion == 9 || documentVersion == 11 || documentVersion == 13 || documentVersion == 15;
        std::size_t lineNumber = 1;
        std::set<std::string> instanceFields;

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
            std::string name = ResolveMaterialPropertyRedirect(documentVersion, rawName);
            const std::string value = Trim(std::string_view(line).substr(equals + 1));
            if (documentVersion == 16 && name == "EditorGraph")
            {
                if (!instanceFields.insert(name).second)
                    AddMaterialError(result.m_Diagnostics, sourceName, "duplicate EditorGraph", lineNumber, 1, name);
                else
                    result.m_Document.m_EditorGraph = value;
                continue;
            }
            if (isInstance)
            {
                if (!instanceFields.insert(name).second)
                {
                    AddMaterialError(result.m_Diagnostics, sourceName, "duplicate " + name, lineNumber,
                        FindColumn(rawLine, rawName), name);
                    continue;
                }
                if (name == "Parent")
                {
                    auto parent = Ant::Asset::AssetReference::Parse(value);
                    if (!parent || !parent.GetValue().IsValid())
                        AddMaterialError(result.m_Diagnostics, sourceName, "invalid material Parent", lineNumber,
                            FindColumn(rawLine, rawName), name);
                    else
                        result.m_Document.m_Parent = std::move(parent.GetValue());
                    continue;
                }
                if (name != "DebugName")
                {
                    const auto field = name.starts_with("Override.")
                        ? FindMaterialOverride(std::string_view(name).substr(9)) : Ant::Asset::MaterialOverride::None;
                    if (field == Ant::Asset::MaterialOverride::None || (documentVersion < 6 && IsClearcoatOverride(field)) ||
                        (documentVersion < 8 && IsFibreOverride(field)) || (documentVersion < 10 && IsOpticalOverride(field)) ||
                        (documentVersion < 12 && IsTransmissionOverride(field)) ||
                        (documentVersion < 14 && field == Ant::Asset::MaterialOverride::PortraitResponse))
                    {
                        AddMaterialError(result.m_Diagnostics, sourceName, "unknown material instance field " + name,
                            lineNumber, FindColumn(rawLine, rawName), name);
                        continue;
                    }
                    result.m_Document.m_Overrides = SetMaterialOverrideFlag(result.m_Document.m_Overrides, field, true);
                    name.erase(0, 9);
                }
            }
            if (name == "DebugName")
            {
                result.m_Document.m_DebugName = Unquote(value);
            }
            else if (name == "BaseColor" || (documentVersion >= 2 && name == "Emissive") ||
                (documentVersion >= 4 && name == "SpecularColor"))
            {
                Ant::Math::LinearColor color;
                if (!ParseColor(value, color) ||
                    (name != "BaseColor" && (color.R() < 0.0f || color.G() < 0.0f || color.B() < 0.0f)))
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
                else if (name == "Emissive")
                {
                    result.m_Document.m_Surface.m_Emissive = color;
                }
                else
                    result.m_Document.m_Surface.m_SpecularColor = color;
            }
            else if (name == "AlbedoTexture" ||
                (documentVersion >= 2 && (name == "NormalTexture" || name == "OrmTexture")))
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
            else if (documentVersion >= 3 && (name == "AlphaMode" || name == "DoubleSided"))
            {
                auto& surface = result.m_Document.m_Surface;
                if (name == "AlphaMode" && (value == "MASK" || value == "OPAQUE" ||
                    (documentVersion >= 4 && value == "THIN_GLASS")))
                {
                    surface.m_bAlphaMasked = value == "MASK";
                    surface.m_bThinGlass = value == "THIN_GLASS";
                }
                else if (name == "DoubleSided" && (value == "true" || value == "false"))
                    surface.m_bDoubleSided = value == "true";
                else
                    AddMaterialError(result.m_Diagnostics, sourceName, "invalid " + name, lineNumber,
                        FindColumn(rawLine, rawName), name);
            }
            else if ((documentVersion >= 2 && (name == "Metallic" || name == "Roughness" || name == "NormalScale")) ||
                (documentVersion >= 3 && name == "AlphaCutoff") || (documentVersion >= 4 && name == "SpecularFactor") ||
                (documentVersion >= 6 && (name == "ClearcoatFactor" || name == "ClearcoatRoughness")) ||
                (documentVersion >= 8 && (name == "DiffuseWrap" || name == "FabricSheen")) ||
                (documentVersion >= 10 && (name == "FiberAnisotropy" || name == "IrisDepth")) ||
                (documentVersion >= 12 && IsTransmissionOverride(FindMaterialOverride(name))) ||
                (documentVersion >= 14 && name == "PortraitResponse"))
            {
                float scalar = 0.0f;
                const char* end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, scalar);
                const bool unitRange = name != "AlphaCutoff" && name != "NormalScale";
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(scalar) ||
                    scalar < 0.0f || (name == "GlassIor" ? (scalar < 1.0f || scalar > 2.5f) : (unitRange && scalar > 1.0f)))
                {
                    AddMaterialError(result.m_Diagnostics, sourceName, "invalid " + name, lineNumber,
                        FindColumn(rawLine, rawName), name);
                    continue;
                }
                auto& surface = result.m_Document.m_Surface;
                auto& field = name == "Metallic" ? surface.m_Metallic :
                    name == "Roughness" ? surface.m_Roughness :
                    name == "AlphaCutoff" ? surface.m_AlphaCutoff :
                    name == "SpecularFactor" ? surface.m_SpecularFactor :
                    name == "DiffuseWrap" ? surface.m_DiffuseWrap :
                    name == "FabricSheen" ? surface.m_FabricSheen :
                    name == "FiberAnisotropy" ? surface.m_FiberAnisotropy :
                    name == "IrisDepth" ? surface.m_IrisDepth :
                    name == "GlassThickness" ? surface.m_GlassThickness :
                    name == "GlassIor" ? surface.m_GlassIor :
                    name == "SurfaceRipple" ? surface.m_SurfaceRipple :
                    name == "VaporDensity" ? surface.m_VaporDensity :
                    name == "PortraitResponse" ? surface.m_PortraitResponse :
                    name == "ClearcoatFactor" ? surface.m_ClearcoatFactor :
                    name == "ClearcoatRoughness" ? surface.m_ClearcoatRoughness : surface.m_NormalScale;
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

        if (documentVersion == 16)
        {
            std::string error;
            if (!CompileMaterialGraph(result.m_Document, error))
                AddMaterialError(result.m_Diagnostics, sourceName, error, 1, 1, "EditorGraph");
        }
        if (isInstance && !result.m_Document.m_Parent.IsValid())
            AddMaterialError(result.m_Diagnostics, sourceName, "material instance requires a Parent", 1, 1, "Parent");
        return result;
    }

    Ant::Status AssetSerializer::EditMaterialOverride(MaterialAssetDocument& document,
        std::string_view name, std::optional<std::string_view> value)
    {
        using enum Ant::Asset::MaterialOverride;
        const auto field = FindMaterialOverride(name);
        if (!document.m_Parent.IsValid() || field == None)
            return Ant::Status::Failure("a material instance and a named override are required");
        if (!value)
        {
            document.m_Overrides = SetMaterialOverrideFlag(document.m_Overrides, field, false);
            return Ant::Status::Success();
        }
        if (value->find_first_of("\r\n") != std::string_view::npos)
            return Ant::Status::Failure("material override value must be on one line");
        const auto parsed = LoadMaterial(std::string(field == PortraitResponse ? "AntMaterial 15\nParent = " :
            IsTransmissionOverride(field) ? "AntMaterial 13\nParent = " :
            IsOpticalOverride(field) ? "AntMaterial 11\nParent = " :
            IsFibreOverride(field) ? "AntMaterial 9\nParent = " :
            IsClearcoatOverride(field) ? "AntMaterial 7\nParent = " : "AntMaterial 4\nParent = ") +
            document.m_Parent.ToSerializedString() + "\nOverride." + std::string(name) + " = " +
            std::string(*value) + "\n");
        if (parsed.m_Diagnostics.HasErrors())
            return Ant::Status::Failure(parsed.m_Diagnostics.GetRecords().front().m_Message);
        const auto& source = parsed.m_Document;
        switch (field)
        {
        case None: return Ant::Status::Failure("unknown material override");
        case BaseColor: document.m_BaseColor = source.m_BaseColor; break;
        case AlbedoTexture: document.m_AlbedoTexture = source.m_AlbedoTexture; break;
        case NormalTexture: document.m_NormalTexture = source.m_NormalTexture; break;
        case OrmTexture: document.m_OrmTexture = source.m_OrmTexture; break;
        case Metallic: document.m_Surface.m_Metallic = source.m_Surface.m_Metallic; break;
        case Roughness: document.m_Surface.m_Roughness = source.m_Surface.m_Roughness; break;
        case NormalScale: document.m_Surface.m_NormalScale = source.m_Surface.m_NormalScale; break;
        case Emissive: document.m_Surface.m_Emissive = source.m_Surface.m_Emissive; break;
        case AlphaMode:
            document.m_Surface.m_bAlphaMasked = source.m_Surface.m_bAlphaMasked;
            document.m_Surface.m_bThinGlass = source.m_Surface.m_bThinGlass;
            break;
        case AlphaCutoff: document.m_Surface.m_AlphaCutoff = source.m_Surface.m_AlphaCutoff; break;
        case DoubleSided: document.m_Surface.m_bDoubleSided = source.m_Surface.m_bDoubleSided; break;
        case SpecularFactor: document.m_Surface.m_SpecularFactor = source.m_Surface.m_SpecularFactor; break;
        case ClearcoatFactor: document.m_Surface.m_ClearcoatFactor = source.m_Surface.m_ClearcoatFactor; break;
        case ClearcoatRoughness: document.m_Surface.m_ClearcoatRoughness = source.m_Surface.m_ClearcoatRoughness; break;
        case DiffuseWrap: document.m_Surface.m_DiffuseWrap = source.m_Surface.m_DiffuseWrap; break;
        case FabricSheen: document.m_Surface.m_FabricSheen = source.m_Surface.m_FabricSheen; break;
        case FiberAnisotropy: document.m_Surface.m_FiberAnisotropy = source.m_Surface.m_FiberAnisotropy; break;
        case IrisDepth: document.m_Surface.m_IrisDepth = source.m_Surface.m_IrisDepth; break;
        case GlassThickness: document.m_Surface.m_GlassThickness = source.m_Surface.m_GlassThickness; break;
        case GlassIor: document.m_Surface.m_GlassIor = source.m_Surface.m_GlassIor; break;
        case SurfaceRipple: document.m_Surface.m_SurfaceRipple = source.m_Surface.m_SurfaceRipple; break;
        case VaporDensity: document.m_Surface.m_VaporDensity = source.m_Surface.m_VaporDensity; break;
        case PortraitResponse: document.m_Surface.m_PortraitResponse = source.m_Surface.m_PortraitResponse; break;
        case SpecularColor: document.m_Surface.m_SpecularColor = source.m_Surface.m_SpecularColor; break;
        }
        document.m_Overrides = SetMaterialOverrideFlag(document.m_Overrides, field, true);
        return Ant::Status::Success();
    }
}
