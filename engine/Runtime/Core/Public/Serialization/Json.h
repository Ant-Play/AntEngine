#pragma once

#include "Misc/Result.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Ant::Json
{
    namespace Detail
    {
        class Reader;
    }

    struct ParseError
    {
        std::string m_SourceName;
        std::string m_Path;
        std::string m_Message;
        std::size_t m_Line = 1;
        std::size_t m_Column = 1;
    };

    struct SourcePosition final
    {
        std::size_t m_Offset = 0;
        std::size_t m_Line = 1;
        std::size_t m_Column = 1;
    };

    struct SourceSpan final
    {
        SourcePosition m_Begin;
        SourcePosition m_End;
    };

    enum class NumberPrecision : std::uint8_t
    {
        Float32,
        Float64,
    };

    enum class ValueType
    {
        Null,
        Bool,
        Integer,
        UnsignedInteger,
        Number,
        String,
        Array,
        Object
    };

    class Value final
    {
    public:
        using Array = std::vector<Value>;
        using Object = std::map<std::string, Value, std::less<>>;

        [[nodiscard]] static Value Null();
        [[nodiscard]] static Value FromBool(bool value);
        [[nodiscard]] static Value FromInt64(std::int64_t value);
        [[nodiscard]] static Value FromUInt64(std::uint64_t value);
        [[nodiscard]] static Value FromFloat(float value);
        [[nodiscard]] static Value FromDouble(double value);
        [[nodiscard]] static Value FromString(std::string value);
        [[nodiscard]] static Value FromArray(Array value);
        [[nodiscard]] static Value FromObject(Object value);

        [[nodiscard]] ValueType GetType() const noexcept;
        [[nodiscard]] bool IsNull() const noexcept;
        [[nodiscard]] bool IsUnsignedInteger() const noexcept;
        [[nodiscard]] Ant::Result<int, std::string> ReadInt() const;
        [[nodiscard]] bool GetBool() const;
        [[nodiscard]] std::int64_t GetInteger() const;
        [[nodiscard]] std::uint64_t GetUnsignedInteger() const;
        [[nodiscard]] double GetNumber() const;
        [[nodiscard]] NumberPrecision GetNumberPrecision() const;
        [[nodiscard]] const std::string& GetString() const;
        [[nodiscard]] const Array& GetArray() const;
        [[nodiscard]] const Object& GetObject() const;
        [[nodiscard]] const SourceSpan& GetSourceSpan() const noexcept;
        [[nodiscard]] const SourceSpan* FindObjectKeySpan(
            std::string_view key) const noexcept;

    private:
        friend class Detail::Reader;

        using Storage =
            std::variant<
                std::monostate,
                bool,
                std::int64_t,
                std::uint64_t,
                float,
                double,
                std::string,
                Array,
                Object>;

        explicit Value(std::monostate value);
        explicit Value(bool value);
        explicit Value(std::int64_t value);
        explicit Value(std::uint64_t value);
        explicit Value(float value);
        explicit Value(double value);
        explicit Value(std::string value);
        explicit Value(Array value);
        explicit Value(Object value);
        Value(
            Object value,
            std::map<std::string, SourceSpan, std::less<>> keySpans);

        void SetSourceSpan(SourceSpan span) noexcept;

        Storage m_Storage;
        SourceSpan m_SourceSpan;
        std::map<std::string, SourceSpan, std::less<>> m_ObjectKeySpans;
    };

    using ParseResult = Ant::Result<Value, ParseError>;

    [[nodiscard]] ParseResult Parse(
        std::string_view text,
        std::string sourceName = {},
        std::size_t maximumDepth = 64);

    struct WriteError final
    {
        WriteError() = default;
        WriteError(std::string path, std::string message)
            : m_Path(std::move(path))
            , m_Message(std::move(message))
        {
        }

        std::string m_Path;
        std::string m_Message;
    };

    using WriteResult = Ant::Result<std::string, WriteError>;

    [[nodiscard]] WriteResult TryWrite(const Value& value, bool pretty = true);

    [[nodiscard]] std::string Write(const Value& value, bool pretty = true);
}
