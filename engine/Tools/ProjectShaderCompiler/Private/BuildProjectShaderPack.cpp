#include "ProjectShaderCompiler.h"
#include "ProjectShaderPackFormat.h"
#include "ProjectRasterLinkage.h"

#include "IO/NativeIoPath.h"
#include "Misc/Guid.h"
#include "ShaderArtifact.h"

#include <fstream>
#include <set>
#include <stdexcept>

#ifdef _WIN32
#include <Windows.h>
#endif

namespace Ant::Render
{
    using namespace ProjectShaderPackDetail;

    namespace
    {
        void AtomicWrite(const fs::path& file, std::string_view bytes)
        {
            if (fs::is_regular_file(file))
            {
                try { if (ReadFile(file) == bytes) return; }
                catch (const std::runtime_error&) {}
            }
            const auto pending = file.parent_path() / (".shader-" + Ant::Guid::NewGuid().ToString() + ".tmp");
            try
            {
                std::ofstream output(Ant::Core::ToNativeIoPath(pending), std::ios::binary | std::ios::trunc);
                output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                output.close();
                if (!output)
                    throw std::runtime_error("Could not write project shader output: " + file.string());
                fs::rename(Ant::Core::ToNativeIoPath(pending), Ant::Core::ToNativeIoPath(file));
            }
            catch (...)
            {
                std::error_code error;
                fs::remove(pending, error);
                throw;
            }
        }

#ifdef _WIN32
        class ShaderCacheLock final
        {
        public:
            explicit ShaderCacheLock(const fs::path& cache)
            {
                const auto file = Ant::Core::ToNativeIoPath(cache / "project-shaders.lock");
                m_Handle = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (m_Handle == INVALID_HANDLE_VALUE)
                    throw std::runtime_error("Could not open project shader cache lock: " + std::to_string(GetLastError()));
                OVERLAPPED range{};
                if (!LockFileEx(m_Handle, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range))
                {
                    const auto error = GetLastError();
                    CloseHandle(m_Handle);
                    throw std::runtime_error("Could not lock project shader cache: " + std::to_string(error));
                }
            }
            ~ShaderCacheLock() { CloseHandle(m_Handle); }
            ShaderCacheLock(const ShaderCacheLock&) = delete;
            ShaderCacheLock& operator=(const ShaderCacheLock&) = delete;
        private:
            HANDLE m_Handle = INVALID_HANDLE_VALUE;
        };
#endif

        bool VerifyDependencies(const fs::path& sourceRoot, const Value& stage)
        {
            const auto& dependencies = RequireField(stage, "dependencies", ValueType::Array).GetArray();
            if (dependencies.empty()) return false;
            for (const auto& dependency : dependencies)
                if (HashShaderText(ReadFile(CheckedChild(sourceRoot, Text(dependency, "path")))) != Number(dependency, "hash"))
                    return false;
            return true;
        }

