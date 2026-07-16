#include "AssetMetadata.h"

#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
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

            [[nodiscard]] Ant::Status WriteAll(std::string_view text)
            {
#if defined(_WIN32)
                std::size_t offset = 0;
                while (offset < text.size())
                {
                    const DWORD chunkSize = static_cast<DWORD>(std::min<std::size_t>(
                        text.size() - offset,
                        std::numeric_limits<DWORD>::max()));
                    DWORD bytesWritten = 0;
                    if (::WriteFile(
                            m_Handle,
                            text.data() + offset,
                            chunkSize,
                            &bytesWritten,
                            nullptr) == 0 ||
                        bytesWritten == 0)
                    {
                        DWORD errorCode = ::GetLastError();
                        if (errorCode == ERROR_SUCCESS)
                        {
                            errorCode = ERROR_WRITE_FAULT;
                        }
                        const std::error_code error(
                            static_cast<int>(errorCode), std::system_category());
                        return Ant::Status::Failure(error.message());
                    }
                    offset += bytesWritten;
                }
                return Ant::Status::Success();
#else
                std::size_t offset = 0;
                while (offset < text.size())
                {
                    const ssize_t bytesWritten =
                        ::write(m_Handle, text.data() + offset, text.size() - offset);
                    if (bytesWritten == -1 && errno == EINTR)
                    {
                        continue;
                    }
                    if (bytesWritten <= 0)
                    {
                        const int errorCode = bytesWritten == 0 ? EIO : errno;
                        const std::error_code error(errorCode, std::generic_category());
                        return Ant::Status::Failure(error.message());
                    }
                    offset += static_cast<std::size_t>(bytesWritten);
                }
                return Ant::Status::Success();
#endif
            }

            [[nodiscard]] Ant::Status Flush()
            {
#if defined(_WIN32)
                if (::FlushFileBuffers(m_Handle) == 0)
                {
                    const std::error_code error(
                        static_cast<int>(::GetLastError()), std::system_category());
                    return Ant::Status::Failure(error.message());
                }
                return Ant::Status::Success();
#else
                if (::fsync(m_Handle) != 0)
                {
                    const std::error_code error(errno, std::generic_category());
                    return Ant::Status::Failure(error.message());
                }
                return Ant::Status::Success();
#endif
            }

            [[nodiscard]] Ant::Status Close()
            {
                if (!IsOpen())
                {
                    return Ant::Status::Success();
                }

#if defined(_WIN32)
                if (::CloseHandle(m_Handle) == 0)
                {
                    const std::error_code error(
                        static_cast<int>(::GetLastError()), std::system_category());
                    return Ant::Status::Failure(error.message());
                }
                m_Handle = InvalidHandle();
#else
                const int handle = std::exchange(m_Handle, InvalidHandle());
                if (::close(handle) != 0)
                {
                    const std::error_code error(errno, std::generic_category());
                    return Ant::Status::Failure(error.message());
                }
#endif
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

        class PendingTemporaryFile final
        {
        public:
            PendingTemporaryFile(std::filesystem::path path, NativeFileOwner file) noexcept
                : m_Path(std::move(path))
                , m_File(std::move(file))
            {
            }

            PendingTemporaryFile(const PendingTemporaryFile&) = delete;
            PendingTemporaryFile& operator=(const PendingTemporaryFile&) = delete;

            PendingTemporaryFile(PendingTemporaryFile&& other) noexcept
                : m_Path(std::move(other.m_Path))
                , m_File(std::move(other.m_File))
                , m_bOwnsPath(std::exchange(other.m_bOwnsPath, false))
            {
            }

            PendingTemporaryFile& operator=(PendingTemporaryFile&&) = delete;

            ~PendingTemporaryFile()
            {
                CleanupBestEffort();
            }

            [[nodiscard]] const std::filesystem::path& GetPath() const noexcept { return m_Path; }
            [[nodiscard]] Ant::Status WriteAll(std::string_view text) { return m_File.WriteAll(text); }
            [[nodiscard]] Ant::Status Flush() { return m_File.Flush(); }
            [[nodiscard]] Ant::Status Close() { return m_File.Close(); }

            [[nodiscard]] Ant::Status Fail(std::string message)
            {
                const Ant::Status closeStatus = m_File.Close();
                if (!closeStatus.HasValue())
                {
                    message.append("; could not close native temp file: " + closeStatus.GetError());
                }

                if (m_bOwnsPath)
                {
                    std::error_code cleanupError;
                    std::filesystem::remove(m_Path, cleanupError);
                    if (cleanupError)
                    {
                        message.append(
                            "; could not clean temporary file '" + m_Path.string() + "': " +
                            cleanupError.message());
                    }
                    else
                    {
                        m_bOwnsPath = false;
                    }
                }
                return Ant::Status::Failure(std::move(message));
            }

            void ReleaseAfterReplacement() noexcept { m_bOwnsPath = false; }

        private:
            void CleanupBestEffort() noexcept
            {
                m_File.CloseNoThrow();
                if (m_bOwnsPath)
                {
                    try
                    {
                        std::error_code cleanupError;
                        std::filesystem::remove(m_Path, cleanupError);
                        if (!cleanupError)
                        {
                            m_bOwnsPath = false;
                        }
                    }
                    catch (...)
                    {
                        // Explicit failure paths report cleanup errors; destruction is best effort.
                    }
                }
            }

            std::filesystem::path m_Path;
            NativeFileOwner m_File;
            bool m_bOwnsPath = true;
        };

        using PendingTemporaryFileResult = Ant::Result<PendingTemporaryFile, std::string>;

        PendingTemporaryFileResult WriteTemporaryFileExclusive(
            const std::filesystem::path& target,
            std::string_view text)
        {
            constexpr std::size_t MaximumAttempts = 128;
            for (std::size_t attempt = 0; attempt < MaximumAttempts; ++attempt)
            {
                std::filesystem::path candidate = MakeTemporaryCandidate(target);

#if defined(_WIN32)
                const HANDLE rawFile = ::CreateFileW(
                    candidate.c_str(),
                    GENERIC_WRITE,
                    0,
                    nullptr,
                    CREATE_NEW,
                    FILE_ATTRIBUTE_TEMPORARY,
                    nullptr);
                if (rawFile == INVALID_HANDLE_VALUE)
                {
                    const DWORD createError = ::GetLastError();
                    if (createError == ERROR_FILE_EXISTS || createError == ERROR_ALREADY_EXISTS)
                    {
                        continue;
                    }
                    const std::error_code error(static_cast<int>(createError), std::system_category());
                    return Ant::Failure<PendingTemporaryFile, std::string>(
                        "could not create temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
#else
                const int rawFile = ::open(candidate.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
                if (rawFile == -1)
                {
                    const int createError = errno;
                    if (createError == EEXIST)
                    {
                        continue;
                    }
                    const std::error_code error(createError, std::generic_category());
                    return Ant::Failure<PendingTemporaryFile, std::string>(
                        "could not create temporary metadata file '" + candidate.string() + "': " +
                        error.message());
                }
#endif

                NativeFileOwner nativeFile(rawFile);
                PendingTemporaryFile temporary(std::move(candidate), std::move(nativeFile));

                const Ant::Status writeStatus = temporary.WriteAll(text);
                if (!writeStatus.HasValue())
                {
                    const Ant::Status failure = temporary.Fail(
                        "could not write temporary metadata file '" + temporary.GetPath().string() +
                        "': " + writeStatus.GetError());
                    return Ant::Failure<PendingTemporaryFile, std::string>(failure.GetError());
                }

                const Ant::Status flushStatus = temporary.Flush();
                if (!flushStatus.HasValue())
                {
                    const Ant::Status failure = temporary.Fail(
                        "could not flush temporary metadata file '" + temporary.GetPath().string() +
                        "': " + flushStatus.GetError());
                    return Ant::Failure<PendingTemporaryFile, std::string>(failure.GetError());
                }

                return Ant::Success<PendingTemporaryFile, std::string>(std::move(temporary));
            }

            return Ant::Failure<PendingTemporaryFile, std::string>(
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
        return LoadFromText(text, path.string());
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

        PendingTemporaryFileResult temporaryResult = WriteTemporaryFileExclusive(path, text);
        if (!temporaryResult.HasValue())
        {
            return Ant::Status::Failure(temporaryResult.GetError());
        }
        PendingTemporaryFile temporary = std::move(temporaryResult.GetValue());

        const Ant::Status closeStatus = temporary.Close();
        if (!closeStatus.HasValue())
        {
            return temporary.Fail(
                "could not close temporary metadata file '" + temporary.GetPath().string() +
                "': " + closeStatus.GetError());
        }

        const AssetMetadataLoadResult validation = LoadFromFile(temporary.GetPath());
        if (!validation.IsValid())
        {
            return temporary.Fail(
                "temporary metadata validation failed: " + validation.GetErrorMessage());
        }
        if (!MetadataEquals(validation.m_Metadata, metadata))
        {
            return temporary.Fail(
                "temporary metadata validation changed content for '" + path.string() + "'");
        }

#if defined(_WIN32)
        if (::MoveFileExW(
                temporary.GetPath().c_str(),
                path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == 0)
        {
            const std::error_code replaceError(
                static_cast<int>(::GetLastError()), std::system_category());
            return temporary.Fail(
                "could not replace metadata file '" + path.string() + "': " + replaceError.message());
        }
#else
        std::error_code replaceError;
        std::filesystem::rename(temporary.GetPath(), path, replaceError);
        if (replaceError)
        {
            return temporary.Fail(
                "could not replace metadata file '" + path.string() + "': " + replaceError.message());
        }
#endif

        temporary.ReleaseAfterReplacement();
        return Ant::Status::Success();
    }
}
