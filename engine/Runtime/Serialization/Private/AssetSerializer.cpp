#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "AssetSerializer.h"

#include <cctype>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace Ant::Serialization
{
    namespace
    {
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
    }

    AssetSaveResult AssetSerializer::SaveMaterial(const MaterialAssetDocument& document)
    {
        AssetSaveResult result;
        std::ostringstream output;
        output << "AntMaterial 1\n";
        output << "DebugName = \"" << EscapeString(document.m_DebugName) << "\"\n";
        output << "BaseColor = " << FormatColor(document.m_BaseColor) << "\n";
        output << "AlbedoTexture = " << document.m_AlbedoTexture.GetPath() << "\n";
        result.m_Text = output.str();
        return result;
    }

    MaterialAssetLoadResult AssetSerializer::LoadMaterial(const std::string& text)
    {
        MaterialAssetLoadResult result;
        std::istringstream input(text);
        std::string rawLine;
        std::size_t lineNumber = 0;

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
                if (line != "AntMaterial 1")
                {
                    result.m_Diagnostics.AddError("material document must start with 'AntMaterial 1'", lineNumber);
                }
                continue;
            }

            const std::size_t equals = line.find('=');
            if (equals == std::string::npos)
            {
                result.m_Diagnostics.AddError("malformed material property", lineNumber);
                continue;
            }

            const std::string name = Trim(std::string_view(line).substr(0, equals));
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
                    result.m_Diagnostics.AddError("invalid BaseColor", lineNumber);
                    continue;
                }
                result.m_Document.m_BaseColor = color;
            }
            else if (name == "AlbedoTexture")
            {
                result.m_Document.m_AlbedoTexture = Ant::Asset::AssetReference(value);
            }
            else
            {
                result.m_Diagnostics.AddError("unknown material property: " + name, lineNumber);
            }
        }

        return result;
    }
}
