#include "PropertyPath.h"

#include <sstream>
#include <utility>

namespace Ant::Reflection
{
    PropertyPath::PropertyPath(std::vector<PropertyPathSegment> segments)
        : m_Segments(std::move(segments))
    {
    }

    const std::vector<PropertyPathSegment>& PropertyPath::GetSegments() const noexcept
    {
        return m_Segments;
    }

    bool PropertyPath::IsEmpty() const noexcept
    {
        return m_Segments.empty();
    }

    std::string PropertyPath::ToString() const
    {
        std::ostringstream output;
        for (std::size_t index = 0; index < m_Segments.size(); ++index)
        {
            if (index > 0)
            {
                output << '.';
            }

            output << m_Segments[index].m_Name;
            if (!m_Segments[index].m_Selector.empty())
            {
                output << '[' << m_Segments[index].m_Selector << ']';
            }
        }

        return output.str();
    }

    PropertyPathParseResult PropertyPath::Parse(std::string text)
    {
        if (text.empty())
        {
            return PropertyPathParseResult{ .m_bSuccess = false, .m_Message = "property path is empty" };
        }

        std::vector<PropertyPathSegment> segments;
        std::size_t position = 0;
        while (position < text.size())
        {
            const std::size_t nameStart = position;
            while (position < text.size() && text[position] != '.' && text[position] != '[')
            {
                ++position;
            }

            if (position == nameStart)
            {
                return PropertyPathParseResult{ .m_bSuccess = false, .m_Message = "property path segment name is empty" };
            }

            PropertyPathSegment segment;
            segment.m_Name = text.substr(nameStart, position - nameStart);

            if (position < text.size() && text[position] == '[')
            {
                ++position;
                const std::size_t selectorStart = position;
                while (position < text.size() && text[position] != ']')
                {
                    if (text[position] == '.' || text[position] == '[')
                    {
                        return PropertyPathParseResult{ .m_bSuccess = false, .m_Message = "property path selector is malformed" };
                    }
                    ++position;
                }

                if (position >= text.size() || position == selectorStart)
                {
                    return PropertyPathParseResult{ .m_bSuccess = false, .m_Message = "property path selector is missing ']'" };
                }

                segment.m_Selector = text.substr(selectorStart, position - selectorStart);
                ++position;
            }

            segments.emplace_back(std::move(segment));

            if (position < text.size())
            {
                if (text[position] != '.')
                {
                    return PropertyPathParseResult{ .m_bSuccess = false, .m_Message = "property path expected '.'" };
                }
                ++position;
            }
        }

        return PropertyPathParseResult{
            .m_bSuccess = true,
            .m_Path = PropertyPath(std::move(segments)),
        };
    }
}
