#pragma once

#include "AssetImporter.h"
#include "IO/NativeIoPath.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>

namespace Ant::Cook
{
    namespace fs = std::filesystem;
    using Ant::Core::ToNativeIoPath;
    using Ant::Game::ComputeContentSha256;
    using Ant::Json::Value;
    using Ant::Json::ValueType;

    struct StageFileIdentity final
    {
        std::string m_Hash;
        std::uint64_t m_Size;
        auto operator<=>(const StageFileIdentity&) const = default;
    };

    using StageTree = std::map<std::string, StageFileIdentity, std::less<>>;

    inline std::string ReadPatchFile(const fs::path& file)
    {
        auto bytes = Asset::ReadAssetSourceFile(ToNativeIoPath(file));
        if (!bytes) throw std::runtime_error(bytes.GetError());
        return std::move(bytes.GetValue());
    }

    inline std::string ValidateStagePath(std::string_view path)
    {
        if (path.empty() || path.size() > 1024 || path.front() == '/' || path.back() == '/')
            throw std::runtime_error("invalid stage path: " + std::string(path));
        for (const auto& segment : fs::path(path))
        {
            const auto name = segment.generic_string();
            if (name.empty() || name == "." || name == ".." || name.back() == '.' ||
                !std::ranges::all_of(name, [](unsigned char c) {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_' || c == '-' || c == '.';
                })) throw std::runtime_error("invalid stage path: " + std::string(path));
        }
        if (fs::path(path).lexically_normal().generic_string() != path)
            throw std::runtime_error("non-canonical stage path: " + std::string(path));
        std::string folded(path);
        std::ranges::transform(folded, folded.begin(), [](char c) {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
        });
        return folded;
    }

    inline StageTree ReadStageTree(const fs::path& root)
    {
        StageTree result;
        std::set<std::string> folded;
        const auto native = ToNativeIoPath(root);
        for (const auto& entry : fs::recursive_directory_iterator(native))
        {
            const auto path = entry.path().lexically_relative(native).generic_string();
            if (!folded.insert(ValidateStagePath(path)).second)
                throw std::runtime_error("duplicate case-folded stage path: " + path);
            const auto status = entry.symlink_status();
            if (fs::is_directory(status)) continue;
            if (!fs::is_regular_file(status)) throw std::runtime_error("stage contains a non-file: " + path);
            const auto bytes = ReadPatchFile(entry.path());
            result.emplace(path, StageFileIdentity{ComputeContentSha256(bytes), bytes.size()});
        }
        return result;
    }

    inline Value EncodeStageTree(const StageTree& files)
    {
        Value::Object objects;
        for (const auto& [path, file] : files)
            objects.emplace(path, Value::FromObject({
                {"Sha256", Value::FromString(file.m_Hash)}, {"Bytes", Value::FromUInt64(file.m_Size)},
            }));
        return Value::FromObject(std::move(objects));
    }

    inline StageTree DecodeStageTree(const Value& value)
    {
        if (value.GetType() != ValueType::Object) throw std::runtime_error("expected patch file inventory");
        StageTree result;
        std::set<std::string> folded;
        for (const auto& [path, item] : value.GetObject())
        {
            if (!folded.insert(ValidateStagePath(path)).second || item.GetType() != ValueType::Object)
                throw std::runtime_error("invalid patch file inventory entry: " + path);
            const auto& fields = item.GetObject();
            if (fields.size() != 2) throw std::runtime_error("invalid patch file inventory fields");
            const auto& hash = fields.at("Sha256");
            const auto& bytes = fields.at("Bytes");
            if (hash.GetType() != ValueType::String || hash.GetString().size() != 64 ||
                !std::ranges::all_of(hash.GetString(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }))
                throw std::runtime_error("invalid patch file hash: " + path);
            std::uint64_t size = 0;
            if (bytes.GetType() == ValueType::UnsignedInteger) size = bytes.GetUnsignedInteger();
            else if (bytes.GetType() == ValueType::Integer && bytes.GetInteger() >= 0)
                size = static_cast<std::uint64_t>(bytes.GetInteger());
            else throw std::runtime_error("invalid patch file size: " + path);
            result.emplace(path, StageFileIdentity{hash.GetString(), size});
        }
        return result;
    }

    inline std::string StageTreeHash(const StageTree& tree)
    {
        return ComputeContentSha256(Json::Write(EncodeStageTree(tree), false));
    }

