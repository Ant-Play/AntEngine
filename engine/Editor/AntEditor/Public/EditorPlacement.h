#pragma once

#include "ActorHandle.h"
#include "Identifiers/SceneObjectId.h"
#include "Math/Geometry.h"
#include "Math/Transform.h"
#include "Misc/Result.h"
#include "AssetReference.h"
#include "Templates/SharedPtr.h"
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Asset { class StaticMeshAsset; }

namespace Ant::Editor
{
    class EditorContext;

    struct PlacementTool
    {
        const char* name;
        const char* category;
        const char* source;
        enum class Type { Mesh, Assembly, Light, Camera, Empty } type;
        bool collision=false;
    };
    std::span<const PlacementTool> PlacementTools();

    struct EditorSurfaceHit
    {
        Ant::Scene::ActorHandle m_Actor;
        Ant::Scene::SceneObjectId m_Component;
        Ant::Math::Vector3 m_Point{};
        Ant::Math::Vector3 m_Normal{0,0,1};
        double m_Distance=0;
        std::size_t m_FirstIndex=0;
    };
    [[nodiscard]] EditorSurfaceHit PickEditorSurface(const EditorContext&,const Ant::Math::Ray&,
        double distance,bool includeLocked=true);
    [[nodiscard]] Asset::AssetReference PickedMaterial(const EditorContext& context,const EditorSurfaceHit& hit);
    struct EditorBounds
    {
        Ant::Math::Vector3 centre{};
        Ant::Math::Vector3 extent{};
        bool valid=false;
        void Include(Ant::Math::Vector3 p);
        void Include(const EditorBounds& box);
        [[nodiscard]] std::array<Ant::Math::Vector3,8> Corners() const;
    };

    EditorBounds ActorBounds(const EditorContext&,Ant::Scene::ActorHandle);
    EditorBounds SelectionBounds(const EditorContext&);

    struct SelectionAxes
    {
        std::array<double,9> values{};
        std::array<bool,9> mixed{};
    };
    // XYZ position, XYZ rotation in degrees, XYZ scale. A drag is relative, typed values are absolute.
    SelectionAxes ReadSelectionAxes(const EditorContext& context);
    Ant::Status PreviewSelectionAxis(EditorContext& context,int cell,double value,bool relative,bool uniform=false);
    Ant::Status PasteSelectionTransform(EditorContext& context,const Ant::Math::Transform& source,int row=-1);
    Ant::Status WriteSelectionAxis(EditorContext& context,int cell,double value,bool relative,bool uniform=false);
    Ant::Status ResetSelectionRow(EditorContext& context,int row);
    [[nodiscard]] Ant::Status SnapSelectionToFloor(EditorContext& context);
    enum class SelectionRule { All, Invert, SameMesh, SameMaterial };
    [[nodiscard]] Ant::Status SelectEditableActors(EditorContext& context,SelectionRule rule);
    enum class ArrangeRule { Min, Centre, Max, EvenCentres, EvenGaps };
    [[nodiscard]] Ant::Status ArrangeSelection(EditorContext& context,unsigned axis,ArrangeRule rule);

    struct EditorPlacement
    {
        std::string label;
        std::string component;
        Ant::Asset::AssetReference mesh;
        std::vector<Ant::Math::Transform> parts;
        EditorBounds local;
        bool collision=false;
        SharedPtr<const Asset::StaticMeshAsset> geometry;
        [[nodiscard]] Ant::Math::Transform Pose(Ant::Math::Vector3 hit,Ant::Math::Vector3 normal,
            double snap,bool align,double yaw,double scale=1) const;
        [[nodiscard]] Ant::Status Commit(EditorContext&,const Ant::Math::Transform&) const;
    };
    // Accept the name of a registered placement tool or a logical mesh path.
    [[nodiscard]] Ant::Result<EditorPlacement,std::string> MakePlacement(EditorContext&,std::string_view);
}
