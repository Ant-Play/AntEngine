#include "Serialization/Json.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <optional>
#include <system_error>
#include <utility>

namespace Ant::Json
{
    namespace
    {
        struct SourceLocation
        {
            std::size_t m_Offset = 0;
            std::size_t m_Line = 1;
            std::size_t m_Column = 1;
        };

        [[nodiscard]] bool IsDigit(char character)
        {
            return character >= '0' && character <= '9';
        }

        [[nodiscard]] bool IsIdentifierStart(char character)
        {
            return (character >= 'A' && character <= 'Z') ||
                   (character >= 'a' && character <= 'z') || character == '_';
        }

        [[nodiscard]] bool IsIdentifierCharacter(char character)
        {
            return IsIdentifierStart(character) || IsDigit(character);
        }

        [[nodiscard]] std::string AppendKeyPath(std::string_view path, std::string_view key)
        {
            if (!key.empty() && IsIdentifierStart(key.front()))
            {
                bool bIdentifier = true;
                for (const char character : key)
                {
                    if (!IsIdentifierCharacter(character))
                    {
                        bIdentifier = false;
                        break;
                    }
                }

                if (bIdentifier)
                {
                    std::string result(path);
                    result.push_back('.');
                    result.append(key);
                    return result;
                }
            }

            std::string result(path);
            result.append("[\"");
            for (const char character : key)
            {
                if (character == '\\' || character == '"')
                {
                    result.push_back('\\');
                }
                result.push_back(character);
            }
            result.append("\"]");
            return result;
        }

        [[nodiscard]] std::string AppendIndexPath(std::string_view path, std::size_t index)
        {
            std::string result(path);
            result.push_back('[');

            char buffer[32]{};
            const auto conversion = std::to_chars(buffer, buffer + sizeof(buffer), index);
            result.append(buffer, conversion.ptr);
            result.push_back(']');
            return result;
        }

        void AppendCodePoint(std::string& output, std::uint32_t codePoint)
        {
            if (codePoint <= 0x7F)
            {
                output.push_back(static_cast<char>(codePoint));
            }
            else if (codePoint <= 0x7FF)
            {
                output.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
                output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
            }
            else if (codePoint <= 0xFFFF)
            {
                output.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
                output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
                output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
            }
            else
            {
                output.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
                output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
                output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
                output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
            }
        }

        void AppendIndent(std::string& output, std::size_t depth)
        {
            output.append(depth * 2, ' ');
        }

        void AppendEscapedString(std::string& output, std::string_view value)
        {
            constexpr char HexDigits[] = "0123456789ABCDEF";

            output.push_back('"');
            for (const unsigned char character : value)
            {
                switch (character)
                {
                case '"': output.append("\\\""); break;
                case '\\': output.append("\\\\"); break;
                case '\b': output.append("\\b"); break;
                case '\f': output.append("\\f"); break;
                case '\n': output.append("\\n"); break;
                case '\r': output.append("\\r"); break;
                case '\t': output.append("\\t"); break;
                default:
                    if (character < 0x20)
                    {
                        output.append("\\u00");
                        output.push_back(HexDigits[character >> 4]);
                        output.push_back(HexDigits[character & 0x0F]);
                    }
                    else
                    {
                        output.push_back(static_cast<char>(character));
                    }
                    break;
                }
            }
            output.push_back('"');
        }