    inline void CopyStageFile(const fs::path& from, const fs::path& to, const StageFileIdentity& expected)
    {
        fs::create_directories(ToNativeIoPath(to.parent_path()));
        if (!fs::copy_file(ToNativeIoPath(from), ToNativeIoPath(to)))
            throw std::runtime_error("could not materialize stage file " + to.string());
        const auto copied = ReadPatchFile(to);
        if (copied.size() != expected.m_Size || ComputeContentSha256(copied) != expected.m_Hash)
            throw std::runtime_error("file changed during stage transfer: " + from.string());
    }

    inline StageTree ChangedFiles(const StageTree& base, const StageTree& target)
    {
        StageTree changed;
        for (const auto& [path, identity] : target)
        {
            const auto old = base.find(path);
            if (old == base.end() || old->second != identity) changed.emplace(path, identity);
        }
        return changed;
    }

    inline Value DescribePatch(const StageTree& base, const StageTree& target, const StageTree& changed)
    {
        Value::Array paths, removed;
        std::uint64_t bytes = 0;
        for (const auto& [path, identity] : changed)
        {
            paths.push_back(Value::FromString(path));
            bytes += identity.m_Size;
        }
        for (const auto& [path, identity] : base)
            if (!target.contains(path)) removed.push_back(Value::FromString(path));
        return Value::FromObject({
            {"success", Value::FromBool(true)}, {"targetTreeSha256", Value::FromString(StageTreeHash(target))},
            {"changedFiles", Value::FromArray(std::move(paths))}, {"removedFiles", Value::FromArray(std::move(removed))},
            {"reusedFiles", Value::FromUInt64(target.size() - changed.size())}, {"patchPayloadBytes", Value::FromUInt64(bytes)},
        });
    }

    inline Value CreateStagePatch(const fs::path& basePath, const fs::path& targetPath, const fs::path& patch)
    {
        const auto base = ReadStageTree(basePath);
        const auto target = ReadStageTree(targetPath);
        const auto changed = ChangedFiles(base, target);
        fs::create_directory(ToNativeIoPath(patch / "Files"));
        for (const auto& [path, identity] : changed)
            CopyStageFile(targetPath / path, patch / "Files" / path, identity);

        std::ofstream index(ToNativeIoPath(patch / "Patch.json"), std::ios::binary | std::ios::trunc);
        index << Json::Write(Value::FromObject({
            {"Format", Value::FromString("AntStagePatch")}, {"Version", Value::FromInt64(1)},
            {"BaseTreeSha256", Value::FromString(StageTreeHash(base))},
            {"TargetFiles", EncodeStageTree(target)},
        }), false) << '\n';
        index.close();
        if (!index) throw std::runtime_error("could not finish patch inventory");
        return DescribePatch(base, target, changed);
    }

    inline Value ApplyStagePatch(const fs::path& basePath, const fs::path& patch, const fs::path& stage)
    {
        const auto base = ReadStageTree(basePath);
        auto index = Json::Parse(ReadPatchFile(patch / "Patch.json"), "Patch.json");
        if (!index || index.GetValue().GetType() != ValueType::Object) throw std::runtime_error("invalid patch inventory");
        const auto& fields = index.GetValue().GetObject();
        const auto version = fields.at("Version").ReadInt();
        const auto& format = fields.at("Format");
        if (!version || version.GetValue() != 1 || fields.size() != 4 || format.GetType() != ValueType::String ||
            format.GetString() != "AntStagePatch") throw std::runtime_error("unsupported patch format");
        const auto& baseHash = fields.at("BaseTreeSha256");
        if (baseHash.GetType() != ValueType::String || baseHash.GetString() != StageTreeHash(base))
            throw std::runtime_error("patch does not match the base package tree");
        const auto target = DecodeStageTree(fields.at("TargetFiles"));
        const auto changed = ChangedFiles(base, target);
        if (ReadStageTree(patch / "Files") != changed)
            throw std::runtime_error("patch payload does not match its expected file inventory");

        for (const auto& [path, identity] : target)
            CopyStageFile((changed.contains(path) ? patch / "Files" : basePath) / path, stage / path, identity);
        if (ReadStageTree(stage) != target) throw std::runtime_error("materialized tree does not match patch target");
        return DescribePatch(base, target, changed);
    }
}
