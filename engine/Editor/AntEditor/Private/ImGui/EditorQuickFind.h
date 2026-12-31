#pragma once

#if defined(_WIN32)
#include "EditorUI.h"
#include "Identifiers/SceneObjectId.h"

#include <array>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Editor
{
    class EditorContext;
    class EditorSceneDialogs;

    class EditorQuickFind
    {
    public:
        enum class Scope { All, Commands, Actors, Assets };
        struct Command
        {
            UI::Glyph glyph;
            std::string label;
            const char* keys;
            bool available;
            std::function<void()> execute;
        };

        void Request(Scope scope, std::string_view text={});
        [[nodiscard]] bool Visible() const;
        void Draw(EditorContext& context,EditorSceneDialogs& dialogs,std::span<Command> commands,bool editable);

    private:
        struct Match
        {
            Scope kind;
            UI::Glyph icon;
            std::string label, detail, type;
            std::size_t index=0;
            Ant::Scene::SceneObjectId actor;
            int score=0;
            bool recent=false;
        };
        struct Recent
        {
            Scope kind;
            std::string key;
            Ant::Scene::SceneObjectId actor;
            friend bool operator==(const Recent&,const Recent&)=default;
        };

        [[nodiscard]] static Recent Identity(const Match& row);
        void Refresh(EditorContext& context, EditorSceneDialogs& dialogs,std::span<Command> commands,bool editable);
        void Collect();
        std::optional<Scope> m_Request;
        Scope m_Mode=Scope::All;
        std::array<char,192> m_Query{};
        std::vector<Match> m_Matches;
        std::vector<std::size_t> m_Visible;
        std::vector<Recent> m_Recent;
        std::array<int,4> m_Count{};
        int m_Highlight=0,m_LastInspected=-1;
        std::optional<std::size_t> m_ThumbnailIndex;
        bool m_Refresh=true,m_Editable=false;
        std::uint64_t m_AssetRevision=0,m_WorldRevision=0,m_FolderRevision=0,m_SelectionRevision=0;
    };
}
#endif
