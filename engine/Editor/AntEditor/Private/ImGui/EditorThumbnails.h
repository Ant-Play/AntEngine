#pragma once
#if defined(_WIN32)
#include "Templates/UniquePtr.h"
#include <imgui.h>
#include <span>
#include <string>
#include <cstdint>

namespace Ant::Editor
{
    struct EditorAssetEntry;
    class EditorAssetViewer;

    // Owned by the current renderer's ImGui context, like the template cover textures.
    class EditorThumbnails final
    {
    public:
        struct Details
        {
            std::string summary;
            std::uint64_t bytes=0;
            bool failed=false;
        };
        // Valid until the next cache mutation on this UI thread.
        [[nodiscard]] const Details* Metadata(const EditorAssetEntry& entry) const;
        EditorThumbnails();
        ~EditorThumbnails();
        void SetSources(std::span<const EditorAssetEntry> entries);
        void Flush();
        bool DrawTexture(const EditorAssetViewer& viewer,unsigned level,int channel,ImVec2 pos,ImVec2 size,bool alpha=false);
        bool Draw(const EditorAssetEntry& entry, ImVec2 pos, ImVec2 size);
    private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
}
#endif