        void WriteValue(std::string& output, const Value& value, bool bPretty, std::size_t depth)
        {
            switch (value.GetType())
            {
            case ValueType::Null:
                output.append("null");
                break;
            case ValueType::Bool:
                output.append(value.GetBool() ? "true" : "false");
                break;
            case ValueType::Integer:
            {
                char buffer[32]{};
                const auto conversion =
                    std::to_chars(buffer, buffer + sizeof(buffer), value.GetInteger());
                output.append(buffer, conversion.ptr);
                break;
            }
            case ValueType::Number:
            {
                char buffer[64]{};
                const auto conversion = std::to_chars(
                    buffer,
                    buffer + sizeof(buffer),
                    value.GetNumber(),
                    std::chars_format::general,
                    std::numeric_limits<double>::max_digits10);
                ANT_CHECKF(conversion.ec == std::errc{}, "Failed to format JSON number");
                const std::string_view formatted(
                    buffer,
                    static_cast<std::size_t>(conversion.ptr - buffer));
                output.append(formatted);
                if (formatted.find_first_of(".eE") == std::string_view::npos)
                {
                    output.append(".0");
                }
                break;
            }
            case ValueType::String:
                AppendEscapedString(output, value.GetString());
                break;
            case ValueType::Array:
            {
                const Value::Array& array = value.GetArray();
                output.push_back('[');
                if (!array.empty())
                {
                    if (bPretty)
                    {
                        output.push_back('\n');
                    }
                    for (std::size_t index = 0; index < array.size(); ++index)
                    {
                        if (bPretty)
                        {
                            AppendIndent(output, depth + 1);
                        }
                        WriteValue(output, array[index], bPretty, depth + 1);
                        if (index + 1 < array.size())
                        {
                            output.push_back(',');
                        }
                        if (bPretty)
                        {
                            output.push_back('\n');
                        }
                    }
                    if (bPretty)
                    {
                        AppendIndent(output, depth);
                    }
                }
                output.push_back(']');
                break;
            }
            case ValueType::Object:
            {
                const Value::Object& object = value.GetObject();
                output.push_back('{');
                if (!object.empty())
                {
                    if (bPretty)
                    {
                        output.push_back('\n');
                    }

                    std::size_t index = 0;
                    for (const auto& [key, child] : object)
                    {
                        if (bPretty)
                        {
                            AppendIndent(output, depth + 1);
                        }
                        AppendEscapedString(output, key);
                        output.append(bPretty ? ": " : ":");
                        WriteValue(output, child, bPretty, depth + 1);
                        if (++index < object.size())
                        {
                            output.push_back(',');
                        }
                        if (bPretty)
                        {
                            output.push_back('\n');
                        }
                    }
                    if (bPretty)
                    {
                        AppendIndent(output, depth);
                    }
                }
                output.push_back('}');
                break;
            }
            }
        }
    }

    namespace Detail
    {
        class Reader final
        {
        public:
            Reader(std::string_view text, std::string sourceName, std::size_t maximumDepth)
                : m_Text(text)
                , m_SourceName(std::move(sourceName))
                , m_MaximumDepth(maximumDepth)
            {
            }

            [[nodiscard]] ParseResult Read()
            {
                SkipWhitespace();
                std::optional<Value> value = ParseValue("$", 0);
                if (!value.has_value())
                {
                    return ParseResult::Failure(std::move(*m_Error));
                }

                SkipWhitespace();
                if (!AtEnd())
                {
                    SetError(CurrentLocation(), "$", "unexpected trailing token");
                    return ParseResult::Failure(std::move(*m_Error));
                }

                return ParseResult::Success(std::move(*value));
            }

        private:
            [[nodiscard]] bool AtEnd() const noexcept
            {
                return m_Offset >= m_Text.size();
            }

            [[nodiscard]] char Peek() const noexcept
            {
                return AtEnd() ? '\0' : m_Text[m_Offset];
            }

            [[nodiscard]] SourceLocation CurrentLocation() const noexcept
            {
                return SourceLocation{m_Offset, m_Line, m_Column};
            }

            void Advance()
            {
                ANT_CHECKF(!AtEnd(), "Cannot advance past end of JSON input");
                const char character = m_Text[m_Offset++];
                if (character == '\r')
                {
                    ++m_Line;
                    m_Column = 1;
                }
                else if (character == '\n')
                {
                    if (m_Offset < 2 || m_Text[m_Offset - 2] != '\r')
                    {
                        ++m_Line;
                    }
                    m_Column = 1;
                }
                else
                {
                    ++m_Column;
                }
            }

            void SkipWhitespace()
            {
                while (!AtEnd())
                {
                    const char character = Peek();
                    if (character != ' ' && character != '\t' &&
                        character != '\r' && character != '\n')
                    {
                        return;
                    }
                    Advance();
                }
            }

            void SetError(SourceLocation location, std::string_view path, std::string message)
            {
                if (m_Error.has_value())
                {
                    return;
                }

                m_Error = ParseError{
                    m_SourceName,
                    std::string(path),
                    std::move(message),
                    location.m_Line,
                    location.m_Column};
            }

