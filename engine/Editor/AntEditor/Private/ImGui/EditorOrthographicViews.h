#pragma once

#if defined(_WIN32)
#include "EditorContext.h"
#include "EditorPlacement.h"
#include "EditorUI.h"
#include "EditorOrthoSurface.h"
#include "Templates/WeakPtr.h"
#include <unordered_map>

#include <array>
#include <optional>
#include <vector>

namespace Ant::Editor
{
    class EditorSceneDialogs;

    // Auxiliary views project the scene's mesh edges into the three orthogonal
    // work planes. The perspective editor camera retains its D3D12 render target.
    class EditorOrthographicViews
    {
        using Vec=Math::Vector3;
        using Point=ImVec2;
        using Id=Scene::SceneObjectId;
        struct Segment { Vec a,b; };
        struct Features
        {
            Ant::WeakPtr<Asset::StaticMeshAsset> asset;
            std::vector<Segment> edges;
            bool used=false;
        };
        struct Shape
        {
            Scene::ActorHandle handle;
            Id id;
            EditorBounds bounds;
            Vec origin;
            UI::Glyph glyph=UI::Glyph::Cube;
            ImU32 color=UI::Muted;
            bool mesh=false,simplified=false;
            std::vector<Segment> edges;
        };
        struct Ruler { Vec start,end; };
        struct Move
        {
            Guid scene;
            std::uint64_t revision;
            std::vector<EditorActorTransform> initial,current;
            Vec delta;
            Point start;
            int view,axis;
            bool active=false;
        };
    public:
        struct Rect { Point position,size; };
        Rect Layout(Point start,Point size,bool enabled);
        std::optional<int> Draw(EditorContext& context,EditorSceneDialogs& dialogs,int tool,double snap);
        void Cancel(EditorContext& context);
        [[nodiscard]] bool Active() const noexcept {return m_Active;}
        [[nodiscard]] Vec Centre() const noexcept {return m_Centre;}
        [[nodiscard]] double Span(int index) const noexcept {return m_Height[index];}
        [[nodiscard]] std::uint64_t TopologyBuilds() const noexcept {return m_TopologyBuilds;}
        void FrameSelected() {m_Focus=true;}

    private:
        void Build(EditorContext& context);
        void Fit(EditorContext& context,bool selected);
        bool DrawPane(int index,EditorContext& context,EditorSceneDialogs& dialogs,int tool,double snap);
        void Drag(EditorContext& context,EditorSceneDialogs& dialogs,int index,Point dx,
                  Vec horizontal,Vec vertical,double snap,double units);

        std::vector<Shape> m_Shapes;
        std::unordered_map<const Asset::StaticMeshAsset*,Features> m_Features;
        std::uint64_t m_AssetRevision=0,m_TopologyBuilds=0;
        Guid m_Scene;
        std::uint64_t m_Revision=0;
        std::array<Rect,3> m_Panes{};
        std::array<EditorOrthoSurface,3> m_Surfaces;
        std::array<bool,3> m_Solid{true,true,true};
        std::array<std::optional<double>,3> m_Cut{};
        void Slice(int index,const EditorContext& context);
        std::array<double,3> m_Height{24,24,24};
        std::array<std::optional<Ruler>,3> m_Ruler;
        Point m_Split{.48f,.52f};
        Vec m_Centre;
        std::optional<Move> m_Move;
        int m_Pan=-1,m_Measure=-1;
        bool m_Active=false,m_Focus=false;
    };

    void DrawEditorGrid(ImDrawList& draw,const Render::RenderCamera& camera,
                        ImVec2 minimum,ImVec2 size,bool ortho,Math::Vector3 pivot,double span);
}
#endif
