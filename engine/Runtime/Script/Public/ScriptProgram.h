#pragma once

#include "Math/Vector.h"
#include "Misc/Result.h"
#include "ScriptBackend.h"
#include "Templates/SharedPtr.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Asset
{
    class AssetImporter;
}

namespace Ant::Script
{
    inline constexpr std::string_view ScriptBytecodeMagic = "ANTBC";
    inline constexpr std::uint8_t LegacyScriptProgramVersion = 1;
    inline constexpr std::uint8_t ScriptProgramVersion = 2;

    [[nodiscard]] constexpr bool IsSupportedScriptProgramVersion(int version) noexcept
    {
        return version >= LegacyScriptProgramVersion && version <= ScriptProgramVersion;
    }

    enum class ScriptEvent : std::uint8_t
    {
        BeginPlay = 0,
        Tick = 1,
        EndPlay = 2,
    };

    enum class ScriptOpcode : std::uint8_t
    {
        TranslateRoot = 1,
        SetRootPosition = 2,
        MoveRootPerSecond = 3,
        RotateRootPerSecond = 4,
    };

    struct ScriptNativeBinding final
    {
        std::string_view m_Name;
        ScriptOpcode m_Opcode;
        std::uint8_t m_AllowedEvents;
        std::uint8_t m_MinimumVersion;

        [[nodiscard]] bool Supports(ScriptEvent event) const noexcept;
    };

    [[nodiscard]] std::optional<ScriptEvent> FindScriptEvent(std::string_view name) noexcept;
    [[nodiscard]] const ScriptNativeBinding* FindScriptBinding(std::string_view name) noexcept;

    // An instruction starts with the event in its high nibble and the binding in its low nibble.
    [[nodiscard]] constexpr std::uint8_t EncodeScriptInstructionHeader(ScriptEvent event, ScriptOpcode opcode) noexcept
    {
        return static_cast<std::uint8_t>((static_cast<std::uint8_t>(event) << 4) | static_cast<std::uint8_t>(opcode));
    }

    struct ScriptInstruction final
    {
        ScriptEvent m_Event;
        ScriptOpcode m_Opcode;
        Ant::Math::Vector3 m_Operand;
    };

    struct ScriptProgram final
    {
        std::vector<ScriptInstruction> m_Instructions;
    };

    struct ScriptExecutionSummary final
    {
        std::array<std::uint64_t, 3> m_Events{};
        std::array<std::uint64_t, 3> m_Translations{};
        std::array<std::uint64_t, 3> m_Rotations{};
        Ant::Math::Vector3 m_LastPosition{};
        bool m_bWroteTransform = false;
    };

    // Script source is compiled outside the game executable. The runtime decodes fixed-size instructions.
    [[nodiscard]] Ant::Result<ScriptProgram, std::string> DecodeScriptProgram(std::string_view bytes);
    void RegisterScriptProgramLoader(Ant::Asset::AssetImporter& importer);

    class BytecodeScriptBackend final : public IScriptBackend
    {
    public:
        explicit BytecodeScriptBackend(Ant::SharedPtr<const ScriptProgram> program);

        [[nodiscard]] const ScriptExecutionSummary& GetSummary() const noexcept;

        void OnCreate(ScriptContext&) override {}
        void OnBeginPlay(ScriptContext& context) override;
        void OnTick(ScriptContext& context, double deltaSeconds) override;
        void OnEndPlay(ScriptContext& context) override;
        void OnDestroy(ScriptContext&) override {}

    private:
        void Execute(ScriptEvent event, ScriptContext& context, double deltaSeconds);

        Ant::SharedPtr<const ScriptProgram> m_Program;
        ScriptExecutionSummary m_Summary;
    };
}