            [[nodiscard]] std::optional<Value> ParseValue(
                const std::string& path,
                std::size_t depth)
            {
                SkipWhitespace();
                if (AtEnd())
                {
                    SetError(CurrentLocation(), path, "expected JSON value");
                    return std::nullopt;
                }

                switch (Peek())
                {
                case '{': return ParseObject(path, depth);
                case '[': return ParseArray(path, depth);
                case '"':
                {
                    std::optional<std::string> string = ParseString(path);
                    if (!string.has_value())
                    {
                        return std::nullopt;
                    }
                    return Value(std::move(*string));
                }
                case 't': return ParseLiteral(path, "true", Value(true));
                case 'f': return ParseLiteral(path, "false", Value(false));
                case 'n': return ParseLiteral(path, "null", Value(std::monostate{}));
                default:
                    if (Peek() == '-' || IsDigit(Peek()))
                    {
                        return ParseNumber(path);
                    }
                    SetError(CurrentLocation(), path, "expected JSON value");
                    return std::nullopt;
                }
            }

            [[nodiscard]] std::optional<Value> ParseObject(
                const std::string& path,
                std::size_t depth)
            {
                if (depth >= m_MaximumDepth)
                {
                    SetError(CurrentLocation(), path, "maximum JSON depth exceeded");
                    return std::nullopt;
                }

                Advance();
                SkipWhitespace();
                Value::Object object;
                if (Peek() == '}')
                {
                    Advance();
                    return Value(std::move(object));
                }

                while (!AtEnd())
                {
                    SkipWhitespace();
                    const SourceLocation keyLocation = CurrentLocation();
                    if (Peek() != '"')
                    {
                        SetError(keyLocation, path, "expected object key string");
                        return std::nullopt;
                    }

                    std::optional<std::string> key = ParseString(path);
                    if (!key.has_value())
                    {
                        return std::nullopt;
                    }
                    const std::string keyPath = AppendKeyPath(path, *key);
                    if (object.find(*key) != object.end())
                    {
                        SetError(keyLocation, keyPath, "duplicate object key");
                        return std::nullopt;
                    }

                    SkipWhitespace();
                    if (Peek() != ':')
                    {
                        SetError(CurrentLocation(), keyPath, "expected ':' after object key");
                        return std::nullopt;
                    }
                    Advance();

                    std::optional<Value> child = ParseValue(keyPath, depth + 1);
                    if (!child.has_value())
                    {
                        return std::nullopt;
                    }
                    object.emplace(std::move(*key), std::move(*child));

                    SkipWhitespace();
                    if (Peek() == '}')
                    {
                        Advance();
                        return Value(std::move(object));
                    }
                    if (Peek() != ',')
                    {
                        SetError(CurrentLocation(), path, "expected ',' or '}' in object");
                        return std::nullopt;
                    }
                    Advance();
                }

                SetError(CurrentLocation(), path, "unterminated object");
                return std::nullopt;
            }

            [[nodiscard]] std::optional<Value> ParseArray(
                const std::string& path,
                std::size_t depth)
            {
                if (depth >= m_MaximumDepth)
                {
                    SetError(CurrentLocation(), path, "maximum JSON depth exceeded");
                    return std::nullopt;
                }

                Advance();
                SkipWhitespace();
                Value::Array array;
                if (Peek() == ']')
                {
                    Advance();
                    return Value(std::move(array));
                }

                while (!AtEnd())
                {
                    const std::string elementPath = AppendIndexPath(path, array.size());
                    std::optional<Value> child = ParseValue(elementPath, depth + 1);
                    if (!child.has_value())
                    {
                        return std::nullopt;
                    }
                    array.emplace_back(std::move(*child));

                    SkipWhitespace();
                    if (Peek() == ']')
                    {
                        Advance();
                        return Value(std::move(array));
                    }
                    if (Peek() != ',')
                    {
                        SetError(CurrentLocation(), path, "expected ',' or ']' in array");
                        return std::nullopt;
                    }
                    Advance();
                }

                SetError(CurrentLocation(), path, "unterminated array");
                return std::nullopt;
            }

