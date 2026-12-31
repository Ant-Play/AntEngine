#pragma once

#include "AssetHandle.h"
#include "MaterialAsset.h"
#include "MaterialGraph.h"
#include "EditorAssetBrowserModel.h"
#include "Math/Vector.h"
#include "RenderCamera.h"
#include "RenderAssetResolver.h"
#include "Templates/UniquePtr.h"

#include <optional>
#include <array>
#include <string>

namespace Ant::Scene { class World; }

namespace Ant::Editor
{
    class EditorContext;
    enum class MaterialShape { Sphere, Box, Cylinder, Plane, Selected };
    enum class StudioLight { Neutral, Soft, Warm, Cool };

    struct EditorMaterialAppearance
    {
        std::array<float,4> color{1,1,1,1};
        float metallic=0,roughness=.5f,normalScale=1;
        std::array<float,3> emissive{};
        float specular=1,coat=0,coatRoughness=0;
        std::array<Ant::Asset::AssetReference,3> textures;
        Ant::Asset::MaterialOverride inherit=Ant::Asset::MaterialOverride::None;
        bool operator==(const EditorMaterialAppearance&) const noexcept =default;
    };

    // Owns an isolated inspection world and its asset acquisition. Navigation
    // requests are processed between frames so a submitted scene never holds a
    // pointer to an object destroyed by one of its own ImGui callbacks.
    class EditorAssetViewer final
    {
    public:
        explicit EditorAssetViewer(EditorContext& context);
        ~EditorAssetViewer();
        EditorAssetViewer(const EditorAssetViewer&)=delete;
        EditorAssetViewer& operator=(const EditorAssetViewer&)=delete;

        [[nodiscard]] bool IsDirty() const noexcept;
        [[nodiscard]] bool Editable() const noexcept;
        [[nodiscard]] bool GraphEditable() const noexcept;
        [[nodiscard]] std::string_view GraphSource() const noexcept;
        [[nodiscard]] Serialization::MaterialGraph ReadGraph() const;
        [[nodiscard]] Ant::Status PreviewGraph(const Serialization::MaterialGraph& graph);
        [[nodiscard]] Ant::Status FlattenGraph();
        bool m_ShowGraph=false;
        [[nodiscard]] EditorMaterialAppearance Appearance() const;
        [[nodiscard]] Ant::Status PreviewMaterial(const EditorMaterialAppearance& values);
        [[nodiscard]] Ant::Status InheritAppearance();
        [[nodiscard]] Ant::Status SaveMaterial();
        void RevertMaterial();
        // In-level previews substitute just the selected material binding. The
        // asset manager and authored components continue to own the saved data.
        struct LevelMaterial
        {
            Asset::AssetHandle handle;
            Ant::SharedPtr<Asset::MaterialAsset> surface;
        };
        [[nodiscard]] LevelMaterial LevelOverride() const noexcept;
        [[nodiscard]] bool InLevel() const noexcept;
        [[nodiscard]] Status SetLevelPreview(bool enabled);
        void RequestLevelPreview(bool enabled);
        [[nodiscard]] std::size_t UserCount() const noexcept;
        [[nodiscard]] std::string_view UserLabel(std::size_t index) const noexcept;
        [[nodiscard]] std::optional<std::size_t> FocusedUser() const noexcept;
        bool FrameUser(std::size_t index);
        void OrbitLevel(float dx,float dy,float wheel);
        void CompareSaved(bool enabled) noexcept;
        [[nodiscard]] bool ComparingSaved() const noexcept;

