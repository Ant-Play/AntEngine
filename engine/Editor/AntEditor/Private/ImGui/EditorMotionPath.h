#pragma once
#if defined(_WIN32)
#include "EditorPlacement.h"
#include "EditorSequence.h"
#include <imgui.h>

namespace Ant::Editor
{
    class EditorMotionPath final
    {
        struct Span
        {
            Math::Vector3 a,b;
            bool cut=false;
        };

    public:
        void Update(const EditorContext& context,int track);
        const EditorBounds& Bounds() const noexcept {return m_Bounds;}
        bool RotationGuide() const noexcept {return !m_Probe.IsNearlyZero();}
        bool Draw(EditorSequence& sequence,const Render::RenderCamera& view,ImDrawList& draw,
                  ImVec2 minimum,ImVec2 size,bool hover) const;

    private:
        Ant::Guid m_Scene;
        Math::Vector3 Position(const Render::SequenceKey& cue) const;
        Math::Vector3 m_Probe{};
        std::size_t m_Revision=0;
        std::uint64_t m_World=0, m_Assets=0;
        int m_Track=-1;
        EditorBounds m_Bounds;
        std::vector<Render::SequenceKey> m_Cues;
        std::vector<Span> m_Travel;
    };
}
#endif