            [[nodiscard]] std::optional<Value> ParseLiteral(
                const std::string& path,
                std::string_view literal,
                Value value)
            {
                if (m_Text.substr(m_Offset, literal.size()) != literal)
                {
                    SetError(CurrentLocation(), path, "expected JSON value");
                    return std::nullopt;
                }

                for (std::size_t index = 0; index < literal.size(); ++index)
                {
                    Advance();
                }
                return value;
            }

            [[nodiscard]] std::optional<std::string> ParseString(const std::string& path)
            {
                ANT_CHECKF(Peek() == '"', "JSON string must start with a quote");
                Advance();
                std::string result;

                while (!AtEnd())
                {
                    const unsigned char character = static_cast<unsigned char>(Peek());
                    if (character == '"')
                    {
                        Advance();
                        return result;
                    }
                    if (character < 0x20)
                    {
                        SetError(CurrentLocation(), path, "unescaped control character in string");
                        return std::nullopt;
                    }
                    if (character == '\\')
                    {
                        const SourceLocation escapeLocation = CurrentLocation();
                        Advance();
                        if (AtEnd())
                        {
                            SetError(escapeLocation, path, "unterminated string escape");
                            return std::nullopt;
                        }

                        const char escape = Peek();
                        Advance();
                        switch (escape)
                        {
                        case '"': result.push_back('"'); break;
                        case '\\': result.push_back('\\'); break;
                        case '/': result.push_back('/'); break;
                        case 'b': result.push_back('\b'); break;
                        case 'f': result.push_back('\f'); break;
                        case 'n': result.push_back('\n'); break;
                        case 'r': result.push_back('\r'); break;
                        case 't': result.push_back('\t'); break;
                        case 'u':
                        {
                            const std::optional<std::uint16_t> first = ParseHexCodeUnit(path);
                            if (!first.has_value())
                            {
                                return std::nullopt;
                            }

                            std::uint32_t codePoint = *first;
                            if (*first >= 0xD800 && *first <= 0xDBFF)
                            {
                                const SourceLocation secondEscapeLocation = CurrentLocation();
                                if (AtEnd() || Peek() != '\\')
                                {
                                    SetError(escapeLocation, path, "high surrogate requires a low surrogate");
                                    return std::nullopt;
                                }
                                Advance();
                                if (AtEnd() || Peek() != 'u')
                                {
                                    SetError(escapeLocation, path, "high surrogate requires a low surrogate");
                                    return std::nullopt;
                                }
                                Advance();

                                const std::optional<std::uint16_t> second = ParseHexCodeUnit(path);
                                if (!second.has_value())
                                {
                                    return std::nullopt;
                                }
                                if (*second < 0xDC00 || *second > 0xDFFF)
                                {
                                    SetError(secondEscapeLocation, path, "invalid low surrogate");
                                    return std::nullopt;
                                }
                                codePoint = 0x10000 +
                                    ((static_cast<std::uint32_t>(*first) - 0xD800) << 10) +
                                    (static_cast<std::uint32_t>(*second) - 0xDC00);
                            }
                            else if (*first >= 0xDC00 && *first <= 0xDFFF)
                            {
                                SetError(escapeLocation, path, "lone low surrogate is invalid");
                                return std::nullopt;
                            }

                            AppendCodePoint(result, codePoint);
                            break;
                        }
                        default:
                            SetError(escapeLocation, path, "invalid string escape");
                            return std::nullopt;
                        }
                        continue;
                    }

                    if (character < 0x80)
                    {
                        result.push_back(static_cast<char>(character));
                        Advance();
                        continue;
                    }

                    const std::optional<std::size_t> sequenceLength = ValidUtf8SequenceLength();
                    if (!sequenceLength.has_value())
                    {
                        SetError(CurrentLocation(), path, "invalid UTF-8 in string");
                        return std::nullopt;
                    }
                    for (std::size_t index = 0; index < *sequenceLength; ++index)
                    {
                        result.push_back(Peek());
                        Advance();
                    }
                }

                SetError(CurrentLocation(), path, "unterminated string");
                return std::nullopt;
            }

