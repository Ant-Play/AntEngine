#include "ManagedScriptBackend.h"

#include "IO/NativeIoPath.h"
#include "ScriptContext.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace Ant::Script
{
    static_assert(sizeof(ManagedActorHandle) == 16);
    static_assert(sizeof(ManagedInput) == 24);
    static_assert(std::is_standard_layout_v<ManagedCall>);
    static_assert(sizeof(void*) != 8 || sizeof(ManagedCall) == 144);

    namespace
    {
        std::atomic_uint64_t NextManagedInstance{1};
        using Clock = std::chrono::steady_clock;
        thread_local ManagedActivationTiming* ActiveActivationTiming = nullptr;
        thread_local Clock::duration* ActiveCommandTime = nullptr;

        struct NativeCommandTimer final
        {
            Clock::duration* m_Elapsed = std::exchange(ActiveCommandTime, nullptr);
            Clock::time_point m_Start = m_Elapsed ? Clock::now() : Clock::time_point{};
            ~NativeCommandTimer()
            {
                if (m_Elapsed)
                    *m_Elapsed += Clock::now() - m_Start;
                ActiveCommandTime = m_Elapsed;
            }
        };

        int DispatchTimed(const ManagedScriptModule& module, ManagedCall& call, ManagedActivationDispatchTiming& phase)
        {
            struct RestoreCommandTime final
            {
                Clock::duration* m_Previous;
                ~RestoreCommandTime() { ActiveCommandTime = m_Previous; }
            };
            Clock::duration nativeTime{};
            const RestoreCommandTime restore{std::exchange(ActiveCommandTime, &nativeTime)};
            const auto start = Clock::now();
            const int result = module.Dispatch(call);
            const auto ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            const auto nativeMs = std::chrono::duration<double, std::milli>(nativeTime).count();
            ++phase.m_Calls;
            phase.m_Milliseconds += ms;
            phase.m_NativeCommandMilliseconds += nativeMs;
            if (ms > phase.m_MaxMilliseconds)
            {
                phase.m_MaxMilliseconds = ms;
                const std::string_view type(call.m_Type);
                const auto count = std::min(type.size(), phase.m_MaxType.size() - 1);
                std::copy_n(type.data(), count, phase.m_MaxType.data());
                phase.m_MaxType[count] = '\0';
            }
            return result;
        }

#if defined(_WIN32)
        struct HostFxrLocation final
        {
            std::filesystem::path m_DotnetRoot;
            std::filesystem::path m_Library;
        };

        std::filesystem::path HostIoPath(const std::filesystem::path& path)
        {
            return path.native().size() >= MAX_PATH ? Ant::Core::ToNativeIoPath(path) : path;
        }

        std::string Utf8Path(const std::filesystem::path& path)
        {
            const auto bytes = path.generic_u8string();
            return std::string(bytes.begin(), bytes.end());
        }

        std::filesystem::path EnvironmentPath(const wchar_t* name)
        {
            const auto length = GetEnvironmentVariableW(name, nullptr, 0);
            if (length == 0)
                return {};
            std::wstring value(length, L'\0');
            const auto used = GetEnvironmentVariableW(name, value.data(), length);
            if (used == 0 || used >= length)
                return {};
            value.resize(used);
            return value;
        }

        std::array<int, 3> ParseHostVersion(std::string_view version)
        {
            std::array<int, 3> values{};
            for (std::size_t index = 0; index < values.size(); ++index)
            {
                const auto length = version.find('.');
                const auto item = version.substr(0, length);
                const auto parsed =
                    std::from_chars(item.data(), item.data() + item.size(), values[index]);
                if (parsed.ec != std::errc{} || parsed.ptr != item.data() + item.size() ||
                    (length == std::string_view::npos) != (index == values.size() - 1))
                    return {};
                if (length != std::string_view::npos)
                    version.remove_prefix(length + 1);
            }
            return values;
        }

        HostFxrLocation FindHostFxr(const std::filesystem::path& stage)
        {
            const auto programFiles = EnvironmentPath(L"ProgramFiles");
            const std::array roots{stage / "dotnet", EnvironmentPath(L"DOTNET_ROOT_X64"),
                                   EnvironmentPath(L"DOTNET_ROOT"),
                                   programFiles.empty() ? std::filesystem::path{}
                                                        : programFiles / "dotnet"};
            for (const auto& root : roots)
            {
                if (root.empty() || !root.is_absolute())
                    continue;
                std::error_code error;
                const auto versions = root / "host" / "fxr";
                const auto nativeVersions = HostIoPath(versions);
                if (!std::filesystem::is_directory(nativeVersions, error))
                    continue;
                std::array<int, 3> bestVersion{};
                std::filesystem::path best;
                for (const auto& entry : std::filesystem::directory_iterator(nativeVersions))
                {
                    const auto versionDirectory = entry.path().filename();
                    const auto version = ParseHostVersion(Utf8Path(versionDirectory));
                    const auto library = versions / versionDirectory / "hostfxr.dll";
                    if (version > bestVersion && std::filesystem::is_regular_file(HostIoPath(library), error))
                    {
                        bestVersion = version;
                        best = library;
                    }
                }
                if (!best.empty())
                    return {root, std::move(best)};
            }
            throw std::runtime_error("hostfxr.dll missing from stage dotnet, DOTNET_ROOT_X64, "
                                     "DOTNET_ROOT and ProgramFiles/dotnet");
        }

        template <class T> T HostSymbol(HMODULE module, const char* name)
        {
            const auto address = GetProcAddress(module, name);
            if (!address)
                throw std::runtime_error(std::string("missing .NET host export ") + name);
            return reinterpret_cast<T>(address);
        }

        HMODULE LoadProcessHostFxr(const HostFxrLocation& location)
        {
            static std::mutex mutex;
            static HMODULE library = nullptr;
            static HostFxrLocation loaded;
            const std::lock_guard lock(mutex);
            if (library)
            {
                const auto samePath = [](const auto& left, const auto& right)
                {
                    return left == right || std::filesystem::equivalent(HostIoPath(left), HostIoPath(right));
                };
                if (!samePath(loaded.m_Library, location.m_Library) ||
                    !samePath(loaded.m_DotnetRoot, location.m_DotnetRoot))
                    throw std::runtime_error(
                        "the process already loaded .NET from another runtime root");
                return library;
            }
            loaded = location;
            const auto nativePath = Ant::Core::ToNativeIoPath(location.m_Library);
            library =
                LoadLibraryExW(nativePath.c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!library)
                throw std::runtime_error("could not load .NET host from " + Utf8Path(location.m_Library));
            // The native host and CLR keep process-wide state across editor play sessions.
            return library;
        }

        struct HostParameters final
        {
            std::size_t m_Size;
            const wchar_t* m_HostPath;
            const wchar_t* m_DotnetRoot;
        };

        using HostHandle = void*;
        enum class HostDelegate : int { LoadAssemblyAndGetFunctionPointer = 5 };
        using InitializeHost = std::int32_t(__cdecl*)(const wchar_t*, const HostParameters*, HostHandle*);
        using GetRuntimeDelegate = std::int32_t(__cdecl*)(HostHandle, HostDelegate, void**);
        using CloseHost = std::int32_t(__cdecl*)(HostHandle);
        using LoadAssembly = int(__stdcall*)(const wchar_t*, const wchar_t*, const wchar_t*,
                                             const wchar_t*, void*, void**);

        std::atomic_bool HostReady{false};

        // hostfxr is process-wide. Serialize initialization with any foreground
        // activation, but release the lock before binding project entry points.
        LoadAssembly RuntimeLoader(const HostFxrLocation& host, const std::filesystem::path& configurationPath)
        {
            static std::mutex mutex;
            const std::lock_guard guard(mutex);
            const auto nativeConfiguration = HostIoPath(configurationPath);
            const auto library = LoadProcessHostFxr(host);

            const auto init =
                HostSymbol<InitializeHost>(library, "hostfxr_initialize_for_runtime_config");
            const auto delegate =
                HostSymbol<GetRuntimeDelegate>(library, "hostfxr_get_runtime_delegate");
            const auto close = HostSymbol<CloseHost>(library, "hostfxr_close");
            const auto dotnetRoot = HostIoPath(host.m_DotnetRoot);
            const HostParameters parameters{sizeof(HostParameters), nullptr, dotnetRoot.c_str()};
            HostHandle context = nullptr;
            const int initialized = init(nativeConfiguration.c_str(), &parameters, &context);
            if (initialized < 0 || !context)
                throw std::runtime_error(".NET runtime configuration failed (" +
                                         std::to_string(initialized) + "), root " +
                                         Utf8Path(host.m_DotnetRoot) + ", host " + Utf8Path(host.m_Library));

            void* loader = nullptr;
            const int loaded = delegate(context, HostDelegate::LoadAssemblyAndGetFunctionPointer, &loader);
            (void)close(context);
            if (loaded < 0 || !loader)
                throw std::runtime_error(".NET assembly loader unavailable (" + std::to_string(loaded) +
                                         ")");
            HostReady.store(true);
            return reinterpret_cast<LoadAssembly>(loader);
        }
#endif
    } // namespace

    ScopedManagedActivationTiming::ScopedManagedActivationTiming(ManagedActivationTiming& timing) noexcept
        : m_Previous(std::exchange(ActiveActivationTiming, &timing)) {}

    ScopedManagedActivationTiming::~ScopedManagedActivationTiming()
    {
        ActiveActivationTiming = m_Previous;
    }

    bool TryPrepareManagedHost(const std::filesystem::path& runtimeConfig,
                               const std::filesystem::path& packageRoot) noexcept
    {
#if defined(_WIN32)
        try
        {
            if (HostReady.load() || GetEnvironmentVariableW(L"ANT_EDITOR_LAZY_CLR", nullptr, 0)) return false;
            const auto root = std::filesystem::absolute(packageRoot);
            // Only warm an installed runtime. A project-local host belongs
            // to normal activation and must not be loaded speculatively.
            const auto host = FindHostFxr(root);
            if (host.m_DotnetRoot == root / "dotnet") return false;
            (void)RuntimeLoader(host, std::filesystem::absolute(runtimeConfig));
            return true;
        }
        catch (const std::exception&) { return false; } // Activation owns diagnostics.
#else
        (void)runtimeConfig;
        (void)packageRoot;
        return false;
#endif
    }

    ManagedScriptModule::ManagedScriptModule(const std::filesystem::path& assembly,
                                             const std::filesystem::path& runtimeConfig,
                                             const std::filesystem::path& packageRoot)
    {
#if defined(_WIN32)
        const auto hostStart = ActiveActivationTiming ? Clock::now() : Clock::time_point{};
        const auto assemblyPath = std::filesystem::absolute(assembly);
        const auto configurationPath = std::filesystem::absolute(runtimeConfig);
        const auto nativeAssembly = HostIoPath(assemblyPath);
        const auto host = FindHostFxr(std::filesystem::absolute(packageRoot));
        const auto load = RuntimeLoader(host, configurationPath);
        m_HostPath = host.m_Library;
        m_DotnetRoot = host.m_DotnetRoot;

        const auto loadedHost = ActiveActivationTiming ? Clock::now() : Clock::time_point{};
        void* dispatch = nullptr;
        const auto entryType = L"Ant.Managed.EntryPoint, " + assemblyPath.stem().wstring();
        const auto unmanagedOnly = reinterpret_cast<const wchar_t*>(static_cast<std::intptr_t>(-1));
        const int bound = load(nativeAssembly.c_str(), entryType.c_str(), L"Dispatch",
                               unmanagedOnly, nullptr, &dispatch);
        if (bound < 0 || !dispatch)
            throw std::runtime_error(".NET game assembly entry point failed (" +
                                     std::to_string(bound) + ")");
        m_Dispatch = reinterpret_cast<decltype(m_Dispatch)>(dispatch);

        void* describe = nullptr;
        const int described = load(nativeAssembly.c_str(), entryType.c_str(), L"DescribeRuntime",
                                   unmanagedOnly, nullptr, &describe);
        if (described < 0 || !describe)
            throw std::runtime_error(".NET runtime description entry point failed (" +
                                     std::to_string(described) + ")");
        using Describe = int(__cdecl*)(char*, std::uint32_t);
        std::array<char, 256> description{};
        if (reinterpret_cast<Describe>(describe)(
                description.data(), static_cast<std::uint32_t>(description.size())) != 0)
            throw std::runtime_error("could not read .NET runtime version");
        m_RuntimeDescription = description.data();
        if (ActiveActivationTiming)
        {
            ActiveActivationTiming->m_HostMilliseconds +=
                std::chrono::duration<double, std::milli>(loadedHost-hostStart).count();
            ActiveActivationTiming->m_LoadModuleMilliseconds +=
                std::chrono::duration<double, std::milli>(Clock::now()-loadedHost).count();
        }
#else
        (void)assembly;
        (void)runtimeConfig;
        (void)packageRoot;
        throw std::runtime_error("managed gameplay hosting requires Windows");
#endif
    }

    int ManagedScriptModule::Dispatch(ManagedCall& call) const
    {
        return m_Dispatch(&call);
    }

    std::size_t ManagedScriptModule::GetLiveComponentCount() const noexcept
    {
        ManagedCall call{
            .m_Size = sizeof(ManagedCall),
            .m_Event = static_cast<std::uint32_t>(ManagedEvent::CountLiveComponents),
        };
        const int live = Dispatch(call);
        return live > 0 ? static_cast<std::size_t>(live) : 0;
    }

    ManagedScriptBackend::ManagedScriptBackend(Ant::SharedPtr<const ManagedScriptModule> module,
                                               std::string type, std::string arguments,
                                               std::string stableActorId, ManagedActorHandle owner,
                                               CommandHandler commands,
                                               DiagnosticHandler diagnostics)
        : m_Module(std::move(module)), m_Type(std::move(type)), m_Arguments(std::move(arguments)),
          m_StableActorId(std::move(stableActorId)), m_Owner(owner),
          m_Commands(std::move(commands)), m_Diagnostics(std::move(diagnostics)),
          m_Instance(NextManagedInstance.fetch_add(1, std::memory_order_relaxed))
    {
    }

    void ManagedScriptBackend::OnCreate(ScriptContext&)
    {
        Dispatch(ManagedEvent::Create);
    }
    void ManagedScriptBackend::OnBeginPlay(ScriptContext&)
    {
        Dispatch(ManagedEvent::BeginPlay);
        m_bBegun = !m_bFaulted;
    }
    void ManagedScriptBackend::OnTick(ScriptContext&, double deltaSeconds)
    {
        if (m_bBegun)
            Dispatch(ManagedEvent::Tick, {}, deltaSeconds);
    }
    void ManagedScriptBackend::OnEndPlay(ScriptContext&)
    {
        if (std::exchange(m_bBegun, false))
            Dispatch(ManagedEvent::EndPlay);
    }
    void ManagedScriptBackend::OnDestroy(ScriptContext&)
    {
        Dispatch(ManagedEvent::Destroy);
    }
    void ManagedScriptBackend::Notify(ManagedEvent event, ManagedActorHandle other)
    {
        if (m_bBegun)
            Dispatch(event, other);
    }

    void ManagedScriptBackend::Dispatch(ManagedEvent event, ManagedActorHandle other,
                                        double deltaSeconds)
    {
        if (m_bFaulted && event != ManagedEvent::EndPlay && event != ManagedEvent::Destroy)
            return;
        std::array<char, 2048> error{};
        ManagedCall call{
            .m_Size = sizeof(ManagedCall),
            .m_Event = static_cast<std::uint32_t>(event),
            .m_Begun = m_bBegun ? 1u : 0u,
            .m_Component = m_Instance,
            .m_Owner = m_Owner,
            .m_Other = other,
            .m_Input = m_Input,
            .m_DeltaSeconds = deltaSeconds,
            .m_Type = m_Type.c_str(),
            .m_Arguments = m_Arguments.c_str(),
            .m_StableActorId = m_StableActorId.c_str(),
            .m_Context = this,
            .m_Command = &Command,
            .m_Error = error.data(),
            .m_ErrorCapacity = static_cast<std::uint32_t>(error.size()),
        };
        auto* timing = ActiveActivationTiming;
        auto* phase = timing && event == ManagedEvent::Create ? &timing->m_Create
            : timing && event == ManagedEvent::BeginPlay ? &timing->m_BeginPlay : nullptr;
        if (phase)
            call.m_Command = &TimedCommand;
        const int result = phase ? DispatchTimed(*m_Module, call, *phase) : m_Module->Dispatch(call);
        if (result != 0)
        {
            m_bFaulted = true;
            m_Diagnostics(m_Type + " on " + m_StableActorId + " event " +
                          std::to_string(call.m_Event) + " (" + std::to_string(result) + ") " +
                          error.data());
        }
    }

    int ManagedScriptBackend::TimedCommand(void* context, std::uint32_t command,
                                           ManagedActorHandle target, const char* key, const char* value,
                                           double x, double y, double z, ManagedActorHandle* result) noexcept
    {
        const NativeCommandTimer timer;
        return Command(context, command, target, key, value, x, y, z, result);
    }

    int ManagedScriptBackend::Command(void* context, std::uint32_t command,
                                      ManagedActorHandle target, const char* key, const char* value,
                                      double x, double y, double z,
                                      ManagedActorHandle* result) noexcept
    {
        auto& backend = *static_cast<ManagedScriptBackend*>(context);
        try
        {
            return backend.m_Commands(static_cast<ManagedCommand>(command), target, key, value, x,
                                      y, z, result);
        }
        catch (const std::exception& exception)
        {
            try
            {
                backend.m_Diagnostics(backend.m_Type + " command failed: " + exception.what());
            }
            catch (...)
            {
            }
            return -1;
        }
        catch (...)
        {
            return -1;
        }
    }
} // namespace Ant::Script
