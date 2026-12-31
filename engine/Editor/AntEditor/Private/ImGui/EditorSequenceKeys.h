#pragma once

#include "EditorSequence.h"
#include <set>
#include <utility>
#include <vector>

namespace Ant::Editor
{
    // Rows are transient UI positions. Clipboard records use binding IDs so
    // moving a track never redirects a paste onto another actor.
    class EditorSequenceKeys
    {
        using Clip=Render::LevelSequence;
        struct Saved
        {
            Scene::SceneObjectId actor;
            Render::SequenceKey key;
        };

    public:
        using Point=std::pair<int,int>;
        using Selection=std::set<Point>;
        Selection selected;

        void All(const Clip& clip,int track=-1);
        [[nodiscard]] bool Fits(const Clip& clip,int shift,bool duplicate) const;
        [[nodiscard]] bool HasClipboard(const Clip& clip) const;
        [[nodiscard]] Status Slide(EditorSequence& session,int shift,bool duplicate);
        [[nodiscard]] Status Copy(const Clip& clip);
        [[nodiscard]] Status Paste(EditorSequence& session,int frame);
        [[nodiscard]] Status Remove(EditorSequence& session);
        [[nodiscard]] Status Interpolate(EditorSequence& session,Render::SequenceInterpolation mode);

    private:
        std::vector<Saved> m_Clipboard;
        Ant::Guid m_Source;
        [[nodiscard]] Status Collect(const Clip& clip,std::vector<Saved>& entries) const;
        [[nodiscard]] Status Insert(EditorSequence& session,const std::vector<Saved>& keys,int shift,bool replaceSelection);
    };
}
