#pragma once

#if defined(_WIN32)
#include "EditorAssetViewer.h"
#include "EditorGraphEditing.h"
#include <filesystem>

#include <imgui.h>
#include <array>
#include <optional>

namespace Ant::Editor
{
    class EditorMaterialGraphPanel final
    {
    public:
        explicit EditorMaterialGraphPanel(EditorContext& context);
        void Open();
        void Saved();
        void Inspect();
        void Canvas(ImVec2 size, bool shortcuts);
        void Frame() noexcept { m_Frame=true; m_FrameGroup=false; }
        void FrameGroup() noexcept { m_Frame=true; m_FrameGroup=!m_Group.empty(); }
        [[nodiscard]] bool EditingCanvas() const noexcept
        {
            return m_Wire || m_Marquee || m_Move || m_Find || m_Group.size()>1;
        }

    private:
        using Graph=Serialization::MaterialGraph;
        using Op=Serialization::GraphOp;
        using Node=Serialization::MaterialNode;
        using Pin=Serialization::MaterialPin;

        struct Snapshot
        {
            Graph graph;
            int selected=0;
            GraphSelection selectedNodes;
            bool bound=false;
            EditorMaterialAppearance data;
        };

        struct Port
        {
            int id=0,slot=-1;
            bool operator==(const Port&) const=default;
        };

        EditorContext& m_Context;
        EditorAssetViewer& m_View;
        Graph m_Graph;
        struct Marquee
        {
            ImVec2 start;
            GraphSelection previous;
            int active=0;
            bool append=false,toggle=false;
        };
        std::optional<Marquee> m_Marquee;
        GraphSelection m_Group;
        EditorGraphClipboard m_Clipboard;
        std::filesystem::path m_ClipboardProject;
        ImVec2 m_DragStart{};
        std::array<char,128> m_Query{};
        bool m_Find=false,m_FrameGroup=false,m_Snap=false;
        int m_LocateIndex=0;
        bool m_Mini=true,m_MapPan=false;
        std::string m_Notice;
        double m_NoticeUntil=0;
        Graph::Signals m_Values;
        std::vector<Snapshot> m_Undo,m_Redo;
        std::optional<Snapshot> m_Move;
        std::optional<Port> m_Wire;
        std::array<char,96> m_Search{};
        ImVec2 m_Pan{},m_AddAt{},m_AddSize{};
        float m_Scale=1;
        int m_Selected=0,m_Drag=-1,m_SurfacePin=-1;
        bool m_Frame=true,m_Panning=false,m_Adjusting=false;
        std::string m_Message;

        [[nodiscard]] Snapshot State() const;
        bool Apply(Snapshot before,bool sliding=false);
        void History(bool redo);
        void Refresh();
        void MoveSelection(ImVec2 delta);
        void BeginConnection(Port port);
        void Connect(Port end);
        void Release(Port port);
        void Create(Op kind);
        void Remove();
        void Duplicate();
        bool Texture(Node& node);
        void Select(int id);
        void SelectMany(GraphSelection ids,int preferred);
        void Pick(int id,bool append,bool toggle);
        void Restore(Snapshot&& snapshot);
        void Copy();
        void Paste(ImVec2 position);
        void Align(bool vertical,bool distribute);
        void SelectBranch();
        void SelectionMenu(ImVec2 location);
        void FindMenu(float width,float height);
        void Arrange();
        void Insert(int pin,Op op);
        void PinMenu();
        void Palette();
    };
}
#endif
