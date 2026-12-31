#pragma once

#if defined(_WIN32)
#include "EditorContext.h"
#include <imgui.h>

namespace Ant::Editor
{
    // A cached depth/normal illustration for one drafting plane. World and GPU
    // resources are accessed only by the editor thread.
    class EditorOrthoSurface
    {
    public:
        bool Draw(EditorContext& context,ImVec2 origin,ImVec2 size,Math::Vector3 horizontal,
                  Math::Vector3 vertical,Math::Vector3 centre,double pixelsPerMetre,double nearPlane);

    private:
        ImTextureData m_Image;
        ImGuiContext* m_Owner=nullptr;
        Guid m_Scene;
        std::uint64_t m_WorldRevision=0,m_DocumentRevision=0;
        std::unordered_set<Scene::SceneObjectId> m_Hidden;
        int m_Width=0,m_Height=0;
        bool m_OverBudget=false;
        double m_Left=0,m_Top=0,m_Scale=0,m_Cut=0;

        void Raster(const EditorContext& context,Math::Vector3 horizontal,Math::Vector3 vertical);
    };
}
#endif