            [[nodiscard]] std::optional<std::uint16_t> ParseHexCodeUnit(
                const std::string& path)
            {
                std::uint16_t value = 0;
                for (int index = 0; index < 4; ++index)
                {
                    if (AtEnd())
                    {
                        SetError(CurrentLocation(), path, "incomplete Unicode escape");
                        return std::nullopt;
                    }

                    const char character = Peek();
                    std::uint16_t digit = 0;
                    if (character >= '0' && character <= '9')
                    {
                        digit = static_cast<std::uint16_t>(character - '0');
                    }
                    else if (character >= 'a' && character <= 'f')
                    {
                        digit = static_cast<std::uint16_t>(character - 'a' + 10);
                    }
                    else if (character >= 'A' && character <= 'F')
                    {
                        digit = static_cast<std::uint16_t>(character - 'A' + 10);
                    }
                    else
                    {
                        SetError(CurrentLocation(), path, "invalid Unicode escape");
                        return std::nullopt;
                    }

                    value = static_cast<std::uint16_t>((value << 4) | digit);
                    Advance();
                }
                return value;
            }

            [[nodiscard]] std::optional<std::size_t> ValidUtf8SequenceLength() const
            {
                const auto byteAt = [this](std::size_t relativeOffset)
                {
                    return static_cast<unsigned char>(m_Text[m_Offset + relativeOffset]);
                };
                const auto isContinuation = [&byteAt](std::size_t relativeOffset)
                {
                    const unsigned char value = byteAt(relativeOffset);
                    return value >= 0x80 && value <= 0xBF;
                };

                const unsigned char first = byteAt(0);
                std::size_t length = 0;
                if (first >= 0xC2 && first <= 0xDF)
                {
                    length = 2;
                }
                else if (first >= 0xE0 && first <= 0xEF)
                {
                    length = 3;
                }
                else if (first >= 0xF0 && first <= 0xF4)
                {
                    length = 4;
                }
                else
                {
                    return std::nullopt;
                }

                if (m_Offset + length > m_Text.size())
                {
                    return std::nullopt;
                }
                for (std::size_t index = 1; index < length; ++index)
                {
                    if (!isContinuation(index))
                    {
                        return std::nullopt;
                    }
                }

                const unsigned char second = byteAt(1);
                if ((first == 0xE0 && second < 0xA0) ||
                    (first == 0xED && second > 0x9F) ||
                    (first == 0xF0 && second < 0x90) ||
                    (first == 0xF4 && second > 0x8F))
                {
                    return std::nullopt;
                }
                return length;
            }

            [[nodiscard]] std::optional<Value> ParseNumber(const std::string& path)
            {
                const SourceLocation start = CurrentLocation();
                bool bFloatingPoint = false;

                if (Peek() == '-')
                {
                    Advance();
                    if (AtEnd())
                    {
                        SetError(CurrentLocation(), path, "expected digit after '-'");
                        return std::nullopt;
                    }
                }

                if (Peek() == '0')
                {
                    Advance();
                    if (!AtEnd() && IsDigit(Peek()))
                    {
                        SetError(CurrentLocation(), path, "leading zero is not allowed");
                        return std::nullopt;
                    }
                }
                else if (Peek() >= '1' && Peek() <= '9')
                {
                    while (!AtEnd() && IsDigit(Peek()))
                    {
                        Advance();
                    }
                }
                else
                {
                    SetError(CurrentLocation(), path, "expected digit in number");
                    return std::nullopt;
                }

                if (!AtEnd() && Peek() == '.')
                {
                    bFloatingPoint = true;
                    Advance();
                    if (AtEnd() || !IsDigit(Peek()))
                    {
                        SetError(CurrentLocation(), path, "expected digit after decimal point");
                        return std::nullopt;
                    }
                    while (!AtEnd() && IsDigit(Peek()))
                    {
                        Advance();
                    }
                }

                if (!AtEnd() && (Peek() == 'e' || Peek() == 'E'))
                {
                    bFloatingPoint = true;
                    Advance();
                    if (!AtEnd() && (Peek() == '+' || Peek() == '-'))
                    {
                        Advance();
                    }
                    if (AtEnd() || !IsDigit(Peek()))
                    {
                        SetError(CurrentLocation(), path, "expected digit in exponent");
                        return std::nullopt;
                    }
                    while (!AtEnd() && IsDigit(Peek()))
                    {
                        Advance();
                    }
                }

                const std::string_view token =
                    m_Text.substr(start.m_Offset, m_Offset - start.m_Offset);
                if (!bFloatingPoint)
                {
                    std::int64_t integer = 0;
                    const auto conversion =
                        std::from_chars(token.data(), token.data() + token.size(), integer);
                    if (conversion.ec == std::errc::result_out_of_range)
                    {
                        SetError(start, path, "integer is outside signed 64-bit range");
                        return std::nullopt;
                    }
                    if (conversion.ec != std::errc{} || conversion.ptr != token.data() + token.size())
                    {
                        SetError(start, path, "invalid integer");
                        return std::nullopt;
                    }
                    return Value(integer);
                }

                double number = 0.0;
                const auto conversion = std::from_chars(
                    token.data(), token.data() + token.size(), number, std::chars_format::general);
                if (conversion.ec == std::errc::result_out_of_range || !std::isfinite(number))
                {
                    SetError(start, path, "number must have a finite result");
                    return std::nullopt;
                }
                if (conversion.ec != std::errc{} || conversion.ptr != token.data() + token.size())
                {
                    SetError(start, path, "invalid number");
                    return std::nullopt;
                }
                return Value(number);
            }

