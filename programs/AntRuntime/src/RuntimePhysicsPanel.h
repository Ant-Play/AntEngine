#pragma once

#include "DebugUIPanel.h"
#include "DebugUISystem.h"

namespace Ant::Game
{
    class GameInstance;

    class RuntimePhysicsPanel final : public DebugUI::IDebugUIPanel
    {
      public:
        RuntimePhysicsPanel(const GameInstance& game, bool motion);
        std::string_view GetName() const noexcept override { return "Physics"; }
        void Draw(const DebugUI::DebugUIFrameContext& context) override;
        DebugUI::DebugUISystem m_Ui;
      private:
        const GameInstance& m_Game;
        bool m_bMotion;
    };
}
