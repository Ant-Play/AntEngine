#include "AssetImporter.h"
#include "CacheKeyLock.h"
#include "GameBuild.h"
#include "IO/NativeIoPath.h"
#include "ManagedComponent.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace Ant::GameBuild
{
    namespace fs = std::filesystem;
    using Ant::Core::ToNativeIoPath;
    using Ant::Game::ComputeContentSha256;

    namespace
    {
        std::string FileBytes(const fs::path& path)
        {
            auto result = Ant::Asset::ReadAssetSourceFile(ToNativeIoPath(path));
            if (!result)
                throw std::runtime_error(result.GetError());
            return std::move(result.GetValue());
        }

        bool IsAssemblyName(std::string_view name)
        {
            return !name.empty() && name.size() <= 96 &&
                std::ranges::all_of(name, [](unsigned char c) {
                    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                        c == '_' || c == '.' || c == '-';
                });
        }

#if defined(_WIN32)
        std::wstring Quote(const std::wstring& argument)
        {
            std::wstring out = L"\"";
            std::size_t slashes = 0;
            for (wchar_t c : argument)
            {
                if (c == L'\\')
                {
                    ++slashes;
                    continue;
                }
                if (c == L'"')
                    out.append(slashes * 2 + 1, L'\\');
                else
                    out.append(slashes, L'\\');
                slashes = 0;
                out.push_back(c);
            }
            out.append(slashes * 2, L'\\');
            out.push_back(L'"');
            return out;
        }

        struct CaseInsensitive
        {
            bool operator()(const std::wstring& a, const std::wstring& b) const
            {
                return _wcsicmp(a.c_str(), b.c_str()) < 0;
            }
        };

        std::vector<wchar_t> BuildEnvironment(const fs::path& cache)
        {
            std::map<std::wstring, std::wstring, CaseInsensitive> values;
            auto* inherited = GetEnvironmentStringsW();
            if (!inherited)
                throw std::runtime_error("cannot read dotnet build environment");
            for (const wchar_t* row = inherited; *row; row += wcslen(row) + 1)
            {
                std::wstring s(row);
                const auto pos = s.find(L'=', 1);
                if (pos != std::wstring::npos)
                    values[s.substr(0, pos)] = s.substr(pos + 1);
            }
            FreeEnvironmentStringsW(inherited);
            const auto tmp = cache / "tmp";
            fs::create_directories(ToNativeIoPath(tmp));
            values[L"TEMP"] = tmp.wstring();
            values[L"TMP"] = tmp.wstring();
            values[L"TMPDIR"] = tmp.wstring();
            values[L"DOTNET_CLI_HOME"] = (cache / "dotnet").wstring();
            values[L"NUGET_PACKAGES"] = (cache / "packages").wstring();
            values[L"NUGET_HTTP_CACHE_PATH"] = (cache / "http").wstring();
            values[L"DOTNET_CLI_TELEMETRY_OPTOUT"] = L"1";
            // A fresh CLI home would otherwise add its tools directory to the user's PATH.
            values[L"DOTNET_ADD_GLOBAL_TOOLS_TO_PATH"] = L"0";
            values[L"DOTNET_NOLOGO"] = L"1";
            values[L"MSBUILDDISABLENODEREUSE"] = L"1";
            std::vector<wchar_t> env;
            for (const auto& [name, value] : values)
            {
                env.insert(env.end(), name.begin(), name.end());
                env.push_back(L'=');
                env.insert(env.end(), value.begin(), value.end());
                env.push_back(L'\0');
            }
            env.push_back(L'\0');
            return env;
        }

        void RunDotnet(const std::vector<std::wstring>& args, const fs::path& cwd,
                       const fs::path& cache, const fs::path& log, std::string_view operation)
        {
            auto environment = BuildEnvironment(cache);
            const auto path = ToNativeIoPath(log);
            SECURITY_ATTRIBUTES attrs{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
            HANDLE output = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &attrs,
                                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (output == INVALID_HANDLE_VALUE)
                throw std::runtime_error("cannot open managed build log");
            std::wstring command = L"dotnet.exe";
            for (const auto& arg : args)
                command += L" " + Quote(arg);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            startup.dwFlags = STARTF_USESTDHANDLES;
            startup.hStdOutput = output;
            startup.hStdError = output;
            startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            PROCESS_INFORMATION process{};
            const auto created =
                CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE,
                               CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, environment.data(),
                               cwd.c_str(), &startup, &process);
            CloseHandle(output);
            if (!created)
                throw std::runtime_error(
                    "cannot start the .NET SDK for the project's managed components");
            CloseHandle(process.hThread);
            const auto waited = WaitForSingleObject(process.hProcess, INFINITE);
            DWORD code = 1;
            const bool succeeded =
                waited == WAIT_OBJECT_0 && GetExitCodeProcess(process.hProcess, &code) && code == 0;
            CloseHandle(process.hProcess);
            if (!succeeded)
            {
                const auto diagnostic = FileBytes(log);
                throw std::runtime_error(
                    std::string(operation) + " failed: " +
                    diagnostic.substr(diagnostic.size() > 2400 ? diagnostic.size() - 2400 : 0));
            }
        }
#endif

        std::string ManagedInputsKey(const CookProfile::Managed& game,const fs::path& projectRoot,
            const fs::path& project,const fs::path& sdk,std::string_view compiler,
            std::map<std::string, std::string>* inputHashes = nullptr)
        {
            const auto root=fs::canonical(ToNativeIoPath(projectRoot));
            std::map<std::string,fs::path> files;
            const auto include=[&](const fs::path& file) {
                const auto relative=fs::canonical(ToNativeIoPath(file)).lexically_relative(root);
                if(relative.empty() || *relative.begin()=="..")
                    throw std::runtime_error("managed project input escapes its project root");
                const auto utf8=relative.generic_u8string();
                files.emplace(std::string(utf8.begin(),utf8.end()),file);
            };
            include(project);
            // SDK-style projects implicitly include new source and resource files. Their membership
            // is a build input even when the author did not edit the csproj or the cook profile.
            for(auto it=fs::recursive_directory_iterator(project.parent_path());it!=fs::recursive_directory_iterator();++it)
            {
                const auto& path=it->path();
                if(it->is_directory())
                {
                    const auto name=path.filename();
                    if(name=="bin" || name=="obj" || name=="Saved" || name==".git" || it->is_symlink())
                        it.disable_recursion_pending();
                    continue;
                }
                const auto ext=path.extension();
                if(ext==".cs" || ext==".resx" || ext==".props" || ext==".targets" ||
                    ext==".csproj" || path.filename()==".editorconfig" || path.filename()=="packages.lock.json")
                    include(path);
            }
            for(auto dir=project.parent_path();;dir=dir.parent_path())
            {
                for(const auto* name:{"Directory.Build.props","Directory.Build.targets","Directory.Packages.props","NuGet.Config","global.json"})
                    if(fs::is_regular_file(dir/name))include(dir/name);
                if(dir==root || dir==dir.root_path())break;
            }
            for(const auto& input:game.m_Inputs)include(ResolveProjectInput(root,input));
            std::string key="Ant managed component build v4";
            const auto field=[&](std::string_view text){key+=std::to_string(text.size())+":";key+=text;};
            field(compiler);
            field(game.m_Assembly);
            const auto sdkHash = ComputeContentSha256(FileBytes(sdk));
            field(sdkHash);
            if (inputHashes) inputHashes->emplace("@AntManaged.cs", sdkHash);
            for (const auto& [name, file] : files)
            {
                const auto hash = ComputeContentSha256(FileBytes(file));
                field(name);
                field(hash);
                if (inputHashes) inputHashes->emplace(name, hash);
            }
            return ComputeContentSha256(key);
        }

        ManagedPublishResult Outputs(const fs::path& directory, const std::string& assembly)
        {
            return {directory / (assembly + ".dll"), directory / (assembly + ".runtimeconfig.json"),
                    directory / (assembly + ".deps.json"), directory / Ant::Script::ManagedSchemaFileName};
        }

        bool HasIntactOutputs(const fs::path& directory, const std::string& assembly)
        {
            auto receipt =
                Ant::Asset::ReadAssetSourceFile(ToNativeIoPath(directory / "build.sha256"));
            if (!receipt)
                return false;
            std::string hashes;
            const auto files = Outputs(directory, assembly);
            for (const auto& path : {files.m_Assembly, files.m_RuntimeConfig, files.m_Dependencies, files.m_Schema})
            {
                auto file = Ant::Asset::ReadAssetSourceFile(ToNativeIoPath(path));
                if (!file)
                    return false;
                hashes += ComputeContentSha256(file.GetValue()) + "\n";
            }
            return receipt.GetValue() == hashes;
        }

        std::optional<fs::path> FindPublishedOutput(const fs::path& index)
        {
            const auto receipt = Asset::ReadAssetSourceFile(ToNativeIoPath(index));
            if (receipt && Guid::Parse(receipt.GetValue()).HasValue())
                return index.parent_path() / receipt.GetValue() / "output";
            return {};
        }

#if defined(_WIN32)
        void SaveBuildData(const fs::path& target, std::string_view bytes)
        {
            std::ofstream out(ToNativeIoPath(target), std::ios::binary | std::ios::trunc);
            out << bytes;
            out.close();
            if (!out)
                throw std::runtime_error("cannot finish managed build receipt");
        }

        void PublishIndex(const fs::path& index, const std::string& nonce)
        {
            auto lockPath = index;
            lockPath += ".lock";
            const CacheKeyLock lock(lockPath);
            const auto current = Asset::ReadAssetSourceFile(ToNativeIoPath(index));
            if (current && current.GetValue() == nonce)
                return;
            const auto temporary = index.parent_path() / (Guid::NewGuid().ToString() + ".index");
            SaveBuildData(temporary, nonce);
            if (!MoveFileExW(ToNativeIoPath(temporary).c_str(), ToNativeIoPath(index).c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                std::error_code ignored;
                fs::remove(ToNativeIoPath(temporary), ignored);
                throw std::runtime_error("cannot index a managed build generation");
            }
        }
#endif
    } // namespace

    std::optional<fs::path> LastManagedComponentSchema(
        const CookProfile::Managed& game, const fs::path& cache)
    {
        if (!IsAssemblyName(game.m_Assembly))
            return {};
        const auto output = FindPublishedOutput(cache / "Managed" / (game.m_Assembly + ".last-good.current"));
        if (!output)
            return {};
        const auto path = *output / Ant::Script::ManagedSchemaFileName;
        const auto receipt = Asset::ReadAssetSourceFile(ToNativeIoPath(*output / "build.sha256"));
        const auto schema = Asset::ReadAssetSourceFile(ToNativeIoPath(path));
        // The schema is still useful to authors when a failed build or missing
        // assembly keeps the last generation from being activated.
        if (receipt && schema && receipt.GetValue().size() == 4 * 65 &&
            receipt.GetValue().ends_with(ComputeContentSha256(schema.GetValue()) + "\n"))
            return path;
        return {};
    }

    bool IsManagedPublishCurrent(const CookProfile::Managed& game, const fs::path& root,
        const fs::path& cache, const ManagedPublishResult& prepared)
    {
        if (!IsAssemblyName(game.m_Assembly) || prepared.m_CompilerVersion.empty())
            return false;
        const auto project = ResolveProjectInput(root, game.m_Project);
        const auto sdk = Game::GetExecutablePath().parent_path() / "SDK" / "AntManaged.cs";
        const auto key = ManagedInputsKey(game, root, project, sdk, prepared.m_CompilerVersion);
        if (key != prepared.m_Key)
            return false;
        const auto directory = FindPublishedOutput(cache / "Managed" / (key + ".current"));
        if (!directory)
            return false;
        const auto published = Outputs(*directory, game.m_Assembly);
        return published.m_Assembly == prepared.m_Assembly &&
            published.m_RuntimeConfig == prepared.m_RuntimeConfig &&
            published.m_Dependencies == prepared.m_Dependencies &&
            published.m_Schema == prepared.m_Schema &&
            HasIntactOutputs(*directory, game.m_Assembly);
    }

    ManagedPublishResult PublishManagedGame(const CookProfile::Managed& game, const fs::path& root,
                                             const fs::path& cache)
    {
#if defined(_WIN32)
        if (!IsAssemblyName(game.m_Assembly))
            throw std::runtime_error("invalid managed assembly name");
        const auto project = ResolveProjectInput(root, game.m_Project);
        const auto sdk = Game::GetExecutablePath().parent_path() / "SDK" / "AntManaged.cs";
        if (!fs::is_regular_file(ToNativeIoPath(sdk)))
            throw std::runtime_error("managed authoring SDK is missing: " + sdk.string());
        const auto build = cache / "Managed";
        fs::create_directories(ToNativeIoPath(build));
        const auto nonce = Guid::NewGuid().ToString();
        const auto sdkLog = build / (nonce + ".sdk.log");
        RunDotnet({L"--version"}, root, build, sdkLog, ".NET SDK query");
        auto compiler = FileBytes(sdkLog);
        while (!compiler.empty() && (compiler.back() == '\n' || compiler.back() == '\r')) compiler.pop_back();
        std::error_code ignored;
        fs::remove(ToNativeIoPath(sdkLog), ignored);
        std::map<std::string, std::string> inputs;
        const auto hash = ManagedInputsKey(game, root, project, sdk, compiler, &inputs);
        const auto index = build / (hash + ".current");
        const auto lastGood = build / (game.m_Assembly + ".last-good.current");
        const CacheKeyLock buildLock(build / (hash + ".build.lock"));
        const auto withProvenance = [&](ManagedPublishResult result) {
            result.m_Key = hash;
            result.m_CompilerVersion = compiler;
            result.m_Inputs = std::move(inputs);
            return result;
        };
        if (const auto directory = FindPublishedOutput(index); directory && HasIntactOutputs(*directory, game.m_Assembly))
        {
            auto result = Outputs(*directory, game.m_Assembly);
            result.m_bCacheHit = true;
            PublishIndex(lastGood, directory->parent_path().filename().string());
            return withProvenance(std::move(result));
        }
        const auto job = build / nonce;
        const auto output = job / "output";
        fs::create_directories(ToNativeIoPath(output));
        RunDotnet({L"publish", project.wstring(), L"--configuration", L"Release", L"--output",
                   output.wstring(), L"--artifacts-path", (job / "artifacts").wstring(),
                   L"--nologo", L"-p:UseSharedCompilation=false", L"-p:NuGetAudit=false", L"-p:Deterministic=true",
                   L"-p:DebugSymbols=false", L"-p:DebugType=None",
                   L"-p:OutputType=Exe", L"-p:UseAppHost=false", L"-p:StartupObject=Ant.Managed.EntryPoint",
                   L"-p:AntManagedSource=" + sdk.wstring()},
                  root, build, job / "publish.log", "managed game build");
        auto result = Outputs(output, game.m_Assembly);
        RunDotnet({result.m_Assembly.wstring(), L"--ant-managed-schema", result.m_Schema.wstring()},
            root, build, job / "schema.log", "managed component schema extraction");
        (void)Ant::Script::LoadManagedComponentSchema(result.m_Schema);
        if (ManagedInputsKey(game, root, project, sdk, compiler) != hash)
            throw std::runtime_error("managed inputs changed while compiling; the prior cached assembly is intact");
        std::string hashes;
        for (const auto& file : {result.m_Assembly, result.m_RuntimeConfig, result.m_Dependencies, result.m_Schema})
            hashes += ComputeContentSha256(FileBytes(file)) + "\n";
        SaveBuildData(output / "build.sha256", hashes);
        PublishIndex(index, nonce);
        PublishIndex(lastGood, nonce);
        return withProvenance(std::move(result));
#else
        (void)game;
        (void)root;
        (void)cache;
        throw std::runtime_error(
            "managed game publishing is supported on the Win64 authoring toolchain");
#endif
    }
} // namespace Ant::GameBuild
