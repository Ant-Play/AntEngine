#include "AssetMetadata.h"

#include "Serialization/Json.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iterator>
#include <limits>
#include <string_view>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetObject
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Ant::Asset
{
    namespace
    {
        constexpr std::string_view DefaultSourceName = "<metadata>";

        AssetMetadataLoadResult Failure(
            std::string_view sourceName,
            std::string_view path,
            std::string message)
        {
            return AssetMetadataLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = std::string(sourceName) + " " + std::string(path) + ": " + std::move(message),
            };
        }

        AssetMetadataLoadResult ParseFailure(const Ant::Json::ParseError& error)
        {
            const std::string_view sourceName =
                error.m_SourceName.empty() ? DefaultSourceName : std::string_view(error.m_SourceName);
            return AssetMetadataLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = std::string(sourceName) + ":" + std::to_string(error.m_Line) + ":" +
                    std::to_string(error.m_Column) + " " + error.m_Path + ": " + error.m_Message,
            };
        }

        const Ant::Json::Value* FindField(
            const Ant::Json::Value::Object& object,
            std::string_view name)
        {
            const auto it = object.find(name);
            return it != object.end() ? &it->second : nullptr;
        }

        void AppendJsonString(std::string& output, std::string_view value)
        {
            constexpr char HexDigits[] = "0123456789ABCDEF";
            output.push_back('"');
            for (const unsigned char character : value)
            {
                switch (character)
                {
                case '"':
                    output.append("\\\"");
                    break;
                case '\\':
                    output.append("\\\\");
                    break;
                case '\b':
                    output.append("\\b");
                    break;
                case '\f':
                    output.append("\\f");
                    break;
                case '\n':
                    output.append("\\n");
                    break;
                case '\r':
                    output.append("\\r");
                    break;
                case '\t':
                    output.append("\\t");
                    break;
                default:
                    if (character < 0x20)
                    {
                        output.append("\\u00");
                        output.push_back(HexDigits[(character >> 4) & 0x0F]);
                        output.push_back(HexDigits[character & 0x0F]);
                    }
                    else
                    {
                        output.push_back(static_cast<char>(character));
                    }
                    break;
                }
            }
            output.push_back('"');
        }

        bool IsIdentifier(std::string_view value)
        {
            if (value.empty() ||
                !((value.front() >= 'A' && value.front() <= 'Z') ||
                  (value.front() >= 'a' && value.front() <= 'z') || value.front() == '_'))
            {
                return false;
            }
            for (const char character : value.substr(1))
            {
                if (!((character >= 'A' && character <= 'Z') ||
                      (character >= 'a' && character <= 'z') ||
                      (character >= '0' && character <= '9') || character == '_'))
                {
                    return false;
                }
            }
            return true;
        }

        std::string AppendKeyPath(std::string_view path, std::string_view key)
        {
            if (IsIdentifier(key))
            {
                return std::string(path) + "." + std::string(key);
            }
            std::string result(path);
            result.push_back('[');
            AppendJsonString(result, key);
            result.push_back(']');
            return result;
        }

        std::filesystem::path MakeTemporaryCandidate(const std::filesystem::path& target)
        {
            static std::atomic<std::uint64_t> counter = 0;
            const std::filesystem::path directory =
                target.parent_path().empty() ? std::filesystem::path(".") : target.parent_path();
            const std::string prefix = target.filename().string() + ".tmp.";
            const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
            const std::uint64_t sequence = counter.fetch_add(1, std::memory_order_relaxed);
            return directory / (prefix + std::to_string(timestamp) + "." + std::to_string(sequence));
        }

        class TemporaryFileCleanup final
        {
        public:
            explicit TemporaryFileCleanup(std::filesystem::path path)
                : m_Path(std::move(path))
            {
            }

            ~TemporaryFileCleanup()
            {
                if (!m_bReleased)
                {
                    std::error_code cleanupError;
                    std::filesystem::remove(m_Path, cleanupError);
                }
            }

            Ant::Status Fail(std::string message)
            {
                std::error_code cleanupError;
                std::filesystem::remove(m_Path, cleanupError);
                m_bReleased = true;
                if (cleanupError)
                {
                    message.append(
                        "; could not clean temporary file '" + m_Path.string() + "': " +
                        cleanupError.message());
                }
                return Ant::Status::Failure(std::move(message));
            }

            void Release() noexcept { m_bReleased = true; }

        private:
            std::filesystem::path m_Path;
            bool m_bReleased = false;
        };

        Ant::Status WriteTemporaryFileExclusive(
            const std::filesystem::path& target,
            std::string_view text,
            std::filesystem::path& outTemporaryPath)
        {
            constexpr std::size_t MaximumAttempts = 128;
            for (std::size_t attempt = 0; attempt < MaximumAttempts; ++attempt)
            {
                const std::filesystem::path candidate = MakeTemporaryCandidate(target);

#if defined(_WIN32)
                const HANDLE file = ::CreateFileW(
                    candidate.c_str(),
                    GENERIC_WRITE,
                    0,
                    nullptr,
                    CREATE_NEW,
                    FILE_ATTRIBUTE_TEMPORARY,
                    nullptr);
                if (file == INVALID_HANDLE_VALUE)
                {
                    const DWORD createError = ::GetLastError();
                    if (createError == ERROR_FILE_EXISTS || createError == ERROR_ALREADY_EXISTS)
                    {
                        continue;
                    }
                    const std::error_code error(static_cast<int>(createError), std::system_category());
                    return Ant::Status::Failure(
                        "could not create temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }

                TemporaryFileCleanup cleanup(candidate);
                std::size_t offset = 0;
                while (offset < text.size())
                {
                    const DWORD chunkSize = static_cast<DWORD>(std::min<std::size_t>(
                        text.size() - offset,
                        std::numeric_limits<DWORD>::max()));
                    DWORD bytesWritten = 0;
                    if (::WriteFile(file, text.data() + offset, chunkSize, &bytesWritten, nullptr) == 0 ||
                        bytesWritten == 0)
                    {
                        const std::error_code error(
                            static_cast<int>(::GetLastError()), std::system_category());
                        ::CloseHandle(file);
                        return cleanup.Fail(
                            "could not write temporary metadata file '" + candidate.string() + "': " +
                            error.message());
                    }
                    offset += bytesWritten;
                }
                if (::FlushFileBuffers(file) == 0)
                {
                    const std::error_code error(
                        static_cast<int>(::GetLastError()), std::system_category());
                    ::CloseHandle(file);
                    return cleanup.Fail(
                        "could not flush temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
                if (::CloseHandle(file) == 0)
                {
                    const std::error_code error(
                        static_cast<int>(::GetLastError()), std::system_category());
                    return cleanup.Fail(
                        "could not close temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
#else
                const int file = ::open(candidate.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
                if (file == -1)
                {
                    const int createError = errno;
                    if (createError == EEXIST)
                    {
                        continue;
                    }
                    const std::error_code error(createError, std::generic_category());
                    return Ant::Status::Failure(
                        "could not create temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }

                TemporaryFileCleanup cleanup(candidate);
                std::size_t offset = 0;
                while (offset < text.size())
                {
                    const ssize_t bytesWritten =
                        ::write(file, text.data() + offset, text.size() - offset);
                    if (bytesWritten == -1 && errno == EINTR)
                    {
                        continue;
                    }
                    if (bytesWritten <= 0)
                    {
                        const std::error_code error(errno, std::generic_category());
                        ::close(file);
                        return cleanup.Fail(
                            "could not write temporary metadata file '" + candidate.string() + "': " +
                            error.message());
                    }
                    offset += static_cast<std::size_t>(bytesWritten);
                }
                if (::fsync(file) != 0)
                {
                    const std::error_code error(errno, std::generic_category());
                    ::close(file);
                    return cleanup.Fail(
                        "could not flush temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
                if (::close(file) != 0)
                {
                    const std::error_code error(errno, std::generic_category());
                    return cleanup.Fail(
                        "could not close temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
#endif

                cleanup.Release();
                outTemporaryPath = candidate;
                return Ant::Status::Success();
            }

            return Ant::Status::Failure(
                "could not reserve a unique sibling temporary file for '" + target.string() + "'");
        }

        bool MetadataEquals(const AssetMetadata& lhs, const AssetMetadata& rhs)
        {
            return lhs.m_FileVersion == rhs.m_FileVersion && lhs.m_Id == rhs.m_Id &&
                lhs.m_Type == rhs.m_Type && lhs.m_Tags == rhs.m_Tags &&
                lhs.m_Dependencies == rhs.m_Dependencies;
        }
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            return Failure(path.string(), "$", "could not open metadata file");
        }

        return LoadFromText(
            std::string{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() },
            path.string());
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromText(
        const std::string& text,
        const std::string& sourceName)
    {
        const std::string effectiveSource = sourceName.empty() ? std::string(DefaultSourceName) : sourceName;
        const Ant::Json::ParseResult parsed = Ant::Json::Parse(text, effectiveSource);
        if (!parsed.HasValue())
        {
            return ParseFailure(parsed.GetError());
        }
        if (parsed.GetValue().GetType() != Ant::Json::ValueType::Object)
        {
            return Failure(effectiveSource, "$", "metadata must be an object");
        }

        const Ant::Json::Value::Object& object = parsed.GetValue().GetObject();
        AssetMetadata metadata;

        const Ant::Json::Value* fileVersion = FindField(object, "FileVersion");
        if (fileVersion == nullptr)
        {
            return Failure(effectiveSource, "$.FileVersion", "required field is missing");
        }
        if (fileVersion->GetType() != Ant::Json::ValueType::Integer)
        {
            return Failure(effectiveSource, "$.FileVersion", "expected integer");
        }
        const std::int64_t fileVersionValue = fileVersion->GetInteger();
        if (fileVersionValue < std::numeric_limits<int>::min() ||
            fileVersionValue > std::numeric_limits<int>::max())
        {
            return Failure(effectiveSource, "$.FileVersion", "integer is outside supported range");
        }
        metadata.m_FileVersion = static_cast<int>(fileVersionValue);
        if (metadata.m_FileVersion != 1)
        {
            return Failure(effectiveSource, "$.FileVersion", "unsupported metadata FileVersion");
        }

        const Ant::Json::Value* idValue = FindField(object, "Id");
        if (idValue == nullptr)
        {
            return Failure(effectiveSource, "$.Id", "required field is missing");
        }
        if (idValue->GetType() != Ant::Json::ValueType::String)
        {
            return Failure(effectiveSource, "$.Id", "expected string");
        }
        Ant::Result<AssetId, std::string> id = AssetId::Parse(idValue->GetString());
        if (!id.HasValue())
        {
            return Failure(effectiveSource, "$.Id", id.GetError());
        }
        metadata.m_Id = id.GetValue();

        const Ant::Json::Value* typeValue = FindField(object, "Type");
        if (typeValue == nullptr)
        {
            return Failure(effectiveSource, "$.Type", "required field is missing");
        }
        if (typeValue->GetType() != Ant::Json::ValueType::String)
        {
            return Failure(effectiveSource, "$.Type", "expected string");
        }
        Ant::Result<AssetType, std::string> type = ParseAssetType(typeValue->GetString());
        if (!type.HasValue())
        {
            return Failure(effectiveSource, "$.Type", type.GetError());
        }
        metadata.m_Type = type.GetValue();

        if (const Ant::Json::Value* tagsValue = FindField(object, "Tags"))
        {
            if (tagsValue->GetType() != Ant::Json::ValueType::Object)
            {
                return Failure(effectiveSource, "$.Tags", "expected object");
            }
            for (const auto& [key, value] : tagsValue->GetObject())
            {
                const std::string tagPath = AppendKeyPath("$.Tags", key);
                if (value.GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(effectiveSource, tagPath, "expected string");
                }
                metadata.m_Tags.emplace(key, value.GetString());
            }
        }

        if (const Ant::Json::Value* dependenciesValue = FindField(object, "Dependencies"))
        {
            if (dependenciesValue->GetType() != Ant::Json::ValueType::Array)
            {
                return Failure(effectiveSource, "$.Dependencies", "expected array");
            }

            const Ant::Json::Value::Array& dependencies = dependenciesValue->GetArray();
            metadata.m_Dependencies.reserve(dependencies.size());
            for (std::size_t index = 0; index < dependencies.size(); ++index)
            {
                const std::string dependencyPath = "$.Dependencies[" + std::to_string(index) + "]";
                if (dependencies[index].GetType() != Ant::Json::ValueType::Object)
                {
                    return Failure(effectiveSource, dependencyPath, "expected object");
                }

                const Ant::Json::Value::Object& dependency = dependencies[index].GetObject();
                const Ant::Json::Value* pathValue = FindField(dependency, "Path");
                if (pathValue == nullptr)
                {
                    return Failure(effectiveSource, dependencyPath + ".Path", "required field is missing");
                }
                if (pathValue->GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(effectiveSource, dependencyPath + ".Path", "expected string");
                }
                Ant::Result<AssetPath, std::string> path = AssetPath::Parse(pathValue->GetString());
                if (!path.HasValue())
                {
                    return Failure(effectiveSource, dependencyPath + ".Path", path.GetError());
                }

                const Ant::Json::Value* dependencyIdValue = FindField(dependency, "Id");
                const Ant::Json::Value* dependencyTypeValue = FindField(dependency, "Type");
                if (dependencyIdValue == nullptr && dependencyTypeValue == nullptr)
                {
                    metadata.m_Dependencies.emplace_back(path.GetValue().ToString());
                    continue;
                }
                if (dependencyIdValue == nullptr)
                {
                    return Failure(effectiveSource, dependencyPath + ".Id", "required with Type");
                }
                if (dependencyTypeValue == nullptr)
                {
                    return Failure(effectiveSource, dependencyPath + ".Type", "required with Id");
                }
                if (dependencyIdValue->GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(effectiveSource, dependencyPath + ".Id", "expected string");
                }
                if (dependencyTypeValue->GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(effectiveSource, dependencyPath + ".Type", "expected string");
                }

                Ant::Result<AssetId, std::string> dependencyId = AssetId::Parse(dependencyIdValue->GetString());
                if (!dependencyId.HasValue())
                {
                    return Failure(effectiveSource, dependencyPath + ".Id", dependencyId.GetError());
                }
                Ant::Result<AssetType, std::string> dependencyType =
                    ParseAssetType(dependencyTypeValue->GetString());
                if (!dependencyType.HasValue())
                {
                    return Failure(effectiveSource, dependencyPath + ".Type", dependencyType.GetError());
                }

                metadata.m_Dependencies.push_back(AssetReference::FromIdAndPath(
                    dependencyId.GetValue(), path.GetValue(), dependencyType.GetValue()));
            }
        }

        return AssetMetadataLoadResult{
            .m_Metadata = std::move(metadata),
            .m_bSuccess = true,
        };
    }

    std::string AssetMetadataSerializer::SaveToText(const AssetMetadata& metadata)
    {
        std::string document;
        document.append("{\"FileVersion\":");
        document.append(std::to_string(metadata.m_FileVersion));
        document.append(",\"Id\":");
        AppendJsonString(document, metadata.m_Id.ToString());
        document.append(",\"Type\":");
        AppendJsonString(document, AssetTypeToString(metadata.m_Type));
        document.append(",\"Tags\":{");

        bool bFirst = true;
        for (const auto& [key, value] : metadata.m_Tags)
        {
            if (!bFirst)
            {
                document.push_back(',');
            }
            AppendJsonString(document, key);
            document.push_back(':');
            AppendJsonString(document, value);
            bFirst = false;
        }

        document.append("},\"Dependencies\":[");
        bFirst = true;
        for (const AssetReference& dependency : metadata.m_Dependencies)
        {
            if (!bFirst)
            {
                document.push_back(',');
            }
            document.append("{\"Path\":");
            AppendJsonString(document, dependency.GetPath());
            if (dependency.IsPersistent())
            {
                document.append(",\"Id\":");
                AppendJsonString(document, dependency.GetId().ToString());
                document.append(",\"Type\":");
                AppendJsonString(document, AssetTypeToString(dependency.GetTypeHint()));
            }
            document.push_back('}');
            bFirst = false;
        }
        document.append("]}");

        const Ant::Json::ParseResult parsed = Ant::Json::Parse(document, "<generated metadata>");
        return parsed.HasValue() ? Ant::Json::Write(parsed.GetValue()) : std::string{};
    }

    Ant::Status AssetMetadataSerializer::SaveToFile(
        const std::filesystem::path& path,
        const AssetMetadata& metadata)
    {
        const std::string text = SaveToText(metadata);
        if (text.empty())
        {
            return Ant::Status::Failure(
                "could not encode metadata for '" + path.string() + "' as valid JSON");
        }

        std::filesystem::path temporaryPath;
        const Ant::Status writeStatus = WriteTemporaryFileExclusive(path, text, temporaryPath);
        if (!writeStatus.HasValue())
        {
            return writeStatus;
        }
        TemporaryFileCleanup cleanup(temporaryPath);

        const AssetMetadataLoadResult validation = LoadFromFile(temporaryPath);
        if (!validation.IsValid())
        {
            return cleanup.Fail(
                "temporary metadata validation failed: " + validation.GetErrorMessage());
        }
        if (!MetadataEquals(validation.m_Metadata, metadata))
        {
            return cleanup.Fail(
                "temporary metadata validation changed content for '" + path.string() + "'");
        }

#if defined(_WIN32)
        if (::MoveFileExW(
                temporaryPath.c_str(),
                path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0)
        {
            const std::error_code replaceError(
                static_cast<int>(::GetLastError()), std::system_category());
            return cleanup.Fail(
                "could not replace metadata file '" + path.string() + "': " + replaceError.message());
        }
#else
        std::error_code replaceError;
        std::filesystem::rename(temporaryPath, path, replaceError);
        if (replaceError)
        {
            return cleanup.Fail(
                "could not replace metadata file '" + path.string() + "': " + replaceError.message());
        }
#endif

        cleanup.Release();
        return Ant::Status::Success();
    }
}
