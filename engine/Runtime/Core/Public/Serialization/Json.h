#pragma once

#include "Misc/Result.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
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

    enum class ValueType
    {
        Null,
        Bool,
        Integer,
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

        [[nodiscard]] ValueType GetType() const noexcept;
        [[nodiscard]] bool IsNull() const noexcept;
        [[nodiscard]] bool GetBool() const;
        [[nodiscard]] std::int64_t GetInteger() const;
        [[nodiscard]] double GetNumber() const;
        [[nodiscard]] const std::string& GetString() const;
        [[nodiscard]] const Array& GetArray() const;
        [[nodiscard]] const Object& GetObject() const;

    private:
        friend class Detail::Reader;

        using Storage =
            std::variant<std::monostate, bool, std::int64_t, double, std::string, Array, Object>;

        explicit Value(std::monostate value);
        explicit Value(bool value);
        explicit Value(std::int64_t value);
        explicit Value(double value);
        explicit Value(std::string value);
        explicit Value(Array value);
        explicit Value(Object value);

        Storage m_Storage;
    };

    using ParseResult = Ant::Result<Value, ParseError>;

    [[nodiscard]] ParseResult Parse(
        std::string_view text,
        std::string sourceName = {},
        std::size_t maximumDepth = 64);

    [[nodiscard]] std::string Write(const Value& value, bool pretty = true);
}
