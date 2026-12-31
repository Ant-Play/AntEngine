#pragma once

#if defined(_WIN32)
#include "EditorSequence.h"
#include "EditorSequenceKeys.h"
#include <array>
#include <imgui.h>

namespace Ant::Editor
{
    class EditorSceneDialogs;
    void DrawSequenceDetails(EditorContext& context,EditorSceneDialogs& dialogs);
    class EditorSequencePanel
    {
    public:
        void Toggle(EditorContext& context,EditorSceneDialogs& dialogs);
        [[nodiscard]] float Height(const EditorContext& context,const EditorSceneDialogs& dialogs,
                                   const ImGuiViewport& viewport) const;
        void Draw(EditorContext& context,EditorSceneDialogs& dialogs,const ImGuiViewport& viewport,float height);
        [[nodiscard]] bool OwnsKeyboard(const EditorContext& context) const;

    private:
        enum class Gesture { None, Scrub, Move, Pan, Marquee };
        enum class Menu { None, Row, Key, Marker, Settings };
        void Canvas(EditorContext& context,ImVec2 size);
        void Actions(EditorContext& context);
        void BeginEdit(EditorSequence& session);
        void EditKey(EditorContext& context);
        void Report(Status status);
        void Jump(EditorSequence& session,int direction);
        void ChooseLeader();
        void Complete(EditorSequence& session,Status status,bool seek=true);
        void Slide(EditorSequence& session,int distance,bool copy);
        void SyncKeys(const EditorSequence& session);
        EditorSequenceKeys m_Group;
        EditorSequenceKeys::Selection m_BeforeBox;
        ImVec2 m_Box{};
        bool m_BoxAdd=false,m_Fits=true;
        std::size_t m_KeyRevision=0;
        void Marker(EditorSequence& session);
        void Export(EditorContext& context);
        void Toolbar(EditorContext& context,EditorSceneDialogs& dialogs,float width);
        std::string m_Issue;
        Guid m_Scene;
        float m_WantedHeight=0, m_Zoom=1, m_Start=0;
        int m_Offset=0,m_Row=-1,m_Key=-1,m_To=-1,m_Marker=-1;
        int m_End=0,m_Fps=0,m_In=0,m_Out=0;
        bool m_StartExport=false,m_Movie=false;
        int m_OutputPreset=1,m_CustomSize[2]={1920,1080};
        double m_PanStart=0;
        bool m_Duplicate=false, m_EditKey=false, m_EditMarker=false;
        bool m_NewKey=false;
        Gesture m_Gesture=Gesture::None;
        Menu m_Menu=Menu::None;
        std::array<char,128> m_Name{};
        std::array<double,9> m_Values{};
        Render::SequenceKey m_Draft;
    };
}
#endif
