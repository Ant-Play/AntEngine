#pragma once

#include <string>
#include <vector>

namespace Ant::Reflection
{
    struct PropertyPathParseResult;

    struct PropertyPathSegment
    {
        std::string m_Name;
        std::string m_Selector;
    };

    class PropertyPath final
    {
    public:
        PropertyPath() = default;
        explicit PropertyPath(std::vector<PropertyPathSegment> segments);

        [[nodiscard]] const std::vector<PropertyPathSegment>& GetSegments() const noexcept;
        [[nodiscard]] bool IsEmpty() const noexcept;
        [[nodiscard]] std::string ToString() const;

        static PropertyPathParseResult Parse(std::string text);

    private:
        std::vector<PropertyPathSegment> m_Segments;
    };

    struct PropertyPathParseResult
    {
        bool m_bSuccess = false;
        PropertyPath m_Path;
        std::string m_Message;
    };
}
