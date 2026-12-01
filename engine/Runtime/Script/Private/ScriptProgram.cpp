#include "ScriptProgram.h"

#include "AssetImporter.h"
#include "ScriptContext.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace Ant::Script
{
    namespace
    {
        constexpr std::size_t HeaderSize = ScriptBytecodeMagic.size() + 1;
        constexpr std::size_t InstructionSize = 13;
        constexpr std::size_t MaxInstructions = 4096;
        constexpr std::uint8_t RootPositionBindingVersion = 2;
        constexpr std::string_view RootTransform = "Root.RelativeTransform";

        constexpr std::array<std::string_view, 3> EventNames{ "BeginPlay", "Tick", "EndPlay" };

        constexpr std::uint8_t EventBit(ScriptEvent event) noexcept
        {
            const auto index = static_cast<std::uint8_t>(event);
            return index < EventNames.size() ? static_cast<std::uint8_t>(1u << index) : std::uint8_t{0};
        }

        constexpr std::uint8_t AllEvents =
            EventBit(ScriptEvent::BeginPlay) | EventBit(ScriptEvent::Tick) | EventBit(ScriptEvent::EndPlay);

        using Ant::Math::Quaternion;
        using Ant::Math::Transform;
        using Ant::Math::Vector3;

        bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.X()) && std::isfinite(value.Y()) && std::isfinite(value.Z());
        }

        bool SetPosition(Transform& transform, const Vector3& position)
        {
            if (!IsFinite(position))
            {
                return false;
            }
            transform.SetPosition(position);
            return true;
        }

        struct Binding final
        {
            ScriptNativeBinding m_Description;
            bool (*m_Invoke)(Transform& transform, const Vector3& operand, double deltaSeconds);
            bool m_bUsesDeltaSeconds = false;
            bool m_bWritesRotation = false;
        };

        // Only these operations can act on Root.RelativeTransform. The compiler
        // consumes the same operand and lifecycle contract as the runtime.
        constexpr std::array NativeBindings{
            Binding{
                { "TranslateRoot", ScriptOpcode::TranslateRoot, AllEvents, LegacyScriptProgramVersion },
                [](Transform& transform, const Vector3& offset, double)
                {
                    return SetPosition(transform, transform.GetPosition() + offset);
                },
            },
            Binding{
                { "SetRootPosition", ScriptOpcode::SetRootPosition, AllEvents, RootPositionBindingVersion },
                [](Transform& transform, const Vector3& target, double) { return SetPosition(transform, target); },
            },
            Binding{
                { "MoveRootPerSecond", ScriptOpcode::MoveRootPerSecond, EventBit(ScriptEvent::Tick), RootPositionBindingVersion },
                [](Transform& transform, const Vector3& velocity, double deltaSeconds)
                {
                    return SetPosition(transform, transform.GetPosition() + velocity * deltaSeconds);
                },
                true,
            },
            Binding{
                { "RotateRootPerSecond", ScriptOpcode::RotateRootPerSecond, EventBit(ScriptEvent::Tick), RootPositionBindingVersion },
                [](Transform& transform, const Vector3& velocity, double deltaSeconds)
                {
                    const double speed = velocity.Length();
                    const double angle = speed * deltaSeconds;
                    if (!std::isfinite(angle))
                    {
                        return false;
                    }
                    if (angle != 0.0)
                    {
                        // XYZ are roll, pitch and yaw axes in parent space, as
                        // used by the editor transform gizmo and TRotator.
                        const auto delta = Quaternion::FromAxisAngleDegrees(velocity / speed, std::fmod(angle, 360.0));
                        transform.SetRotation((delta * transform.GetRotation()).Normalized());
                    }
                    return true;
                },
                true,
                true,
            },
        };

        const Binding* FindBinding(ScriptOpcode opcode) noexcept
        {
            const auto found = std::ranges::find_if(NativeBindings, [opcode](const Binding& entry)
            {
                return entry.m_Description.m_Opcode == opcode;
            });
            return found == NativeBindings.end() ? nullptr : &*found;
        }

        float ReadFloat(std::string_view bytes, std::size_t offset)
        {
            std::uint32_t value = 0;
            for (unsigned int byte = 0; byte < 4; ++byte)
            {
                value |= static_cast<std::uint32_t>(
                    static_cast<unsigned char>(bytes[offset + byte])) << (byte * 8);
            }
            return std::bit_cast<float>(value);
        }
    }

    bool ScriptNativeBinding::Supports(ScriptEvent event) const noexcept
    {
        return (m_AllowedEvents & EventBit(event)) != 0;
    }

    std::optional<ScriptEvent> FindScriptEvent(std::string_view name) noexcept
    {
        const auto found = std::ranges::find(EventNames, name);
        if (found == EventNames.end())
        {
            return std::nullopt;
        }
        return static_cast<ScriptEvent>(found - EventNames.begin());
    }

    const ScriptNativeBinding* FindScriptBinding(std::string_view name) noexcept
    {
        const auto found = std::ranges::find_if(NativeBindings, [name](const Binding& entry)
        {
            return entry.m_Description.m_Name == name;
        });
        return found == NativeBindings.end() ? nullptr : &found->m_Description;
    }

    Ant::Result<ScriptProgram, std::string> DecodeScriptProgram(std::string_view bytes)
    {
        using Result = Ant::Result<ScriptProgram, std::string>;
        if (bytes.size() < HeaderSize || !bytes.starts_with(ScriptBytecodeMagic))
        {
            return Result::Failure("invalid script bytecode signature");
        }
        const auto version = static_cast<unsigned char>(bytes[ScriptBytecodeMagic.size()]);
        if (!IsSupportedScriptProgramVersion(version))
        {
            return Result::Failure("unsupported script bytecode version");
        }

        const auto body = bytes.substr(HeaderSize);
        if (body.empty() || body.size() % InstructionSize != 0 ||
            body.size() / InstructionSize > MaxInstructions)
        {
            return Result::Failure("invalid script bytecode length");
        }

        ScriptProgram program;
        program.m_Instructions.reserve(body.size() / InstructionSize);
        for (std::size_t offset = 0; offset < body.size(); offset += InstructionSize)
        {
            const auto header = static_cast<unsigned char>(body[offset]);
            const auto event = static_cast<ScriptEvent>(header >> 4);
            const auto opcode = static_cast<ScriptOpcode>(header & 0x0f);
            const auto* binding = FindBinding(opcode);
            const auto location = [&] { return " at byte " + std::to_string(HeaderSize + offset); };
            if (binding == nullptr || binding->m_Description.m_MinimumVersion > version)
            {
                return Result::Failure("unknown script opcode for bytecode version" + location());
            }
            if (!binding->m_Description.Supports(event))
            {
                return Result::Failure("invalid script event for native binding" + location());
            }

            const Ant::Math::Vector3 operand(
                ReadFloat(body, offset + 1), ReadFloat(body, offset + 5), ReadFloat(body, offset + 9));
            if (!IsFinite(operand))
            {
                return Result::Failure("nonfinite script operand" + location());
            }
            program.m_Instructions.push_back({ event, opcode, operand });
        }
        return Result::Success(std::move(program));
    }

    void RegisterScriptProgramLoader(Ant::Asset::AssetImporter& importer)
    {
        using namespace Ant::Asset;
        importer.Register(AssetType::Script, ".antbc", [](const AssetImportRequest& request)
        {
            auto content = request.ReadText();
            if (!content)
            {
                return AssetImportResult{ .m_ErrorMessage = content.GetError() };
            }
            auto program = DecodeScriptProgram(content.GetValue());
            if (!program)
            {
                return AssetImportResult{ .m_ErrorMessage = program.GetError() };
            }
            LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = AssetType::Script;
            loaded.m_ScriptProgram = Ant::MakeShared<ScriptProgram>(std::move(program.GetValue()));
            return AssetImportResult{ .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
        });
    }

    BytecodeScriptBackend::BytecodeScriptBackend(Ant::SharedPtr<const ScriptProgram> program)
        : m_Program(std::move(program))
    {
    }

    const ScriptExecutionSummary& BytecodeScriptBackend::GetSummary() const noexcept
    {
        return m_Summary;
    }

    void BytecodeScriptBackend::OnBeginPlay(ScriptContext& context)
    {
        Execute(ScriptEvent::BeginPlay, context, 0.0);
    }

    void BytecodeScriptBackend::OnTick(ScriptContext& context, double deltaSeconds)
    {
        Execute(ScriptEvent::Tick, context, deltaSeconds);
    }

    void BytecodeScriptBackend::OnEndPlay(ScriptContext& context)
    {
        Execute(ScriptEvent::EndPlay, context, 0.0);
    }

    void BytecodeScriptBackend::Execute(ScriptEvent event, ScriptContext& context, double deltaSeconds)
    {
        const auto index = static_cast<std::size_t>(event);
        ++m_Summary.m_Events[index];
        const std::string path(RootTransform);
        for (const ScriptInstruction& instruction : m_Program->m_Instructions)
        {
            if (instruction.m_Event != event)
            {
                continue;
            }

            const auto* binding = FindBinding(instruction.m_Opcode);
            if (binding == nullptr || !binding->m_Description.Supports(event))
            {
                context.ReportError("invalid native binding for script event");
                return;
            }
            if (binding->m_bUsesDeltaSeconds && (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0))
            {
                context.ReportError(std::string(binding->m_Description.m_Name) +
                    " requires finite, nonnegative deltaSeconds");
                return;
            }

            const auto current = context.ReadProperty(path);
            if (!current.m_bSuccess)
            {
                context.ReportError(current.m_Message);
                return;
            }

            auto transform = current.m_Value.AsTransform();
            if (!binding->m_Invoke(transform, instruction.m_Operand, deltaSeconds))
            {
                context.ReportError(std::string(binding->m_Description.m_Name) + " produced a nonfinite transform");
                return;
            }

            const auto write = context.WriteProperty(path, Ant::Reflection::PropertyValue::FromTransform(transform));
            if (!write.m_bSuccess)
            {
                context.ReportError(write.m_Message);
                return;
            }
            const auto observed = context.ReadProperty(path);
            if (!observed.m_bSuccess ||
                !observed.m_Value.AsTransform().GetPosition().Equals(transform.GetPosition(), 0.0) ||
                !observed.m_Value.AsTransform().GetRotation().Equals(transform.GetRotation(), 1.0e-12))
            {
                context.ReportError(std::string(binding->m_Description.m_Name) + " did not update Root.RelativeTransform");
                return;
            }

            auto& writes = binding->m_bWritesRotation ? m_Summary.m_Rotations : m_Summary.m_Translations;
            ++writes[index];
            m_Summary.m_LastPosition = observed.m_Value.AsTransform().GetPosition();
            m_Summary.m_bWroteTransform = true;
        }
    }
}
