#include "AssetReference.h"

#include <cctype>
#include <map>
#include <sstream>
#include <utility>

namespace Ant::Asset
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

        std::map<std::string, std::string> ParseAssetRefFields(std::string_view body)
        {
            std::map<std::string, std::string> fields;
            std::size_t fieldBegin = 0;
            while (fieldBegin < body.size())
            {
                const std::size_t fieldEnd = body.find(',', fieldBegin);
                const std::string fieldText = Trim(
                    fieldEnd == std::string_view::npos
                    ? body.substr(fieldBegin)
                    : body.substr(fieldBegin, fieldEnd - fieldBegin));
                const std::size_t equals = fieldText.find('=');
                if (equals != std::string::npos)
                {
                    fields[Trim(std::string_view(fieldText).substr(0, equals))] =
                        Trim(std::string_view(fieldText).substr(equals + 1));
                }
                if (fieldEnd == std::string_view::npos)
                {
                    break;
                }
                fieldBegin = fieldEnd + 1;
            }
            return fields;
        }
    }

    AssetReference::AssetReference(std::string path)
        : m_Path(NormalizePath(path))
    {
        Ant::Result<AssetPath, std::string> parsed = AssetPath::Parse(m_Path);
        if (parsed.HasValue())
        {
            m_AssetPath = parsed.GetValue();
        }
    }

    Ant::Result<AssetReference, std::string> AssetReference::Parse(std::string_view text)
    {
        const std::string trimmed = Trim(text);
        if (trimmed.empty() || trimmed == "None")
        {
            return Ant::Success<AssetReference, std::string>(AssetReference{});
        }

        if (trimmed.starts_with("asset://"))
        {
            Ant::Result<AssetPath, std::string> path = AssetPath::Parse(trimmed);
            if (!path.HasValue())
            {
                return Ant::Failure<AssetReference, std::string>(path.GetError());
            }
            return Ant::Success<AssetReference, std::string>(AssetReference(path.GetValue().ToString()));
        }

        constexpr std::string_view Prefix = "AssetRef(";
        if (!trimmed.starts_with(Prefix) || trimmed.back() != ')')
        {
            return Ant::Failure<AssetReference, std::string>("asset reference must be asset:// or AssetRef(...)");
        }

        const std::string_view body(trimmed.data() + Prefix.size(), trimmed.size() - Prefix.size() - 1);
        const std::map<std::string, std::string> fields = ParseAssetRefFields(body);
        const auto idIt = fields.find("Id");
        const auto pathIt = fields.find("Path");
        const auto typeIt = fields.find("Type");
        if (idIt == fields.end() || pathIt == fields.end() || typeIt == fields.end())
        {
            return Ant::Failure<AssetReference, std::string>("AssetRef requires Id, Path, and Type fields");
        }

        Ant::Result<AssetId, std::string> id = AssetId::Parse(idIt->second);
        if (!id.HasValue())
        {
            return Ant::Failure<AssetReference, std::string>(id.GetError());
        }
        Ant::Result<AssetPath, std::string> path = AssetPath::Parse(pathIt->second);
        if (!path.HasValue())
        {
            return Ant::Failure<AssetReference, std::string>(path.GetError());
        }
        Ant::Result<AssetType, std::string> type = ParseAssetType(typeIt->second);
        if (!type.HasValue())
        {
            return Ant::Failure<AssetReference, std::string>(type.GetError());
        }

        return Ant::Success<AssetReference, std::string>(
            AssetReference::FromIdAndPath(id.GetValue(), path.GetValue(), type.GetValue()));
    }

    AssetReference AssetReference::FromIdAndPath(AssetId id, AssetPath path, AssetType typeHint)
    {
        AssetReference reference(path.ToString());
        reference.m_Id = std::move(id);
        reference.m_AssetPath = std::move(path);
        reference.m_TypeHint = typeHint;
        reference.m_Path = reference.m_AssetPath.ToString();
        return reference;
    }

    const std::string& AssetReference::GetPath() const noexcept
    {
        return m_Path;
    }

    const AssetId& AssetReference::GetId() const noexcept
    {
        return m_Id;
    }

    const AssetPath& AssetReference::GetAssetPath() const noexcept
    {
        return m_AssetPath;
    }

    AssetType AssetReference::GetTypeHint() const noexcept
    {
        return m_TypeHint;
    }

    bool AssetReference::IsValid() const noexcept
    {
        return !m_Path.empty();
    }

    bool AssetReference::IsPersistent() const noexcept
    {
        return m_Id.IsPersistent();
    }

    std::string AssetReference::ToSerializedString() const
    {
        if (!IsValid())
        {
            return "None";
        }

        if (!IsPersistent() || !m_AssetPath.IsValid())
        {
            return m_Path;
        }

        return "AssetRef(Id=" + m_Id.ToString() + ", Path=" + m_AssetPath.ToString() +
            ", Type=" + AssetTypeToString(m_TypeHint) + ")";
    }

    std::string AssetReference::NormalizePath(std::string_view path)
    {
        std::string normalized;
        normalized.reserve(path.size());

        char previousOutput = '\0';
        for (const char character : path)
        {
            char output = character == '\\' ? '/' : character;
            if (output == '/' && previousOutput == '/' && normalized.size() >= 2 && normalized[normalized.size() - 2] != ':')
            {
                continue;
            }

            normalized.push_back(output);
            previousOutput = output;
        }

        return normalized;
    }
}
