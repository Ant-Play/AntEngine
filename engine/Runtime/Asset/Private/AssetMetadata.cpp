#include "AssetMetadata.h"

#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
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
#include <sys/stat.h>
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

        AssetMetadataLoadResult IoFailure(
            std::string_view sourceName,
            std::string_view path,
            std::string message)
        {
            AssetMetadataLoadResult result = Failure(sourceName, path, std::move(message));
            result.m_bIoFailure = true;
            return result;
        }

        struct MetadataTextReadResult final
        {
            std::string m_Text;
            AssetMetadataLoadResult m_Failure;
            bool m_bSuccess = false;
        };

        MetadataTextReadResult ReadMetadataText(
            std::istream& input,
            const std::string& sourceName,
            std::optional<std::uintmax_t> expectedByteCount)
        {
            std::string text;
            std::array<char, 4096> buffer{};
            try
            {
                while (true)
                {
                    std::streamsize readCount = 0;
                    try
                    {
                        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                        readCount = input.gcount();
                    }
                    catch (...)
                    {
                        readCount = input.gcount();
                        if (readCount > 0)
                        {
                            text.append(buffer.data(), static_cast<std::size_t>(readCount));
                        }
                        if (input.eof() && !input.bad())
                        {
                            break;
                        }
                        return MetadataTextReadResult{
                            .m_Failure = IoFailure(
                                sourceName,
                                "$",
                                "could not read metadata stream"),
                        };
                    }
                    if (readCount > 0)
                    {
                        text.append(buffer.data(), static_cast<std::size_t>(readCount));
                    }

                    if (input.bad())
                    {
                        return MetadataTextReadResult{
                            .m_Failure = IoFailure(
                                sourceName,
                                "$",
                                "could not read metadata stream"),
                        };
                    }
                    if (input.eof())
                    {
                        break;
                    }
                    if (input.fail() || readCount == 0)
                    {
                        return MetadataTextReadResult{
                            .m_Failure = IoFailure(
                                sourceName,
                                "$",
                                "could not read metadata stream"),
                        };
                    }
                }
            }
            catch (const std::ios_base::failure&)
            {
                return MetadataTextReadResult{
                    .m_Failure = IoFailure(
                        sourceName,
                        "$",
                        "could not read metadata stream"),
                };
            }

            if (expectedByteCount.has_value())
            {
                const std::uintmax_t actualByteCount =
                    static_cast<std::uintmax_t>(text.size());
                if (actualByteCount < *expectedByteCount)
                {
                    return MetadataTextReadResult{
                        .m_Failure = IoFailure(
                            sourceName,
                            "$",
                            "metadata stream ended before the expected byte count"),
                    };
                }
                if (actualByteCount > *expectedByteCount)
                {
                    return MetadataTextReadResult{
                        .m_Failure = IoFailure(
                            sourceName,
                            "$",
                            "metadata stream exceeded the expected byte count"),
                    };
                }
            }

            return MetadataTextReadResult{
                .m_Text = std::move(text),
                .m_bSuccess = true,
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

        class NativeFileOwner final
        {
        public:
#if defined(_WIN32)
            using Handle = HANDLE;
#else
            using Handle = int;
#endif

            explicit NativeFileOwner(Handle handle) noexcept
                : m_Handle(handle)
            {
            }

            NativeFileOwner(const NativeFileOwner&) = delete;
            NativeFileOwner& operator=(const NativeFileOwner&) = delete;

            NativeFileOwner(NativeFileOwner&& other) noexcept
                : m_Handle(std::exchange(other.m_Handle, InvalidHandle()))
            {
            }

            NativeFileOwner& operator=(NativeFileOwner&& other) noexcept
            {
                if (this != &other)
                {
                    CloseNoThrow();
                    m_Handle = std::exchange(other.m_Handle, InvalidHandle());
                }
                return *this;
            }

            ~NativeFileOwner()
            {
                CloseNoThrow();
            }

            [[nodiscard]] Handle GetHandle() const noexcept
            {
                return m_Handle;
            }

            [[nodiscard]] Ant::Status ReadAll(
                std::string& output,
                std::uintmax_t expectedByteCount)
            {
                if (expectedByteCount > std::numeric_limits<std::size_t>::max())
                {
                    return Ant::Status::Failure("metadata file is too large to read");
                }

                const std::size_t expectedSize =
                    static_cast<std::size_t>(expectedByteCount);
                output.clear();
                output.reserve(expectedSize);
                std::array<char, 4096> buffer{};
                while (true)
                {
#if defined(_WIN32)
                    DWORD bytesRead = 0;
                    if (::ReadFile(
                            m_Handle,
                            buffer.data(),
                            static_cast<DWORD>(buffer.size()),
                            &bytesRead,
                            nullptr) == 0)
                    {
                        const std::error_code error(
                            static_cast<int>(::GetLastError()), std::system_category());
                        return Ant::Status::Failure(error.message());
                    }
                    const std::size_t readCount = static_cast<std::size_t>(bytesRead);
#else
                    const ssize_t nativeReadCount =
                        ::read(m_Handle, buffer.data(), buffer.size());
                    if (nativeReadCount == -1 && errno == EINTR)
                    {
                        continue;
                    }
                    if (nativeReadCount < 0)
                    {
                        const std::error_code error(errno, std::generic_category());
                        return Ant::Status::Failure(error.message());
                    }
                    const std::size_t readCount = static_cast<std::size_t>(nativeReadCount);
#endif
                    if (readCount == 0)
                    {
                        break;
                    }
                    if (output.size() > expectedSize ||
                        readCount > expectedSize - output.size())
                    {
                        return Ant::Status::Failure(
                            "metadata file exceeded its expected byte count");
                    }
                    output.append(buffer.data(), readCount);
                }

                if (output.size() != expectedSize)
                {
                    return Ant::Status::Failure(
                        "metadata file ended before its expected byte count");
                }
                return Ant::Status::Success();
            }

            void CloseNoThrow() noexcept
            {
                if (!IsOpen())
                {
                    return;
                }

#if defined(_WIN32)
                if (::CloseHandle(m_Handle) != 0)
                {
                    m_Handle = InvalidHandle();
                }
#else
                const int handle = std::exchange(m_Handle, InvalidHandle());
                (void)::close(handle);
#endif
            }

        private:
            [[nodiscard]] static Handle InvalidHandle() noexcept
            {
#if defined(_WIN32)
                return INVALID_HANDLE_VALUE;
#else
                return -1;
#endif
            }

            [[nodiscard]] bool IsOpen() const noexcept
            {
                return m_Handle != InvalidHandle();
            }

            Handle m_Handle = InvalidHandle();
        };

#if defined(_WIN32)
        using NativeFileInformation = BY_HANDLE_FILE_INFORMATION;

        [[nodiscard]] std::optional<NativeFileInformation> GetNativeFileInformation(
            HANDLE handle) noexcept
        {
            NativeFileInformation information{};
            if (::GetFileInformationByHandle(handle, &information) == 0)
            {
                return std::nullopt;
            }
            return information;
        }

        [[nodiscard]] std::optional<std::uintmax_t> GetNativeFileSize(
            const NativeFileInformation& information) noexcept
        {
            return (static_cast<std::uintmax_t>(information.nFileSizeHigh) << 32u) |
                static_cast<std::uintmax_t>(information.nFileSizeLow);
        }

        [[nodiscard]] bool HasSameFileIdentity(
            const NativeFileInformation& left,
            const NativeFileInformation& right) noexcept
        {
            return left.dwVolumeSerialNumber == right.dwVolumeSerialNumber &&
                left.nFileIndexHigh == right.nFileIndexHigh &&
                left.nFileIndexLow == right.nFileIndexLow;
        }

        [[nodiscard]] bool HasSameFileSnapshot(
            const NativeFileInformation& left,
            const NativeFileInformation& right) noexcept
        {
            return HasSameFileIdentity(left, right) &&
                left.nFileSizeHigh == right.nFileSizeHigh &&
                left.nFileSizeLow == right.nFileSizeLow &&
                left.ftLastWriteTime.dwHighDateTime == right.ftLastWriteTime.dwHighDateTime &&
                left.ftLastWriteTime.dwLowDateTime == right.ftLastWriteTime.dwLowDateTime;
        }
#else
        using NativeFileInformation = struct stat;

        [[nodiscard]] std::optional<NativeFileInformation> GetNativeFileInformation(
            int handle) noexcept
        {
            NativeFileInformation information{};
            if (::fstat(handle, &information) != 0)
            {
                return std::nullopt;
            }
            return information;
        }

        [[nodiscard]] std::optional<std::uintmax_t> GetNativeFileSize(
            const NativeFileInformation& information) noexcept
        {
            if (information.st_size < 0)
            {
                return std::nullopt;
            }
            return static_cast<std::uintmax_t>(information.st_size);
        }

        [[nodiscard]] bool HasSameFileIdentity(
            const NativeFileInformation& left,
            const NativeFileInformation& right) noexcept
        {
            return left.st_dev == right.st_dev && left.st_ino == right.st_ino;
        }

        [[nodiscard]] bool HasSameFileSnapshot(
            const NativeFileInformation& left,
            const NativeFileInformation& right) noexcept
        {
            const bool bSameIdentityAndSize =
                HasSameFileIdentity(left, right) && left.st_size == right.st_size;
#if defined(__APPLE__)
            return bSameIdentityAndSize &&
                left.st_mtimespec.tv_sec == right.st_mtimespec.tv_sec &&
                left.st_mtimespec.tv_nsec == right.st_mtimespec.tv_nsec &&
                left.st_ctimespec.tv_sec == right.st_ctimespec.tv_sec &&
                left.st_ctimespec.tv_nsec == right.st_ctimespec.tv_nsec;
#elif (defined(__linux__) || defined(__FreeBSD__)) && defined(_POSIX_C_SOURCE) && \
    _POSIX_C_SOURCE >= 200809L
            return bSameIdentityAndSize && left.st_mtim.tv_sec == right.st_mtim.tv_sec &&
                left.st_mtim.tv_nsec == right.st_mtim.tv_nsec &&
                left.st_ctim.tv_sec == right.st_ctim.tv_sec &&
                left.st_ctim.tv_nsec == right.st_ctim.tv_nsec;
#else
            return bSameIdentityAndSize && left.st_mtime == right.st_mtime &&
                left.st_ctime == right.st_ctime;
#endif
        }
#endif

        bool MetadataEquals(const AssetMetadata& lhs, const AssetMetadata& rhs)
        {
            return lhs.m_FileVersion == rhs.m_FileVersion && lhs.m_Id == rhs.m_Id &&
                lhs.m_Type == rhs.m_Type && lhs.m_Tags == rhs.m_Tags &&
                lhs.m_Dependencies == rhs.m_Dependencies;
        }
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromFile(
        const std::filesystem::path& path, DependencySource dependencies)
    {
#if defined(_WIN32)
        const HANDLE rawSnapshotFile = ::CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
            nullptr);
        if (rawSnapshotFile == INVALID_HANDLE_VALUE)
        {
            return IoFailure(path.string(), "$", "could not open metadata file");
        }
#else
        const int rawSnapshotFile = ::open(path.c_str(), O_RDONLY);
        if (rawSnapshotFile == -1)
        {
            return IoFailure(path.string(), "$", "could not open metadata file");
        }
#endif
        NativeFileOwner snapshotFile(rawSnapshotFile);
        const std::optional<NativeFileInformation> expectedInformation =
            GetNativeFileInformation(snapshotFile.GetHandle());
        if (!expectedInformation.has_value())
        {
            return IoFailure(path.string(), "$", "could not inspect metadata file identity");
        }
        const std::optional<std::uintmax_t> expectedByteCount =
            GetNativeFileSize(*expectedInformation);
        if (!expectedByteCount.has_value())
        {
            return IoFailure(path.string(), "$", "could not inspect metadata file size");
        }

        std::string text;
        const Ant::Status readStatus = snapshotFile.ReadAll(text, *expectedByteCount);
        if (!readStatus.HasValue())
        {
            return IoFailure(
                path.string(),
                "$",
                "could not read metadata file: " + readStatus.GetError());
        }

        const std::optional<NativeFileInformation> finalInformation =
            GetNativeFileInformation(snapshotFile.GetHandle());
        if (!finalInformation.has_value() ||
            !HasSameFileSnapshot(*expectedInformation, *finalInformation))
        {
            return IoFailure(path.string(), "$", "metadata file changed while it was being read");
        }

#if defined(_WIN32)
        const HANDLE rawCurrentFile = ::CreateFileW(
            path.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr);
        if (rawCurrentFile == INVALID_HANDLE_VALUE)
#else
        const int rawCurrentFile = ::open(path.c_str(), O_RDONLY);
        if (rawCurrentFile == -1)
#endif
        {
            return IoFailure(path.string(), "$", "metadata file changed while it was being read");
        }
        NativeFileOwner currentFile(rawCurrentFile);
        const std::optional<NativeFileInformation> currentInformation =
            GetNativeFileInformation(currentFile.GetHandle());
        if (!currentInformation.has_value() ||
            !HasSameFileSnapshot(*expectedInformation, *currentInformation))
        {
            return IoFailure(path.string(), "$", "metadata file changed while it was being read");
        }
        return LoadFromText(text, path.string(), dependencies);
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromStream(
        std::istream& input,
        const std::string& sourceName)
    {
        const std::string effectiveSource =
            sourceName.empty() ? std::string(DefaultSourceName) : sourceName;
        MetadataTextReadResult readResult =
            ReadMetadataText(input, effectiveSource, std::nullopt);
        if (!readResult.m_bSuccess)
        {
            return std::move(readResult.m_Failure);
        }
        return LoadFromText(readResult.m_Text, effectiveSource);
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromStream(
        std::istream& input,
        std::uintmax_t expectedByteCount,
        const std::string& sourceName)
    {
        const std::string effectiveSource =
            sourceName.empty() ? std::string(DefaultSourceName) : sourceName;
        MetadataTextReadResult readResult =
            ReadMetadataText(input, effectiveSource, expectedByteCount);
        if (!readResult.m_bSuccess)
        {
            return std::move(readResult.m_Failure);
        }
        return LoadFromText(readResult.m_Text, effectiveSource);
    }

    AssetMetadataLoadResult AssetMetadataSerializer::LoadFromText(
        const std::string& text,
        const std::string& sourceName,
        DependencySource dependencySource)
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
        auto fileVersionValue = fileVersion->ReadInt();
        if (!fileVersionValue.HasValue())
        {
            return Failure(effectiveSource, "$.FileVersion", std::move(fileVersionValue.GetError()));
        }
        metadata.m_FileVersion = fileVersionValue.GetValue();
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

        if (const auto* dependenciesValue = FindField(object, "Dependencies");
            dependencySource == DependencySource::Sidecar && dependenciesValue != nullptr)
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

        std::error_code existenceError;
        const bool bTargetExists = std::filesystem::exists(path, existenceError);
        if (existenceError)
        {
            return Ant::Status::Failure(
                "could not inspect metadata target '" + path.string() + "': " +
                existenceError.message());
        }

        Ant::IO::AtomicFileRequest request;
        request.m_TargetPath = path;
        request.m_RecordDirectory =
            path.parent_path().empty() ? std::filesystem::path(".") : path.parent_path();
        request.m_Content = text;
        request.m_Operation = bTargetExists
            ? Ant::IO::AtomicFileOperation::ReplaceExisting
            : Ant::IO::AtomicFileOperation::InstallIfAbsent;
        request.m_Validator = [&metadata, &path](std::string_view candidateBytes) {
            const AssetMetadataLoadResult validation =
                AssetMetadataSerializer::LoadFromText(
                    std::string(candidateBytes),
                    path.string());
            if (!validation.IsValid())
            {
                return Ant::Status::Failure(validation.GetErrorMessage());
            }
            if (!MetadataEquals(validation.m_Metadata, metadata))
            {
                return Ant::Status::Failure(
                    "temporary metadata validation changed content");
            }
            return Ant::Status::Success();
        };

        Ant::IO::AtomicFileCommitResult commit =
            Ant::IO::AtomicFileWriter::Write(request);
        const Ant::IO::AtomicFileResult& result = commit.m_Result;
        if (result.m_Outcome == Ant::IO::AtomicFileOutcome::Committed)
        {
            return Ant::Status::Success();
        }
        if (result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate)
        {
            return Ant::Status::Failure(
                "metadata atomic write outcome is unresolved for '" + path.string() +
                "' at phase " + std::to_string(static_cast<unsigned>(result.m_Phase)) +
                ": " + result.m_Reason);
        }
        if (result.m_Error == Ant::IO::AtomicFileError::ValidationFailed)
        {
            return Ant::Status::Failure(result.m_Reason);
        }
        return Ant::Status::Failure(
            "could not replace metadata file '" + path.string() + "' at phase " +
            std::to_string(static_cast<unsigned>(result.m_Phase)) + ": " + result.m_Reason);
    }
}
