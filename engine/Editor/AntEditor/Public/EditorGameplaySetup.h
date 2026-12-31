#pragma once

#include "Identifiers/SceneObjectId.h"
#include "Misc/Result.h"

#include <filesystem>
#include <string>

namespace Ant::Editor
{
    class EditorContext;

    class EditorGameplaySetup final
    {
    public:
        [[nodiscard]] Ant::Status Load(const EditorContext& context);
        [[nodiscard]] Ant::Status Validate(const EditorContext& context) const;
        [[nodiscard]] Ant::Status Save(const EditorContext& context);
        bool HasGameplay() const noexcept {return !m_Bytes.empty();}
        bool HasLevel() const noexcept {return m_Found;}
        bool CanWrite() const noexcept {return m_Editable;}
        bool NeedsHudEntry() const noexcept {return !m_HudNext.empty();}
        Ant::Scene::SceneObjectId m_Player,m_Camera;
        double m_Walk=0,m_Sprint=0,m_Jump=0,m_Arm=0,m_Shoulder=0;
    private:
        void LoadPresentation(const EditorContext& context);
        std::filesystem::path m_Path,m_HudPath;
        std::string m_HudSource,m_HudNext;
        std::string m_Bytes,m_Key,m_Seed,m_SaveSlot;
        bool m_Found=false,m_Editable=false;
    };
}
