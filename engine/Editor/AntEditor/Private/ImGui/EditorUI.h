#pragma once

#if defined(_WIN32)
#include "EditorAppearance.h"
#include <imgui.h>
#include <string_view>

namespace Ant::Editor::UI
{
    inline thread_local ImU32 Canvas=IM_COL32(16,18,22,255), Surface=IM_COL32(34,37,43,255);
    inline thread_local ImU32 Layer=IM_COL32(48,53,61,255), Field=IM_COL32(23,26,31,255);
    inline thread_local ImU32 Hover=IM_COL32(60,69,83,255), Border=IM_COL32(56,62,72,255);
    inline thread_local ImU32 Ink=IM_COL32(238,242,247,255), Muted=IM_COL32(165,176,192,255);
    inline thread_local ImU32 Header=IM_COL32(40,44,51,255), DividerInk=IM_COL32(12,14,17,255);
    inline thread_local ImU32 Caption=IM_COL32(204,213,228,255), Strip=IM_COL32(25,28,33,255);
    inline thread_local ImU32 Accent=IM_COL32(80,163,255,255), Deep=IM_COL32(22,47,76,255);
    inline thread_local ImU32 Selection=IM_COL32(34,80,135,255), PrimaryText=IM_COL32(134,199,255,255);
    inline thread_local ImU32 PrimaryButton=IM_COL32(32,107,203,255), ActiveHover=IM_COL32(36,100,173,255);
    inline thread_local ImU32 Hairline=IM_COL32(255,255,255,21);
    constexpr ImU32 Blue=IM_COL32(117,192,255,255), Amber=IM_COL32(246,185,100,255);
    constexpr ImU32 Red=IM_COL32(255,123,119,255), Violet=IM_COL32(192,154,255,255);
    constexpr ImU32 Lime=IM_COL32(112,221,162,255), Sea=IM_COL32(97,216,209,255);

    enum class Glyph
    {
        Mark, Cube, Camera, Sun, Sky, Bulb, Layers, Folder, FolderOpen, Clock, Panel, Scene,
        Save, Undo, Redo, Add, Plus, More, Arrow, Search, Chevron, Next, Grid, List, Import, Refresh,
        Play, Pause, Step, Stop, Select, Move, Rotate, Scale, Snap, Globe, Settings, Eye, Maximize, Minimize,
        Focus, Copy, Trash, Rename, Mesh, Material, Texture, File, Check, Close, Person, Crosshair, Key, Star, Lock, Unlock, EyeOff, LightCone, Ball, Cylinder, Plane, Pointer, Compass, Dots, Bolt, Pivot, Magnet, History, Sequence, Flag, PrevKey, NextKey, GraphNodes, AddActor, Mode, Drawer, Console, Inspector, Outliner, Bookmark, UserSettings,
        Hierarchy, Project, AssetStack, Branch, Split, Lens, Ruler, Filter, Axis, Anchor, Pin, Locate, Brush, BookmarkFilled,
        Compare, Pulse, Package, Preferences, SelectBox, CameraFrame, Timeline, Partition, Stack, Orbit, Note, FolderTree, PinOff
    };
    enum class Fill { Quiet, Raised, Active, Primary, Danger, Run };

    struct AccentSet {ImU32 edge,text,base,button,hover,well;};
    [[nodiscard]] AccentSet AccentColors(int index);
    void ApplyTheme(const EditorAppearance& settings={});
    ImFont* Strong();
    void Icon(ImDrawList& d, Glyph glyph, ImVec2 centre, float size, ImU32 color);
    void Text(ImDrawList& d, ImVec2 p, float size, ImU32 color, const char* text,
              bool strong=false, float maxWidth=0);
    bool Tool(const char* id, Glyph glyph, const char* label, const char* hint,
              Fill fill=Fill::Quiet, float width=0, float height=27);
    // Labeled tools reserve a real cursor target even when the caption is hidden.
    bool Action(const char* id, Glyph glyph, const char* label, const char* hint, ImU32 tint=Ink,
                Fill fill=Fill::Quiet, float width=0, bool arrow=false, float height=30);
    void Keycap(ImDrawList& d,ImVec2 p,const char* key,float width,ImU32 background=Layer);
    void Divider(float h=19);
    // Draw the single-pane title when the native tab strip is collapsed.
    void PaneHeading(Glyph glyph,const char* title,const char* context=nullptr);
    void ModelIcon(ImDrawList& draw,std::string_view name, ImVec2 center,float scale);
    bool ValueSlider(const char* label,float* value,float minimum,float maximum,const char* format,
                     ImGuiSliderFlags flags=0);
    bool ValueSlider(const char* label,int* value,int minimum,int maximum,const char* format,
                     ImGuiSliderFlags flags=0);
    bool Search(const char* id, char* buffer, size_t capacity, const char* hint, float width, bool focus=false);
}
#endif