        std::pair<Value, std::string> BuildStage(const fs::path& sourceRoot, const Value& stage)
        {
            const auto& name = Text(stage, "name");
            const auto& token = Text(stage, "stage");
            const auto& source = Text(stage, "source");
            const auto& entry = Text(stage, "entry");
            const auto stageType = ParseStage(token);
            std::vector<RHI::ShaderFileDependency> dependencies;
            auto bytes = RHI::CompileShaderFile(CheckedChild(sourceRoot, source), entry, stageType, &dependencies, sourceRoot);
            static_cast<void>(RHI::ReflectShader({bytes}, stageType));
            std::ranges::sort(dependencies, {}, &RHI::ShaderFileDependency::m_Path);
            Value::Array files;
            for (const auto& dependency : dependencies)
                files.push_back(Value::FromObject({{"path", Value::FromString(AsUtf8(dependency.m_Path.lexically_relative(sourceRoot)))},
                                                   {"hash", Value::FromUInt64(dependency.m_ContentHash)}}));
            const auto hash = HashShaderBytes(bytes.data(), bytes.size());
            return {Value::FromObject({{"name", Value::FromString(name)}, {"stage", Value::FromString(token)},
                {"source", Value::FromString(source)}, {"entry", Value::FromString(entry)},
                {"file", Value::FromString(std::to_string(hash) + ".dxbc")}, {"bytecodeHash", Value::FromUInt64(hash)},
                {"dependencies", Value::FromArray(std::move(files))}}),
                std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size())};
        }
    }

    Ant::Status BuildProjectShaderPack(const fs::path& projectRoot, const fs::path& shaderCacheRoot,
        const fs::path& outputShaderDirectory)
    {
        try
        {
            const auto manifestPath = projectRoot / ProjectShaderDirectory / ProjectShaderManifest;
            if (!fs::exists(manifestPath)) return Ant::Status::Success();
            fs::create_directories(shaderCacheRoot);
            const auto root = fs::canonical(manifestPath.parent_path());
            const auto cache = fs::canonical(shaderCacheRoot);
            const auto output = fs::weakly_canonical(outputShaderDirectory);
            if (root == cache || root == output)
                throw std::invalid_argument("Project shader source and output directories must be distinct");
#ifdef _WIN32
            const ShaderCacheLock lock(cache);
#endif
            const auto manifest = ParseManifest(manifestPath, ReadFile(manifestPath));
            const auto compiler = RHI::GetShaderCompilerIdentity();
            Value::Array cachedStages;
            try
            {
                const auto cachedManifest = cache / ProjectShaderManifest;
                if (fs::is_regular_file(cachedManifest))
                {
                    const auto cached = ParseManifest(cachedManifest, ReadFile(cachedManifest));
                    if (Text(cached, "format") == ArtifactAbi && Number(cached, "compilerHash") == compiler)
                        cachedStages = RequireField(cached, "stages", ValueType::Array).GetArray();
                }
            }
            catch (const std::exception&) {}

            const auto& stages = RequireField(manifest, "stages", ValueType::Array).GetArray();
            if (stages.size() > 256) throw std::invalid_argument("Project shader manifest has more than 256 stages");
            Value::Array outputStages;
            std::vector<ProjectShaderStage> stageList;
            std::vector<std::pair<std::string, std::string>> artifactFiles;
            std::set<std::string> names;
            for (const auto& stage : stages)
            {
                const auto& name = Text(stage, "name");
                const auto& entry = Text(stage, "entry");
                const auto& source = Text(stage, "source");
                const auto& token = Text(stage, "stage");
                ValidateName(name);
                ValidateName(entry);
                if (!names.insert(name).second)
                    throw std::invalid_argument("Duplicate project shader stage: " + name);
                stageList.push_back({name, ParseStage(token), {}});
                bool reused = false;
                try
                {
                    const auto candidate = std::ranges::find_if(cachedStages, [&](const Value& value)
                    {
                        return Text(value, "name") == name && Text(value, "stage") == token && Text(value, "entry") == entry &&
                            Text(value, "source") == source;
                    });
                    if (candidate != cachedStages.end() && VerifyDependencies(root, *candidate))
                    {
                        auto bytecode = ReadPublishedBytecode(cache, *candidate);
                        artifactFiles.emplace_back(Text(*candidate, "file"), std::move(bytecode));
                        outputStages.push_back(*candidate);
                        reused = true;
                    }
                }
                catch (const std::runtime_error&) {}
                catch (const std::invalid_argument&) {}
                if (!reused)
                {
                    auto [description, bytes] = BuildStage(root, stage);
                    artifactFiles.emplace_back(Text(description, "file"), std::move(bytes));
                    outputStages.push_back(std::move(description));
                }
            }
            const auto passes = ReadRasterPasses(manifest, stageList);
            const auto bytecodeFor = [&](std::string_view name)
            {
                const auto stage = std::ranges::find(stageList, name, &ProjectShaderStage::m_Name);
                const auto& bytes = artifactFiles.at(static_cast<std::size_t>(stage - stageList.begin())).second;
                return RHI::ShaderBytecode{std::as_bytes(std::span(bytes.data(), bytes.size()))};
            };
            for (const auto& pass : passes)
                ValidateProjectRasterLinkage(pass, bytecodeFor(pass.m_VertexStage), bytecodeFor(pass.m_PixelStage));
            Value::Array raster;
            for (const auto& pass : passes)
                raster.push_back(Value::FromObject({{"name", Value::FromString(pass.m_Name)},
                    {"vertex", Value::FromString(pass.m_VertexStage)}, {"pixel", Value::FromString(pass.m_PixelStage)}}));
            const auto bytes = Ant::Json::Write(Value::FromObject({{"version", Value::FromUInt64(1)},
                {"format", Value::FromString(std::string(ArtifactAbi))}, {"compilerHash", Value::FromUInt64(compiler)},
                {"stages", Value::FromArray(std::move(outputStages))}, {"raster", Value::FromArray(std::move(raster))}}));
            const auto publish = [&](const fs::path& directory)
            {
                fs::create_directories(directory);
                for (const auto& [file, artifact] : artifactFiles) AtomicWrite(directory / file, artifact);
                AtomicWrite(directory / ProjectShaderManifest, bytes);
            };
            publish(cache);
            if (output != cache) publish(output);
            return Ant::Status::Success();
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(error.what());
        }
    }

}
