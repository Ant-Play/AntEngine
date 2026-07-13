#include "AssetReference.h"

#include <cctype>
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

        bool HasFieldLikeSegment(std::string_view text)
        {
            std::size_t comma = text.find(',');
            while (comma != std::string_view::npos)
            {
                const std::size_t nextComma = text.find(',', comma + 1);
                const std::string_view segment = nextComma == std::string_view::npos
                    ? text.substr(comma + 1)
                    : text.substr(comma + 1, nextComma - comma - 1);
                if (segment.find('=') != std::string_view::npos)
                {
                    return true;
                }
                comma = nextComma;
            }
            return false;
        }

        bool NeedsQuotedPath(std::string_view path)
        {
            if (path.empty() ||
                std::isspace(static_cast<unsigned char>(path.front())) != 0 ||
                std::isspace(static_cast<unsigned char>(path.back())) != 0 ||
                HasFieldLikeSegment(path))
            {
                return true;
            }

            for (const char character : path)
            {
                const unsigned char value = static_cast<unsigned char>(character);
                if (character == '"' || character == '\\' || value < 0x20)
                {
                    return true;
                }
            }
            return false;
        }

        std::string SerializePathField(std::string_view path)
        {
            if (!NeedsQuotedPath(path))
            {
                return std::string(path);
            }

            constexpr char HexDigits[] = "0123456789abcdef";
            std::string quoted;
            quoted.reserve(path.size() + 2);
            quoted.push_back('"');
            for (const char character : path)
            {
                switch (character)
                {
                case '"':
                    quoted += "\\\"";
                    break;
                case '\\':
                    quoted += "\\\\";
                    break;
                case '\n':
                    quoted += "\\n";
                    break;
                case '\r':
                    quoted += "\\r";
                    break;
                case '\t':
                    quoted += "\\t";
                    break;
                default:
                    if (const unsigned char value = static_cast<unsigned char>(character);
                        value < 0x20)
                    {
                        quoted += "\\x";
                        quoted.push_back(HexDigits[(value >> 4) & 0x0f]);
                        quoted.push_back(HexDigits[value & 0x0f]);
                        break;
                    }
                    quoted.push_back(character);
                    break;
                }
            }
            quoted.push_back('"');
            return quoted;
        }

        bool ParseQuotedPath(
            std::string_view text,
            std::string& outPath,
            std::size_t& outConsumed)
        {
            if (text.empty() || text.front() != '"')
            {
                return false;
            }

            outPath.clear();
            for (std::size_t cursor = 1; cursor < text.size(); ++cursor)
            {
                const char character = text[cursor];
                if (character == '"')
                {
                    outConsumed = cursor + 1;
                    return true;
                }
                if (character != '\\')
                {
                    if (static_cast<unsigned char>(character) < 0x20)
                    {
                        return false;
                    }
                    outPath.push_back(character);
                    continue;
                }

                if (++cursor >= text.size())
                {
                    return false;
                }
                switch (text[cursor])
                {
                case '"':
                    outPath.push_back('"');
                    break;
                case '\\':
                    outPath.push_back('\\');
                    break;
                case 'n':
                    outPath.push_back('\n');
                    break;
                case 'r':
                    outPath.push_back('\r');
                    break;
                case 't':
                    outPath.push_back('\t');
                    break;
                case 'x':
                {
                    const auto hexValue = [](char digit) -> int
                    {
                        if (digit >= '0' && digit <= '9')
                        {
                            return digit - '0';
                        }
                        if (digit >= 'a' && digit <= 'f')
                        {
                            return digit - 'a' + 10;
                        }
                        if (digit >= 'A' && digit <= 'F')
                        {
                            return digit - 'A' + 10;
                        }
                        return -1;
                    };
                    if (cursor + 2 >= text.size())
                    {
                        return false;
                    }
                    const int high = hexValue(text[cursor + 1]);
                    const int low = hexValue(text[cursor + 2]);
                    if (high < 0 || low < 0)
                    {
                        return false;
                    }
                    outPath.push_back(static_cast<char>((high << 4) | low));
                    cursor += 2;
                    break;
                }
                default:
                    return false;
                }
            }
            return false;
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

        constexpr std::string_view IdPrefix = "Id=";
        constexpr std::string_view PathDelimiter = ", Path=";
        constexpr std::string_view TypeDelimiter = ", Type=";
        const std::string_view body(trimmed.data() + Prefix.size(), trimmed.size() - Prefix.size() - 1);
        const std::size_t pathDelimiter = body.find(PathDelimiter);
        if (!body.starts_with(IdPrefix) || pathDelimiter == std::string_view::npos)
        {
            return Ant::Failure<AssetReference, std::string>("AssetRef requires Id, Path, and Type fields");
        }

        const std::string idText = Trim(body.substr(IdPrefix.size(), pathDelimiter - IdPrefix.size()));
        const std::size_t pathValueBegin = pathDelimiter + PathDelimiter.size();
        std::size_t typeDelimiter = std::string_view::npos;
        std::string pathText;
        if (pathValueBegin < body.size() && body[pathValueBegin] == '"')
        {
            std::size_t consumed = 0;
            if (!ParseQuotedPath(body.substr(pathValueBegin), pathText, consumed))
            {
                return Ant::Failure<AssetReference, std::string>("AssetRef Path has invalid quoting");
            }
            typeDelimiter = pathValueBegin + consumed;
            if (!body.substr(typeDelimiter).starts_with(TypeDelimiter))
            {
                return Ant::Failure<AssetReference, std::string>("AssetRef requires Id, Path, and Type fields");
            }
        }
        else
        {
            typeDelimiter = body.rfind(TypeDelimiter);
            if (typeDelimiter == std::string_view::npos || typeDelimiter <= pathValueBegin)
            {
                return Ant::Failure<AssetReference, std::string>("AssetRef requires Id, Path, and Type fields");
            }
            const std::string_view unquotedPath =
                body.substr(pathValueBegin, typeDelimiter - pathValueBegin);
            if (HasFieldLikeSegment(unquotedPath))
            {
                return Ant::Failure<AssetReference, std::string>(
                    "AssetRef Path with field-like text must be quoted");
            }
            pathText = Trim(unquotedPath);
        }
        const std::string typeText = Trim(body.substr(typeDelimiter + TypeDelimiter.size()));

        Ant::Result<AssetId, std::string> id = AssetId::Parse(idText);
        if (!id.HasValue())
        {
            return Ant::Failure<AssetReference, std::string>(id.GetError());
        }
        Ant::Result<AssetPath, std::string> path = AssetPath::Parse(pathText);
        if (!path.HasValue())
        {
            return Ant::Failure<AssetReference, std::string>(path.GetError());
        }
        Ant::Result<AssetType, std::string> type = ParseAssetType(typeText);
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

        return "AssetRef(Id=" + m_Id.ToString() + ", Path=" +
            SerializePathField(m_AssetPath.ToString()) +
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
