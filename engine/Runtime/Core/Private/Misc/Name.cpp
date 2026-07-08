#include "Misc/Name.h"

#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>

namespace Ant
{
    namespace
    {
        struct NameTable final
        {
            std::mutex m_Mutex;
            std::deque<std::string> m_Texts{std::string{}};
            std::unordered_map<std::string, std::uint32_t> m_Ids;
        };

        NameTable& GetNameTable()
        {
            static NameTable table;
            return table;
        }
    }

    Name::Name(std::string_view text)
    {
        if (text.empty())
        {
            return;
        }

        NameTable& table = GetNameTable();
        std::scoped_lock lock(table.m_Mutex);

        if (const auto found = table.m_Ids.find(std::string(text)); found != table.m_Ids.end())
        {
            m_Id = found->second;
            return;
        }

        const std::uint32_t id = static_cast<std::uint32_t>(table.m_Texts.size());
        table.m_Texts.emplace_back(text);
        table.m_Ids.emplace(table.m_Texts.back(), id);
        m_Id = id;
    }

    std::string_view Name::ToString() const noexcept
    {
        NameTable& table = GetNameTable();
        std::scoped_lock lock(table.m_Mutex);
        if (m_Id >= table.m_Texts.size())
        {
            return {};
        }

        return table.m_Texts[m_Id];
    }
}
