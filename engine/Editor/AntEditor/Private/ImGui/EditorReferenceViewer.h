#pragma once

#if defined(_WIN32)
#include "EditorAssetBrowserModel.h"

#include <array>
#include <filesystem>

namespace Ant::Editor
{
    class EditorContext;
    class EditorSceneDialogs;

    class EditorReferenceViewer final
    {
    public:
        void Draw(EditorContext& context,EditorSceneDialogs& dialogs);
    private:
        void Navigate(std::string path);
        void Refresh(const EditorAssetBrowserModel& model);
        EditorAssetGraph m_Graph;
        std::filesystem::path m_Project;
        std::uint64_t m_Revision=0;
        std::string m_Path;
        std::optional<std::size_t> m_Root;
        std::vector<std::string> m_Back,m_Forward;
        std::array<std::vector<EditorAssetGraph::Link>,2> m_Rows;
        std::array<int,2> m_First{};
        std::array<char,128> m_Filter{};
        int m_Depth=1;
        bool m_Refresh=true;
    };
}
#endif
