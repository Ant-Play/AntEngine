#pragma once

#include "SceneLightPreview.h"
#include "Identifiers/SceneObjectId.h"
#include "Misc/Result.h"
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Ant::Editor
{
    class EditorContext;

    enum class EditorLightType { Sun, Sky, Point, Spot };

    struct EditorLightRow
    {
        Render::RenderPrimitiveKey m_Key;
        Scene::SceneObjectId m_Actor, m_Component;
        std::string m_Name;
        EditorLightType m_Type{};
        Render::SceneLightValues m_Source, m_Draft;
        float m_MinRange=0;
        bool m_Enabled=true, m_Muted=false;
        bool Local() const { return m_Type==EditorLightType::Point || m_Type==EditorLightType::Spot; }
        bool Changed() const { return m_Source!=m_Draft; }
    };

    // This draft belongs to the panel and is scoped to one open scene.
    // Solo and mute only affect rendering and are never serialized.
    class EditorLightMixer final
    {
    public:
        void Refresh(const EditorContext& context);
        std::span<const EditorLightRow> Rows() const noexcept { return m_Rows; }
        std::size_t Changed() const;
        std::optional<std::size_t> Solo() const { return m_Solo; }
        void ToggleSolo(std::size_t index);
        void ToggleMute(std::size_t index);
        void Reset();
        bool Adjust(std::size_t index, Render::SceneLightValues values);
        [[nodiscard]] Ant::Status Apply(EditorContext& context);
        [[nodiscard]] SharedPtr<const Render::SceneLightPreview> Preview(const EditorContext& context);

    private:
        bool Current(const EditorContext& context) const;
        std::vector<EditorLightRow> m_Rows;
        std::optional<std::size_t> m_Solo;
        std::optional<std::uint64_t> m_Revision;
        Guid m_Scene;
        SharedPtr<const Render::SceneLightPreview> m_Layer;
    };
}
