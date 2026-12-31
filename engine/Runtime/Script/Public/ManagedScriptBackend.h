#pragma once

#include "ScriptBackend.h"
#include "Templates/SharedPtr.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace Ant::Script
{
    inline constexpr std::uint32_t ManagedScriptAbiVersion = 1;

    enum class ManagedEvent : std::uint32_t
    {
        Create,
        BeginPlay,
        Tick,
        EndPlay,
        Destroy,
        Interact,
        TriggerEnter,
        TriggerLeave,
        Prompt,
        CountLiveComponents
    };

    enum class ManagedCommand : std::uint32_t
    {
        IsAlive,
        FindActor,
        DestroyActor,
        TranslateActor,
        SetBlocking,
        RequestScene,
        ReadState,
        WriteState,
        SaveCheckpoint,
        Emit,
        SetPrompt,
        RemoveComponent,
        PrefetchScene,
        CancelPrefetch,
        SpawnPrefab,
        ReadInt32,
        WriteInt32,
        ReadDouble,
        WriteDouble,
        ReadObjectReference,
        WriteObjectReference,
        PlayAnimation,
        SetHeading,
        Player,
        ReadPosition,
        SeekAnimation,
        BeginView,
        EndView,
        HasView,
        QueueCheckpoint,
        SetLocalMeshRotation,
        PrepareForMotion,
        ShowMessage
    };

    struct ManagedActorHandle final
    {
        std::uint64_t m_Scene = 0;
        std::uint32_t m_Index = 0;
        std::uint32_t m_Generation = 0;
    };

    struct ManagedInput final
    {
        std::int32_t m_MoveForward = 0;
        std::int32_t m_MoveRight = 0;
        std::int32_t m_LookX = 0;
        std::int32_t m_LookY = 0;
        std::uint32_t m_Interact = 0;
        // Formerly reserved. Keep the host ABI and the existing Interact word unchanged.
        std::uint32_t m_MotionFlags = 0;
        static constexpr std::uint32_t Jump = 1, Sprint = 2, Grounded = 4;
    };

    struct ManagedCall final
    {
        std::uint32_t m_Version = ManagedScriptAbiVersion;
        std::uint32_t m_Size = 0;
        std::uint32_t m_Event = 0;
        std::uint32_t m_Begun = 0;
        std::uint64_t m_Component = 0;
        ManagedActorHandle m_Owner;
        ManagedActorHandle m_Other;
        ManagedInput m_Input;
        double m_DeltaSeconds = 0;
        const char* m_Type = nullptr;
        const char* m_Arguments = nullptr;
        const char* m_StableActorId = nullptr;
        void* m_Context = nullptr;
        int (*m_Command)(void*, std::uint32_t, ManagedActorHandle, const char*, const char*, double,
                         double, double, ManagedActorHandle*) = nullptr;
        char* m_Error = nullptr;
        std::uint32_t m_ErrorCapacity = 0;
    };

    struct ManagedActivationDispatchTiming final
    {
        std::size_t m_Calls = 0;
        double m_Milliseconds = 0;
        double m_NativeCommandMilliseconds = 0;
        double m_MaxMilliseconds = 0;
        std::array<char, 128> m_MaxType{};
    };

    struct ManagedActivationTiming final
    {
        ManagedActivationDispatchTiming m_Create;
        ManagedActivationDispatchTiming m_BeginPlay;
        double m_HostMilliseconds = 0;
        double m_LoadModuleMilliseconds = 0;
    };

    // Captures Create and BeginPlay dispatch on this thread for a single publication.
    class ScopedManagedActivationTiming final
    {
      public:
        explicit ScopedManagedActivationTiming(ManagedActivationTiming& timing) noexcept;
        ~ScopedManagedActivationTiming();
        ScopedManagedActivationTiming(const ScopedManagedActivationTiming&) = delete;
        ScopedManagedActivationTiming& operator=(const ScopedManagedActivationTiming&) = delete;

      private:
        ManagedActivationTiming* m_Previous;
    };

    // Initialize the installed CLR only. Does not bind or invoke any game assembly.
    [[nodiscard]] bool TryPrepareManagedHost(const std::filesystem::path& runtimeConfig,
                                             const std::filesystem::path& packageRoot) noexcept;

    class ManagedScriptModule final
    {
      public:
        ManagedScriptModule(const std::filesystem::path& assembly,
                            const std::filesystem::path& runtimeConfig,
                            const std::filesystem::path& packageRoot);
        [[nodiscard]] int Dispatch(ManagedCall& call) const;
        [[nodiscard]] std::size_t GetLiveComponentCount() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetHostPath() const noexcept
        {
            return m_HostPath;
        }
        [[nodiscard]] const std::filesystem::path& GetDotnetRoot() const noexcept
        {
            return m_DotnetRoot;
        }
        [[nodiscard]] std::string_view GetRuntimeDescription() const noexcept
        {
            return m_RuntimeDescription;
        }

      private:
        std::filesystem::path m_HostPath;
        std::filesystem::path m_DotnetRoot;
        std::string m_RuntimeDescription;
        int (*m_Dispatch)(ManagedCall*) = nullptr;
    };

    class ManagedScriptBackend final : public IScriptBackend
    {
      public:
        using CommandHandler =
            std::function<int(ManagedCommand, ManagedActorHandle, const char*, const char*, double,
                              double, double, ManagedActorHandle*)>;
        using DiagnosticHandler = std::function<void(std::string)>;

        ManagedScriptBackend(Ant::SharedPtr<const ManagedScriptModule> module, std::string type,
                             std::string arguments, std::string stableActorId,
                             ManagedActorHandle owner, CommandHandler commands,
                             DiagnosticHandler diagnostics);

        void OnCreate(ScriptContext& context) override;
        void OnBeginPlay(ScriptContext& context) override;
        void OnTick(ScriptContext& context, double deltaSeconds) override;
        void OnEndPlay(ScriptContext& context) override;
        void OnDestroy(ScriptContext& context) override;
        void Notify(ManagedEvent event, ManagedActorHandle other = {});
        void SetInput(ManagedInput input) noexcept
        {
            m_Input = input;
        }
        [[nodiscard]] std::uint64_t GetInstanceId() const noexcept
        {
            return m_Instance;
        }

      private:
        void Dispatch(ManagedEvent event, ManagedActorHandle other = {}, double deltaSeconds = 0);
        static int Command(void* context, std::uint32_t command, ManagedActorHandle target,
                           const char* key, const char* value, double x, double y, double z,
                           ManagedActorHandle* result) noexcept;
        static int TimedCommand(void* context, std::uint32_t command, ManagedActorHandle target,
                                const char* key, const char* value, double x, double y, double z,
                                ManagedActorHandle* result) noexcept;

        Ant::SharedPtr<const ManagedScriptModule> m_Module;
        std::string m_Type;
        std::string m_Arguments;
        std::string m_StableActorId;
        ManagedActorHandle m_Owner;
        ManagedInput m_Input;
        CommandHandler m_Commands;
        DiagnosticHandler m_Diagnostics;
        std::uint64_t m_Instance = 0;
        bool m_bBegun = false;
        bool m_bFaulted = false;
    };
} // namespace Ant::Script