            std::string_view m_Text;
            std::string m_SourceName;
            std::size_t m_MaximumDepth = 64;
            std::size_t m_Offset = 0;
            std::size_t m_Line = 1;
            std::size_t m_Column = 1;
            std::optional<ParseError> m_Error;
        };
    }

    Value::Value(std::monostate value)
        : m_Storage(value)
    {
    }

    Value::Value(bool value)
        : m_Storage(value)
    {
    }

    Value::Value(std::int64_t value)
        : m_Storage(value)
    {
    }

    Value::Value(double value)
        : m_Storage(value)
    {
        ANT_CHECKF(std::isfinite(value), "JSON numbers must be finite");
    }

    Value::Value(std::string value)
        : m_Storage(std::move(value))
    {
    }

    Value::Value(Array value)
        : m_Storage(std::move(value))
    {
    }

    Value::Value(Object value)
        : m_Storage(std::move(value))
    {
    }

    ValueType Value::GetType() const noexcept
    {
        return static_cast<ValueType>(m_Storage.index());
    }

    bool Value::IsNull() const noexcept
    {
        return std::holds_alternative<std::monostate>(m_Storage);
    }

    bool Value::GetBool() const
    {
        ANT_CHECKF(std::holds_alternative<bool>(m_Storage), "JSON value is not a bool");
        return std::get<bool>(m_Storage);
    }

    std::int64_t Value::GetInteger() const
    {
        ANT_CHECKF(std::holds_alternative<std::int64_t>(m_Storage), "JSON value is not an integer");
        return std::get<std::int64_t>(m_Storage);
    }

    double Value::GetNumber() const
    {
        ANT_CHECKF(std::holds_alternative<double>(m_Storage), "JSON value is not a number");
        return std::get<double>(m_Storage);
    }

    const std::string& Value::GetString() const
    {
        ANT_CHECKF(std::holds_alternative<std::string>(m_Storage), "JSON value is not a string");
        return std::get<std::string>(m_Storage);
    }

    const Value::Array& Value::GetArray() const
    {
        ANT_CHECKF(std::holds_alternative<Array>(m_Storage), "JSON value is not an array");
        return std::get<Array>(m_Storage);
    }

    const Value::Object& Value::GetObject() const
    {
        ANT_CHECKF(std::holds_alternative<Object>(m_Storage), "JSON value is not an object");
        return std::get<Object>(m_Storage);
    }

    ParseResult Parse(std::string_view text, std::string sourceName, std::size_t maximumDepth)
    {
        return Detail::Reader(text, std::move(sourceName), maximumDepth).Read();
    }

    std::string Write(const Value& value, bool pretty)
    {
        std::string output;
        WriteValue(output, value, pretty, 0);
        return output;
    }
}