        [[nodiscard]] bool IsNavigating() const {return m_Request.has_value();}
        [[nodiscard]] bool HasSavePrompt() const {return IsDirty() && IsNavigating();}
        void CancelNavigation() {m_Request.reset();m_CloseActive=false;}
        [[nodiscard]] bool Active() const noexcept { return m_State!=nullptr; }
        // Inactive tabs retain only navigation state. They never own a resource
        // lease, world, GPU descriptor, or an unconfirmed material edit.
        struct Tab
        {
            std::string path,label,id;
            Asset::AssetType type=Asset::AssetType::Unknown;
            float yaw=145,elevation=13,zoom=1,exposure=0,angle=10,strength=4.8f,rate=1;
            bool floor=true,graph=false,hasPose=false,level=false;
            std::size_t clip=0;
            double seconds=0;
            Math::Vector3 offset{};
            MaterialShape shape=MaterialShape::Sphere;
            StudioLight rig=StudioLight::Neutral;
            Asset::AssetReference custom;
        };
        [[nodiscard]] std::span<const Tab> Tabs() const noexcept {return m_Tabs;}
        [[nodiscard]] Status RememberTab(std::string_view path);
        void RequestLevel();
        void CloseTab(std::string_view path);
        enum class Direction { Previous, Next };
        void CycleTab(Direction direction);
        void MoveTab(std::string_view path,std::string_view neighbour);
        void Request(std::string path);
        void RequestClose();
        void Reset();
        [[nodiscard]] Ant::Status Open(std::string_view assetPath);
        [[nodiscard]] Ant::Status Advance(double seconds);
        [[nodiscard]] const Ant::Scene::World& World() const noexcept;
        [[nodiscard]] const Ant::Asset::IRenderAssetResolver* OverrideResolver() const noexcept;
        [[nodiscard]] const Ant::Render::RenderCamera& Camera() const noexcept;
        [[nodiscard]] const EditorAssetEntry& Entry() const noexcept;
        [[nodiscard]] const Ant::Asset::StaticMeshAsset* Mesh() const noexcept;
        [[nodiscard]] const Ant::Asset::TextureAsset* Texture() const noexcept;
        [[nodiscard]] const Ant::Asset::MaterialAsset* Material() const noexcept;
        [[nodiscard]] std::uint64_t Revision() const noexcept { return m_Revision; }
        [[nodiscard]] double Radius() const noexcept;
        [[nodiscard]] std::size_t Clip() const noexcept;
        [[nodiscard]] double Time() const noexcept;
        [[nodiscard]] Ant::Status Sample(std::size_t clip,double time);

        void Reframe();
        void UpdateCamera(float width,float height);
        void Pan(float x,float y);
        [[nodiscard]] MaterialShape Shape() const noexcept;
        [[nodiscard]] StudioLight LightPreset() const noexcept;
        [[nodiscard]] bool CanPreviewSelection() const noexcept;
        [[nodiscard]] Status SetShape(MaterialShape shape);
        [[nodiscard]] Status SetLightPreset(StudioLight rig);
        void SetKeyLight(float angle,float intensity);
        void ShowFloor(bool enabled);
        [[nodiscard]] bool HasFloor() const noexcept;
        float m_Yaw=145.f, m_Elevation=13.f, m_Zoom=1, m_Exposure=0;
        float m_LightAngle=40, m_KeyStrength=5.f;
        bool m_Animate=false, m_Turntable=false,m_NativeTexture=false;
        float m_PlayRate=1;
        std::string m_Error;
    private:
        [[nodiscard]] Asset::AssetHandle SelectedMesh() const noexcept;
        [[nodiscard]] Status UseShape(MaterialShape shape,Asset::AssetHandle selected);
        [[nodiscard]] Ant::Status PreviewSurface(const EditorMaterialAppearance& values);
        [[nodiscard]] Ant::SharedPtr<Asset::StaticMeshAsset> StudioGeometry(MaterialShape shape);
        struct Session;
        EditorContext& m_Context;
        Ant::UniquePtr<Session> m_State;
        // Keep only the procedural meshes. Selected assets must resolve against the live manager.
        Ant::SharedPtr<Asset::StaticMeshAsset> m_Sweep;
        std::array<Ant::SharedPtr<Asset::StaticMeshAsset>,static_cast<std::size_t>(MaterialShape::Selected)> m_Shapes;
        Tab& Remember(const EditorAssetEntry& entry);
        void SnapshotTab();
        std::vector<Tab> m_Tabs;
        bool m_CloseActive=false;
        std::optional<std::string> m_Request;
        std::optional<bool> m_LevelRequest;
        std::uint64_t m_Revision=0;
    };
}
